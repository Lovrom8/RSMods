#pragma once

#include <array>
#include <optional>

#include "Tuning.h"

namespace SongTuning {
	// Returns nullopt until the player has a readable song chart. E Standard is all zeros.
	std::optional<std::array<byte, 6>> GetCurrentTuning(bool verbose = false, unsigned playerIndex = 0);
	// resolved is false while the tuning cannot be read yet, so the caller retries instead of deciding.
	bool IsExtendedRangeSong(bool* resolved = nullptr);
	std::array<int, 2> GetHighestLowestString(bool bass = false);
	std::array<int, 2> GetHighestLowestString(Tuning tuningOverride, bool bass = false);
	bool IsSongInDrop(Tuning tuning);
	bool IsSongInStandard(Tuning tuning);
	int GetTrueTuning();
	/// resolved is false when no reference could be read; the return is then 440 and must not decide an octave.
	int GetTrueTuning(bool* resolved);
	/// What note detection takes for A, in Hz: 440 at concert pitch. resolved is false while it can't be read.
	float GetTrueTuningHz(bool* resolved);
	/// Player 1's note detection object, where the reference is stamped; 0 while it can't be found.
	uintptr_t PlayerOneDetection();
	/// The reference builder's hook, on the game's loading thread: never allocates, locks or logs.
	void OnPitchReferenceBuilt(uintptr_t detection) noexcept;
	void InstallTunerHook();
	Tuning GetTuningAtTuner(bool logFailures = true);
	bool IsPlayerOnBass();

	enum class Path { Unknown = -1, Lead = 0, Rhythm = 1, Bass = 2 };
	Path GetPath(bool* resolved, unsigned playerIndex = 0); // The arrangement route; works in songs too, unlike the tuner.
	bool IsOnBassPath(); // GetPath when the game can tell, else what the last tuner saw.
	bool IsExtendedRangeTuner(bool* resolved = nullptr);
};
