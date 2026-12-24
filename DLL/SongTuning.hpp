#pragma once

#include <array>
#include <optional>

#include "Tuning.h"

namespace SongTuning {
	inline constexpr unsigned char currentPrologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14, 0x56, 0x8B, 0xF0 };
	struct GameTuning {
		int offsets[6] = {};
		double cents = 0.0;
	};

	struct SelectedTuning {
		std::array<byte, 6> strings;
		int reference;
	};

	std::optional<SelectedTuning> GetSelectedTuning(unsigned player);
	std::optional<int> GetArrangementReference(unsigned player, bool multiplayer);

	bool ReadTuning(unsigned player, bool previous, GameTuning* out);
	inline constexpr double kOctaveDownCents = -1200.0;
	// Returns nullopt until the player has a readable song chart. E Standard is all zeros.
	std::optional<std::array<byte, 6>> GetCurrentTuning(bool verbose = false, unsigned playerIndex = 0);
	// resolved is false while the tuning cannot be read yet, so the caller retries instead of deciding.
	bool IsExtendedRangeSong(bool* resolved = nullptr, unsigned playerIndex = 0);
	std::array<int, 2> GetHighestLowestString(bool bass = false);
	std::array<int, 2> GetHighestLowestString(Tuning tuningOverride, bool bass = false);
	bool IsSongInDrop(Tuning tuning);
	bool IsSongInStandard(Tuning tuning);
	int GetTrueTuning();
	// resolved is false when no reference could be read; the return is then 440 and must not decide an octave.
	int GetTrueTuning(bool* resolved, unsigned playerIndex = 0);
	// What note detection takes for A, in Hz: 440 at concert pitch. resolved is false while it can't be read.
	float GetTrueTuningHz(bool* resolved, unsigned playerIndex = 0);
	// Player 1's note detection object, where the reference is stamped; 0 while it can't be found.
	uintptr_t PlayerOneDetection();
	// The reference builder's hook, on the game's loading thread: never allocates, locks or logs.
	void OnPitchReferenceBuilt(uintptr_t detection) noexcept;
	void InstallTunerHook();
	Tuning GetTuningAtTuner(bool logFailures = true);
	bool IsPlayerOnBass();

	enum class Path { Unknown = -1, Lead = 0, Rhythm = 1, Bass = 2 };
	Path GetPath(bool* resolved, unsigned playerIndex = 0); // The arrangement route; works in songs too, unlike the tuner.
	bool IsOnBassPath(); // GetPath when the game can tell, else what the last tuner saw.
	// quiet: no per-read log lines, for callers that read every poll and log the outcome themselves.
	bool IsExtendedRangeTuner(bool* resolved = nullptr, bool quiet = false, unsigned playerIndex = 0);
};
