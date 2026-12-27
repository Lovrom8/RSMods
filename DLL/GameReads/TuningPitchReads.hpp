#pragma once

#include "../Framework/GameMemory.hpp"

#include <cmath>

// NoteDetection::GetTuningNote for player 1, read instead of called, written against GameMemory so a test can lay
// the detector out. The function's bytes (SeptSites/LnpSites kTuningNote) are the caller's check.
namespace TuningPitchReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// The root global holds the detector manager; player 1's detector is at +0x10.
	inline constexpr GameAddress kPlayerOneDetector = 0x10;
	inline constexpr GameAddress kDetectorDsp = 0x4;
	inline constexpr GameAddress kDetectorAnalysis = 0x8;
	inline constexpr GameAddress kAnalysisDsp = 0x4;
	// The analysis DSP's peak strength and level in dB: below 10 or -70 dB the game reports no pitch.
	inline constexpr GameAddress kPeakStrength = 0xD94;
	inline constexpr GameAddress kLevelDb = 0xCE8;
	inline constexpr float kMinimumPeakStrength = 10.0f;
	inline constexpr float kMinimumLevelDb = -70.0f;
	// The tuning pitch, a MIDI note with a fraction.
	inline constexpr GameAddress kTuningPitch = 0xD98;

	inline constexpr float kNoPitch = -1.0f;

	// The pitch the game's tuner would read for player 1, or kNoPitch, as the game returns it, when there is none or
	// any link cannot be read.
	inline float ReadTuningNote(const GameMemory& memory, GameAddress rootGlobal) {
		const auto root = memory.Read<GameAddress>(rootGlobal);
		if (!root)
			return kNoPitch;

		const auto detector = memory.ReadPointer(*root, kPlayerOneDetector);
		const auto dsp = detector ? memory.ReadPointer(*detector, kDetectorDsp) : std::nullopt;
		const auto analysis = detector ? memory.ReadPointer(*detector, kDetectorAnalysis) : std::nullopt;
		const auto analysisDsp = analysis ? memory.Read<GameAddress>(*analysis + kAnalysisDsp) : std::nullopt;
		if (!dsp || !analysisDsp)
			return kNoPitch;

		// The game skips the strength check when the analysis object has no DSP yet.
		if (*analysisDsp) {
			const auto peak = memory.Read<float>(*analysisDsp + kPeakStrength);
			const auto level = memory.Read<float>(*analysisDsp + kLevelDb);
			const bool heard = peak && level && *peak >= kMinimumPeakStrength && *level >= kMinimumLevelDb;
			if (!heard)
				return kNoPitch;
		}

		const auto pitch = memory.Read<float>(*dsp + kTuningPitch);
		return pitch && std::isfinite(*pitch) ? *pitch : kNoPitch;
	}
}
