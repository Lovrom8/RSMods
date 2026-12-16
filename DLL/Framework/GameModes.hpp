#pragma once

#include <array>
#include <string_view>

#include "../GameState.hpp"
#include "../Plugin/include/RSModsGame.h"

// rsmods.game's screen groups, read from the game's menu name. Pure, so the portable tests cover it.
namespace Framework::GameModes {
	using namespace std::string_view_literals;

	struct PrefixMode {
		std::string_view prefix;
		RSGameMode mode;
	};

	// A song screen's menu names start with its mode's.
	inline constexpr std::array kSongPrefixes = {
		PrefixMode{ "LearnASong_"sv, RSModeLearnASong },
		PrefixMode{ "RiffRepeater"sv, RSModeLearnASong },
		PrefixMode{ "NonStopPlay_"sv, RSModeNonstopPlay },
		PrefixMode{ "ScoreAttack_"sv, RSModeScoreAttack },
		PrefixMode{ "GuidedExperience_"sv, RSModeLessons },
		PrefixMode{ "Guitarcade_"sv, RSModeGuitarcade },
		PrefixMode{ "SessionMode_"sv, RSModeSession },
	};

	// Menus that open over whichever song is playing and stop it, so they keep that song's mode.
	inline constexpr std::array kOverSongMenus = { "MixerMenu"sv, "HelpList"sv, "SideList"sv };

	// The song stands still behind these.
	inline constexpr std::array kPauseMenus = {
		"LearnASong_Pause"sv,
		"NonStopPlay_Pause"sv,
		"ScoreAttack_Pause"sv,
		"SessionMode_PauseGame"sv,
		"Guitarcade_Pause"sv,
		"GuidedExperience_Pause"sv,
		"LearnASong_RiffRepeater"sv,
		"RiffRepeater_AdvancedSettings"sv,
		"RiffRepeater_Pause"sv,
	};

	// songMode is the mode of the song screen seen last, for the menus that open over any song.
	inline RSGameMode ModeOfMenu(std::string_view menu, RSGameMode songMode) {
		if (Contains(menu, kOverSongMenus))
			return songMode;
		if (Contains(menu, GameState::calibrationMenus))
			return RSModeCalibration;
		if (Contains(menu, GameState::preSongTuners))
			return RSModeSongTuner;
		if (Contains(menu, GameState::tuningMenus))
			return RSModeTuner;
		if (Contains(menu, GameState::scoreScreens))
			return RSModeScoreScreen;

		for (const PrefixMode& row : kSongPrefixes) {
			if (menu.starts_with(row.prefix))
				return row.mode;
		}
		return RSModeOther;
	}

	inline bool IsSongMode(RSGameMode mode) {
		for (const PrefixMode& row : kSongPrefixes) {
			if (row.mode == mode)
				return true;
		}
		return false;
	}

	inline bool IsPaused(std::string_view menu) {
		return Contains(menu, kPauseMenus) || Contains(menu, kOverSongMenus);
	}
}
