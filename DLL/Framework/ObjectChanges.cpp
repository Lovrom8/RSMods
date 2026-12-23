#include "ObjectChanges.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace Framework {
	namespace {
		// How many passes a kind is read for after a mod last asked, about two seconds.
		constexpr int kPassesPerQuestion = 20;

		// How soon a change reaches an object that has just turned up.
		constexpr auto kPassInterval = std::chrono::milliseconds(100);

		// The game keeps spare objects at this height until it needs them.
		constexpr float kParkedHeight = -1000.0f;

		// Too small to see. The game ignores its own IsVisible on the note highway, and a size of 0 can't be undone by
		// the matrices made from it.
		constexpr float kHiddenSize = 0.0001f;

		// Degrees. Past these the picture turns inside out.
		constexpr float kNarrowestView = 1.0f;
		constexpr float kWidestView = 170.0f;

		constexpr std::array<ObjectSetting, kObjectSettings> kSettings = {
			ObjectSetting::Size, ObjectSetting::Position, ObjectSetting::Color, ObjectSetting::AmbientColor, ObjectSetting::Rotation,
			ObjectSetting::SurfaceColor, ObjectSetting::FieldOfView };

		std::string_view KindOf(const GameObject& object) {
			return object.kind.data();
		}

		ObjectValue Combine(ObjectSetting setting, const ObjectValue& value, const ObjectValue& amount) {
			switch (setting) {
			case ObjectSetting::Size:
				return { (std::max)(value[0] * amount[0], kHiddenSize), value[1], value[2] };
			case ObjectSetting::FieldOfView:
				return { std::clamp(value[0] * amount[0], kNarrowestView, kWidestView), value[1], value[2] };
			case ObjectSetting::Position:
			case ObjectSetting::Rotation:
				return { value[0] + amount[0], value[1] + amount[1], value[2] + amount[2] };
			default:
				return amount;
			}
		}

		// The game may bring these to a new value gradually, starting from the one they have.
		bool CanGlide(ObjectSetting setting) {
			return setting == ObjectSetting::Position || setting == ObjectSetting::Rotation
				|| setting == ObjectSetting::FieldOfView;
		}

		float Distance(const ObjectValue& a, const ObjectValue& b) {
			return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
		}

		// Whether the game went on from the value we wrote. Changing that value again would add the change once more on
		// every pass.
		bool ContinuesFrom(const ObjectValue& written, const ObjectValue& original, const ObjectValue& value) {
			return Distance(value, written) < Distance(value, original);
		}

		bool CanChange(const GameObject& object, ObjectSetting setting) {
			const bool placed = setting == ObjectSetting::Position || setting == ObjectSetting::Rotation;
			return !(object.moving && placed);
		}

		bool IsParked(GameObjects& game, const GameObject& object) {
			const auto position = game.Read(object, ObjectSetting::Position, 0);
			return position && (*position)[2] == kParkedHeight;
		}

		ObjectReading ReadObject(GameObjects& game, const GameObject& object) {
			ObjectReading reading{ std::string(KindOf(object)) };
			for (const ObjectSetting setting : kSettings) {
				if (game.Parts(object, setting) > 0)
					reading.values[static_cast<std::size_t>(setting)] = game.Read(object, setting, 0);
			}
			return reading;
		}
	}

	bool IsKind(std::string_view kind, std::string_view wanted) {
		if (!wanted.ends_with('*'))
			return kind == wanted;

		wanted.remove_suffix(1);
		return kind.starts_with(wanted);
	}

	void ObjectChanges::MarkChanged() {
		changed_ = true;
		busy_ = true;
	}

	void ObjectChanges::Change(const IMod* owner, std::string_view kind, ObjectSetting setting, const ObjectValue& amount) {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto same = std::ranges::find_if(wanted_, [&](const Wanted& entry) {
			return entry.owner == owner && entry.kind == kind && entry.setting == setting;
		});
		if (same == wanted_.end())
			wanted_.push_back({ owner, std::string(kind), setting, amount });
		else if (same->amount == amount)
			return;
		else
			same->amount = amount;

		MarkChanged();
	}

	void ObjectChanges::Restore(const IMod* owner, std::string_view kind) {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto undone = std::erase_if(wanted_, [&](const Wanted& entry) {
			return entry.owner == owner && (kind.empty() || entry.kind == kind);
		});
		if (undone != 0)
			MarkChanged();
	}

	void ObjectChanges::RemoveMod(const IMod* owner) {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto undone = std::erase_if(wanted_, [&](const Wanted& entry) { return entry.owner == owner; });
		std::erase_if(watches_, [&](const Watch& watch) { return watch.owner == owner; });
		if (undone != 0)
			MarkChanged();
	}

	void ObjectChanges::SetInSong(bool inSong) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (inSong_ == inSong)
			return;

		inSong_ = inSong;
		for (Watch& watch : watches_)
			watch.readings.reset();
		if (!wanted_.empty() || !watches_.empty())
			MarkChanged();
	}

	std::optional<std::vector<ObjectReading>> ObjectChanges::Read(const IMod* owner, std::string_view kind) {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto watch = std::ranges::find_if(watches_, [&](const Watch& entry) {
			return entry.owner == owner && entry.kind == kind;
		});
		if (watch != watches_.end()) {
			watch->passesLeft = kPassesPerQuestion;
			return watch->readings;
		}

		watches_.push_back({ owner, std::string(kind), std::nullopt, kPassesPerQuestion });
		MarkChanged();
		return std::nullopt;
	}

	void ObjectChanges::Apply(GameObjects& game, Clock::time_point now) {
		if (!busy_)
			return;

		TakeRequests();
		if (now < nextPass_)
			return;

		nextPass_ = now + kPassInterval;
		objects_.clear();
		if (!game.List(objects_))
			return;

		FindStored(game);
		for (const auto* objects : { &objects_, &stored_ }) {
			for (const GameObject& object : *objects) {
				for (const ObjectSetting setting : kSettings)
					ApplyTo(game, object, setting);
			}
		}

		NoteChangedObjects();
		PublishReadings(game);
	}

	// Outside a song nothing is wanted, which puts everything back.
	void ObjectChanges::TakeRequests() {
		const std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
		if (!lock || !changed_)
			return;

		changed_ = false;
		current_.clear();
		if (inSong_)
			current_ = wanted_;
		nextPass_ = {};
	}

	std::optional<ObjectValue> ObjectChanges::Target(const GameObject& object, ObjectSetting setting,
		const ObjectValue& original) const {
		std::optional<ObjectValue> target;
		for (const Wanted& entry : current_) {
			if (entry.setting == setting && IsKind(KindOf(object), entry.kind))
				target = Combine(setting, target.value_or(original), entry.amount);
		}
		return target;
	}

	void ObjectChanges::ApplyTo(GameObjects& game, const GameObject& object, ObjectSetting setting) {
		const auto applied = applied_.lower_bound({ object.id, setting, 0 });
		const bool known = applied != applied_.end() && applied->first.object == object.id && applied->first.setting == setting;
		const bool wanted = CanChange(object, setting) && Target(object, setting, {}).has_value() && !IsParked(game, object);
		if (!known && !wanted)
			return;

		const int parts = game.Parts(object, setting);
		for (int part = 0; part < parts; ++part)
			ApplyToPart(game, object, { object.id, setting, part }, wanted);
		// Without any, the object's model can't be reached at the moment.
		if (parts > 0)
			ForgetParts(object, setting, parts);
	}

	void ObjectChanges::ApplyToPart(GameObjects& game, const GameObject& object, const AppliedKey& key, bool wanted) {
		const auto applied = applied_.find(key);
		const bool known = applied != applied_.end();
		if (!known && !wanted)
			return;

		const auto value = game.Read(object, key.setting, key.part);
		if (!value)
			return;

		// A value we didn't write is the game's own newer one.
		const bool ours = known && *value == applied->second.written;
		const bool continued = known && !ours && CanGlide(key.setting)
			&& ContinuesFrom(applied->second.written, applied->second.original, *value);
		const ObjectValue original = ours || continued ? applied->second.original : *value;
		const ObjectValue target = wanted ? *Target(object, key.setting, original) : original;
		if (continued && wanted && target == applied->second.target) {
			applied->second.written = *value;
			return;
		}

		if (target != *value && !game.Write(object, key.setting, key.part, target))
			return;

		if (wanted)
			applied_[key] = { original, target, target };
		else
			applied_.erase(key);
	}

	void ObjectChanges::ForgetParts(const GameObject& object, ObjectSetting setting, int firstPart) {
		const auto first = applied_.lower_bound({ object.id, setting, firstPart });
		const auto last = applied_.upper_bound({ object.id, setting, (std::numeric_limits<int>::max)() });
		applied_.erase(first, last);
	}

	void ObjectChanges::FindStored(GameObjects& game) {
		stored_.clear();
		for (const GameObject& object : changedObjects_) {
			if (std::ranges::find(objects_, object.id, &GameObject::id) != objects_.end())
				continue;

			if (game.Exists(object))
				stored_.push_back(object);
			else
				std::erase_if(applied_, [&](const auto& entry) { return entry.first.object == object.id; });
		}
	}

	void ObjectChanges::NoteChangedObjects() {
		changedObjects_.clear();
		for (const auto* objects : { &objects_, &stored_ }) {
			std::ranges::copy_if(*objects, std::back_inserter(changedObjects_), [this](const GameObject& object) {
				const auto applied = applied_.lower_bound({ object.id, ObjectSetting{}, 0 });
				return applied != applied_.end() && applied->first.object == object.id;
			});
		}
	}

	void ObjectChanges::PublishReadings(GameObjects& game) {
		const std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
		if (!lock)
			return;

		std::erase_if(watches_, [](Watch& watch) { return watch.passesLeft-- <= 0; });
		for (Watch& watch : watches_) {
			if (!inSong_)
				break;

			auto& readings = watch.readings.emplace();
			for (const GameObject& object : objects_) {
				if (IsKind(KindOf(object), watch.kind))
					readings.push_back(ReadObject(game, object));
			}
		}

		const bool watching = inSong_ && !watches_.empty();
		busy_ = changed_ || watching || !current_.empty() || !applied_.empty();
	}

	ObjectChanges& Objects() {
		static ObjectChanges changes;
		return changes;
	}
}
