#include "ObjectChanges.hpp"

#include <algorithm>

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

		constexpr std::array<ObjectSetting, kObjectSettings> kSettings = {
			ObjectSetting::Size, ObjectSetting::Position, ObjectSetting::Color, ObjectSetting::AmbientColor, ObjectSetting::Rotation };

		std::string_view KindOf(const GameObject& object) {
			return object.kind.data();
		}

		ObjectValue Combine(ObjectSetting setting, const ObjectValue& value, const ObjectValue& amount) {
			switch (setting) {
			case ObjectSetting::Size:
				return { (std::max)(value[0] * amount[0], kHiddenSize), value[1], value[2] };
			case ObjectSetting::Position:
			case ObjectSetting::Rotation:
				return { value[0] + amount[0], value[1] + amount[1], value[2] + amount[2] };
			default:
				return amount;
			}
		}

		bool CanChange(const GameObject& object, ObjectSetting setting) {
			const bool placed = setting == ObjectSetting::Position || setting == ObjectSetting::Rotation;
			return !(object.moving && placed);
		}

		bool IsParked(GameObjects& game, const GameObject& object) {
			const auto position = game.Read(object, ObjectSetting::Position);
			return position && (*position)[2] == kParkedHeight;
		}

		ObjectReading ReadObject(GameObjects& game, const GameObject& object) {
			ObjectReading reading{ std::string(KindOf(object)) };
			for (const ObjectSetting setting : kSettings)
				reading.values[static_cast<std::size_t>(setting)] = game.Read(object, setting);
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

		for (const GameObject& object : objects_) {
			for (const ObjectSetting setting : kSettings)
				ApplyTo(game, object, setting);
		}

		ForgetMissing();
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
		const AppliedKey key{ object.id, setting };
		const auto applied = applied_.find(key);
		const bool known = applied != applied_.end();
		const bool wanted = CanChange(object, setting) && Target(object, setting, {}).has_value() && !IsParked(game, object);
		if (!known && !wanted)
			return;

		const auto value = game.Read(object, setting);
		if (!value)
			return;

		// A value we didn't write is the game's own newer one.
		const bool ours = known && *value == applied->second.written;
		const ObjectValue original = ours ? applied->second.original : *value;
		const ObjectValue target = wanted ? *Target(object, setting, original) : original;
		if (target != *value && !game.Write(object, setting, target))
			return;

		if (wanted)
			applied_[key] = { original, target };
		else
			applied_.erase(key);
	}

	// The game removed these, so there is nothing to put back.
	void ObjectChanges::ForgetMissing() {
		std::erase_if(applied_, [this](const auto& entry) {
			return std::ranges::find(objects_, entry.first.first, &GameObject::id) == objects_.end();
		});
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
