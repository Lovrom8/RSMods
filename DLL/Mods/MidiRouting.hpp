#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace MidiRouting {
	constexpr unsigned ChannelBit(int channel) {
		return 1u << (static_cast<unsigned>(channel) & 15u);
	}

	constexpr bool OutputsOverlap(int firstPort, unsigned firstChannels, int secondPort, unsigned secondChannels) {
		return firstPort >= 0 && firstPort == secondPort && (firstChannels & secondChannels) != 0;
	}

	constexpr std::array<unsigned char, 2> ProgramChange(int channel, int program) {
		return { static_cast<unsigned char>(0xC0 | (channel & 15)), static_cast<unsigned char>(program & 127) };
	}

	constexpr std::array<unsigned char, 3> ControlChange(int channel, int controller, int value) {
		return { static_cast<unsigned char>(0xB0 | (channel & 15)), static_cast<unsigned char>(controller & 127),
			static_cast<unsigned char>(value & 127) };
	}

	constexpr std::optional<int> HighestString(const std::array<unsigned char, 6>& tuning, bool bass,
		bool fixBass, int reference) {
		const bool unusedBassStrings = (tuning[4] == 0 || tuning[4] == 12) && (tuning[5] == 0 || tuning[5] == 12);
		const size_t strings = bass || (fixBass && unusedBassStrings) ? 4 : tuning.size();
		int highest = -24;
		for (size_t i = 0; i < tuning.size(); ++i) {
			const int offset = tuning[i] < 128 ? tuning[i] : tuning[i] - 256;
			if (offset < -24 || offset > 24)
				return std::nullopt;
			if (i < strings)
				highest = (std::max)(highest, offset);
		}
		return reference < 260 ? highest - 12 : highest;
	}

	constexpr bool SeatAvailable(unsigned seat, bool firstEnabled, bool secondEnabled, bool multiplayer) {
		return seat == 0 ? firstEnabled : seat == 1 && secondEnabled && multiplayer;
	}

	constexpr bool IsSplitGame(std::string_view menu) {
		return menu == "Split_Game" || menu == "SplitH2H_Game" || menu == "SplitDuet_Game";
	}

	constexpr bool IsPlayingSong(std::string_view menu) {
		return menu == "LearnASong_Game" || menu == "NonStopPlay_Game" || menu == "ScoreAttack_Game" || IsSplitGame(menu);
	}

	constexpr bool IsLaunchTransition(std::string_view menu) {
		return menu == "LearnASong_CalibrationMeter_PreGame" || menu == "NonStopPlay_CalibrationMeter_PreGame"
			|| menu == "CalibrationMeter_MP" || menu == "SelectionListDialog";
	}

	struct SongIdentity {
		std::uintptr_t player = 0;
		std::uintptr_t chart = 0;
		std::optional<float> seconds;

		constexpr bool ChangedFrom(const SongIdentity& prior, bool nonstop) const {
			if (!prior.chart || !chart)
				return false;

			const bool newObjects = player != prior.player || chart != prior.chart;
			const bool nextNonstopSong = nonstop && prior.seconds && seconds && *prior.seconds > 5.f && *seconds < 2.f;
			return newObjects || nextNonstopSong;
		}
	};
}
