#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace GuitarcadeTunerSkipPolicy {
	inline constexpr std::string_view kCalibrationStageKey = "View.Definition.WRDCalibrationStageId";
	inline constexpr std::string_view kGamesListTunerKey = "View.Definition.TunerStageId";
	inline constexpr std::string_view kChallengesTunerKey = "View.Definition.GameTunerStageId";
	inline constexpr std::string_view kTunerStageId = "Guitarcade_Tuner";
	inline constexpr std::string_view kGameStageId = "Guitarcade_Game";

	// Returns true only for the Guitarcade tuner stage keys. Never skips Gone Wailin'
	// ("View.Definition.WRDCalibrationStageId") or any other stage key.
	constexpr bool ShouldSkipResolveStageKey(std::string_view jsonKey) noexcept {
		if (jsonKey == kCalibrationStageKey)
			return false;

		return jsonKey == kGamesListTunerKey || jsonKey == kChallengesTunerKey;
	}

	// Returns true when Playnexts is assigning the Guitarcade tuner stage ID directly.
	constexpr bool ShouldSkipDirectStageId(std::string_view stageId) noexcept {
		return stageId == kTunerStageId;
	}

	// Expected 5-byte E8 rel32 call instruction bytes for the three Guitarcade sites.
	inline constexpr std::array<std::uint8_t, 5> kGamesListCall2022{ 0xE8, 0x23, 0x27, 0x28, 0x00 };
	inline constexpr std::array<std::uint8_t, 5> kGamesListCallLnp{ 0xE8, 0x63, 0x17, 0x28, 0x00 };
	inline constexpr std::array<std::uint8_t, 5> kChallengesCall2022{ 0xE8, 0xCD, 0xD1, 0x27, 0x00 };
	inline constexpr std::array<std::uint8_t, 5> kChallengesCallLnp{ 0xE8, 0x9D, 0xC0, 0x27, 0x00 };
	inline constexpr std::array<std::uint8_t, 5> kPlaynextsCall2022{ 0xE8, 0xCD, 0x65, 0xE4, 0xFF };
	inline constexpr std::array<std::uint8_t, 5> kPlaynextsCallLnp{ 0xE8, 0x9D, 0x4D, 0xE4, 0xFF };

	// Verify that a 5-byte E8 rel32 call at siteAddr targets expectedTarget.
	constexpr bool CallBytesMatchTarget(std::uint32_t siteAddr, std::uint32_t expectedTarget,
		const std::array<std::uint8_t, 5>& bytes) noexcept {
		if (bytes[0] != 0xE8)
			return false;

		const std::uint32_t rel = static_cast<std::uint32_t>(bytes[1])
			| (static_cast<std::uint32_t>(bytes[2]) << 8)
			| (static_cast<std::uint32_t>(bytes[3]) << 16)
			| (static_cast<std::uint32_t>(bytes[4]) << 24);
		return (siteAddr + 5u + rel) == expectedTarget;
	}
}
