#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

// Turns the Nonstop Play length setting into the session length, in seconds, that the game's
// "is time up" check compares the elapsed time against.
namespace NonStopPlayLengthPolicy {
	enum class Mode { Game, Custom, NoLimit };

	// Setting values, in the order the GUI lists them.
	inline constexpr std::string_view kGameChoice = "off";
	inline constexpr std::string_view kCustomChoice = "custom";
	inline constexpr std::string_view kNoLimitChoice = "no limit";

	inline constexpr int kMaxHours = 24;
	inline constexpr int kMinTotalMinutes = 1;
	inline constexpr int kMaxTotalMinutes = kMaxHours * 60;

	// The game reads the length as an unsigned int and compares it as a double. The largest positive signed value
	// skips its unsigned correction and is about 68 years, so the session never runs out.
	inline constexpr std::uint32_t kNoLimitSeconds = 0x7FFFFFFF;

	inline Mode ParseMode(std::string_view value) {
		if (value == kCustomChoice)
			return Mode::Custom;
		if (value == kNoLimitChoice)
			return Mode::NoLimit;
		return Mode::Game;
	}

	// The length to report for a mode that replaces the game's own; Game mode never reaches the hook.
	// A custom length is hours plus minutes, kept between 1 minute and 24 hours.
	inline std::uint32_t SessionSeconds(Mode mode, int hours, int minutes) {
		if (mode == Mode::NoLimit)
			return kNoLimitSeconds;

		const long long requested = static_cast<long long>(hours) * 60 + minutes;
		const long long total = std::clamp<long long>(requested, kMinTotalMinutes, kMaxTotalMinutes);
		return static_cast<std::uint32_t>(total) * 60u;
	}
}
