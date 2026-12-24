#pragma once

#include <cstddef>
#include <cstdint>

// What the detection accuracy mods write into the game, and the values their settings may take.
namespace DetectionAccuracyPolicy {
	// CalcPeakFrequency reads the note table at [L-1] in the interval from lag L to L+1. The table index is a one byte
	// displacement: the game's -4 (the entry for lag L-1) becomes 0 (the entry for lag L).
	inline constexpr std::uint8_t kPeakIndexStock = 0xFC;
	inline constexpr std::uint8_t kPeakIndexFixed = 0x00;
	// The index byte's place in the CalcPeakFrequency span (SeptSites/LnpSites kPeakSecondInterval).
	inline constexpr std::size_t kPeakIndexOffset = 9;
}
