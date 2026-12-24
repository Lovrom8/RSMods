#include "SettingsStore.hpp"

#include <algorithm>
#include <mutex>

namespace Framework {
	namespace {
		thread_local bool g_readPlayersValues = false;

		Settings::When ParseWhen(std::string_view value) {
			using Settings::When;
			
			if (value == "manual")    return When::Manual;
			if (value == "startup")   return When::Startup;
			if (value == "song")      return When::Song;
			if (value == "tuner")     return When::Tuner;
			if (value == "automatic") return When::Automatic;

			return When::Unknown;
		}
	}

	void SettingsStore::LoadDefaults() {
		Values next;
		for (const auto& decl : SettingsSchema().GetAll()) {
			if (decl.type == SettingType::Int)
				next.ints.try_emplace(decl.key, decl.GetIntDefault());
			else
				next.strings.try_emplace(decl.key, decl.def);
		}
		Publish(std::move(next));
	}

	PlayersValues::PlayersValues() : before_(std::exchange(g_readPlayersValues, true)) {}
	PlayersValues::~PlayersValues() { g_readPlayersValues = before_; }

	void SettingsStore::Publish(Values next) {
		std::unique_lock lock(mutex);

		std::vector<std::string> changed;
		for (const auto& [key, hold] : holds) {
			const auto before = values.strings.find(key);
			const auto after = next.strings.find(key);
			const bool known = before != values.strings.end() && after != next.strings.end();
			if (known && before->second != after->second)
				changed.push_back(key);
		}

		values = std::move(next);
		for (const std::string& key : changed)
			TakeBackLocked(key);
	}

	std::string SettingsStore::Value(std::string_view key) const {
		std::shared_lock lock(mutex);

		const auto held = holds.find(key);
		if (held != holds.end() && !g_readPlayersValues)
			return held->second.on ? "on" : "off";

		auto it = values.strings.find(key);
		return it != values.strings.end() ? it->second : std::string();
	}

	int SettingsStore::Int(std::string_view key) const {
		std::shared_lock lock(mutex);

		auto it = values.ints.find(key);
		if (it != values.ints.end())
			return it->second;

		auto itString = values.strings.find(key);
		if (itString != values.strings.end() && !itString->second.empty()) {
			try {
				return std::stoi(itString->second);
			} catch (...) {}
		}

		return 0;
	}

	bool SettingsStore::IsOn(std::string_view key) const { return Value(key) == "on"; }
	bool SettingsStore::IsOff(std::string_view key) const { return Value(key) == "off"; }

	Settings::When SettingsStore::WhenOf(std::string_view key) const { return ParseWhen(Value(key)); }

	Settings::StringColorMode SettingsStore::ColorMode() const {
		return static_cast<Settings::StringColorMode>(Int(Settings::Setting::CustomStringColors));
	}

	Settings::NoteColorMode SettingsStore::NoteColorMode() const {
		return static_cast<Settings::NoteColorMode>(Int(Settings::Setting::SeparateNoteColorsMode));
	}

	void SettingsStore::SetValue(std::string_view key, std::string_view value) {
		std::unique_lock lock(mutex);

		values.strings.insert_or_assign(std::string(key), std::string(value));
		TakeBackLocked(key);
	}

	void SettingsStore::SetInt(std::string_view key, int value) {
		std::unique_lock lock(mutex);

		values.ints.insert_or_assign(std::string(key), value);
	}

	void SettingsStore::FlipToggle(std::string_view key) {
		std::unique_lock lock(mutex);

		std::string& value = values.strings[std::string(key)];
		const auto held = holds.find(key);
		const bool on = held != holds.end() ? held->second.on : value == "on";
		value = on ? "off" : "on";
		TakeBackLocked(key);
	}

	HoldAnswer SettingsStore::Hold(std::string_view key, bool on, std::string_view holder) {
		std::unique_lock lock(mutex);

		if (takenBack.contains(key))
			return HoldAnswer::TakenBack;

		const auto held = holds.find(key);
		if (held == holds.end()) {
			holds.emplace(key, SettingHold{ on, { std::string(holder) } });
			return HoldAnswer::Held;
		}

		auto& [heldOn, holders] = held->second;
		const bool holdsIt = std::ranges::find(holders, holder) != holders.end();
		const bool alone = holdsIt && holders.size() == 1;
		if (heldOn != on && !alone)
			return HoldAnswer::HeldTheOtherWay;

		if (!holdsIt)
			holders.emplace_back(holder);
		return std::exchange(heldOn, on) == on ? HoldAnswer::AlreadyHeld : HoldAnswer::Held;
	}

	bool SettingsStore::Release(std::string_view key, std::string_view holder) {
		std::unique_lock lock(mutex);

		const auto held = holds.find(key);
		if (held == holds.end() || std::erase(held->second.holders, holder) == 0)
			return false;

		if (held->second.holders.empty())
			holds.erase(held);
		return true;
	}

	bool SettingsStore::ReleaseAll(std::string_view holder) {
		std::unique_lock lock(mutex);

		bool released = false;
		for (auto& [key, hold] : holds)
			released |= std::erase(hold.holders, holder) != 0;

		std::erase_if(holds, [](const auto& entry) { return entry.second.holders.empty(); });
		return released;
	}

	bool SettingsStore::TakeBack(std::string_view key) {
		std::unique_lock lock(mutex);

		return TakeBackLocked(key);
	}

	bool SettingsStore::TakeBackLocked(std::string_view key) {
		const auto held = holds.find(key);
		if (held == holds.end())
			return false;

		takenBack.insert(held->first);
		holds.erase(held);
		return true;
	}

	std::optional<SettingHold> SettingsStore::HeldAs(std::string_view key) const {
		std::shared_lock lock(mutex);

		const auto held = holds.find(key);
		return held != holds.end() ? std::optional(held->second) : std::nullopt;
	}

	bool SettingsStore::AnyHeld() const {
		std::shared_lock lock(mutex);

		return !holds.empty();
	}

	SettingsStore& SettingValues() {
		static SettingsStore instance;

		return instance;
	}
}
