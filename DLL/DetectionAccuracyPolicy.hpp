#pragma once

#include <array>
#include <bit>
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

	// The float the tuner and the calibration meter compare a detected note against to call it a bass. The game's 33.0 is A1.
	inline constexpr int kStockBassThreshold = 33;
	inline constexpr int kHighestBassThreshold = 64;

	constexpr int ClampBassThreshold(int value) {
		return value < kStockBassThreshold ? kStockBassThreshold
			: value > kHighestBassThreshold ? kHighestBassThreshold : value;
	}

	constexpr std::array<std::uint8_t, 4> Int32Bytes(std::int32_t value) {
		const auto bits = static_cast<std::uint32_t>(value);
		return { static_cast<std::uint8_t>(bits), static_cast<std::uint8_t>(bits >> 8),
			static_cast<std::uint8_t>(bits >> 16), static_cast<std::uint8_t>(bits >> 24) };
	}

	// The four bytes of the float the bass threshold becomes, little endian.
	constexpr std::array<std::uint8_t, 4> BassThresholdBytes(int note) {
		return Int32Bytes(static_cast<std::int32_t>(std::bit_cast<std::uint32_t>(
			static_cast<float>(ClampBassThreshold(note)))));
	}
}
