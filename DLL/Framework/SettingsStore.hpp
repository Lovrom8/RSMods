#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "SettingsSchema.hpp"

namespace Settings {
	enum class When { Unknown, Manual, Startup, Song, Tuner, Automatic };
	enum class StringColorMode { Default = 0, Zag = 1, Custom = 2, Test = 3 };
	enum class NoteColorMode { SameAsStrings = 0, Default = 1, Custom = 2 };

	namespace Setting {
		inline constexpr char CustomStringColors[]     = "CustomStringColors";
		inline constexpr char SeparateNoteColorsMode[] = "SeparateNoteColorsMode";
	}
}

namespace Framework {
	// What plugins hold an on/off setting at, over the player's own value.
	struct SettingHold {
		bool on = false;
		std::vector<std::string> holders; // Mod ids
	};

	enum class HoldAnswer {
		Held,            // Reads return the new value from here on
		AlreadyHeld,     // It was held so before, by this mod or another
		HeldTheOtherWay, // By another mod, so nothing changes
		TakenBack        // By the player, so nothing changes
	};

	// While one lives, its thread reads the player's own values, not what plugins hold.
	class PlayersValues {
	public:
		PlayersValues();
		~PlayersValues();

		PlayersValues(const PlayersValues&) = delete;
		PlayersValues& operator=(const PlayersValues&) = delete;

	private:
		bool before_;
	};

	// The current value of every setting, read from any thread (the render thread, CrowdControl). Int settings keep
	// ints, the rest strings. Reads never insert, so a miss can't mutate the maps under another reader.
	class SettingsStore {
	public:
		// Every declared setting at its default, for when there's no INI to load.
		void LoadDefaults();

		// Replaces every value at once. IniReader is CSimpleIniA, or anything with its GetValue and GetLongValue: which
		// text conversion SimpleIni builds with differs per platform, so the host owns the reader and the file's path.
		template <typename IniReader>
		void Load(const IniReader& reader) {
			Values next;
			for (const auto& decl : SettingsSchema().GetAll()) {
				const char* section = decl.ini.section.c_str();
				const char* name = decl.ini.name.c_str();
				if (!reader.GetValue(section, name, nullptr) && decl.migratesFrom) {
					section = decl.migratesFrom->section.c_str();
					name = decl.migratesFrom->name.c_str();
				}

				if (decl.type == SettingType::Int)
					next.ints[decl.key] = static_cast<int>(reader.GetLongValue(section, name, decl.GetIntDefault()));
				else {
					const char* value = reader.GetValue(section, name, nullptr);
					next.strings[decl.key] = value ? value : decl.def;
				}
			}
			Publish(std::move(next));
		}

		[[nodiscard]] std::string Value(std::string_view key) const;
		[[nodiscard]] int Int(std::string_view key) const; // An int setting, or a string one holding a number; 0 otherwise.

		[[nodiscard]] bool IsOn(std::string_view key) const;
		// Deliberately not !IsOn: an unset or unrecognized value is neither on nor off.
		[[nodiscard]] bool IsOff(std::string_view key) const;

		[[nodiscard]] Settings::When WhenOf(std::string_view key) const; // Unrecognized or empty is When::Unknown.
		// The stored int maps 1:1 onto the enum, so an out-of-range value stays out of range for consumers' default cases.
		[[nodiscard]] Settings::StringColorMode ColorMode() const;
		[[nodiscard]] Settings::NoteColorMode NoteColorMode() const;

		// The player's changes. One to an on/off setting ends its hold; see TakeBack.
		void SetValue(std::string_view key, std::string_view value);
		void SetInt(std::string_view key, int value);
		void FlipToggle(std::string_view key);

		// Holds an on/off setting for `holder`, a mod's id: every read returns `on`, and the player's own value, which is
		// what RSMods.ini has, waits underneath. Mods that want the same share the hold until the last one releases it.
		HoldAnswer Hold(std::string_view key, bool on, std::string_view holder);
		// Each returns whether `holder` held anything.
		bool Release(std::string_view key, std::string_view holder);
		bool ReleaseAll(std::string_view holder);

		// The player wants a say: ends the hold, and nothing holds the setting again in this run. A reload that finds the
		// setting changed does the same. Returns whether it was held.
		bool TakeBack(std::string_view key);

		[[nodiscard]] std::optional<SettingHold> HeldAs(std::string_view key) const;
		[[nodiscard]] bool AnyHeld() const;

	private:
		struct Values {
			std::map<std::string, std::string, std::less<>> strings;
			std::map<std::string, int, std::less<>> ints;
		};

		void Publish(Values next);
		bool TakeBackLocked(std::string_view key);

		mutable std::shared_mutex mutex;
		Values values;
		std::map<std::string, SettingHold, std::less<>> holds;
		std::set<std::string, std::less<>> takenBack;
	};

	SettingsStore& SettingValues();
}
