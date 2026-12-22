#pragma once

#include <optional>

// Extended Range detection retries and colour-scheme choice, with no game calls, so both are testable.
namespace ExtendedRangePolicy {
	// Unreadable tuning is retried about once a second, then the song or tuner is decided as not Extended Range.
	inline constexpr unsigned kMaxFailedReads = 10;

	enum class DetectionOutcome { Accept, Retry, GiveUp };

	// failedReads counts the unresolved reads so far, this one included. Resolved reads always accept.
	inline DetectionOutcome DecideDetection(bool resolved, unsigned failedReads) {
		if (resolved) return DetectionOutcome::Accept;
		return failedReads < kMaxFailedReads ? DetectionOutcome::Retry : DetectionOutcome::GiveUp;
	}

	// A chart with a reference pitch this low (A220) sounds an octave under its written tuning, as low bass charts do.
	inline constexpr int kOctaveDownReference = 260;

	// Is a tuning low enough for Extended Range? lowest and threshold are semitones from E standard. A drop tuning
	// counts from the threshold when the player allows it, otherwise only once its other five strings are that low too.
	inline bool IsLowEnough(int lowest, bool dropTuning, int threshold, bool allowDropTunings) {
		const bool wholeTuningCounts = !dropTuning || allowDropTunings;
		return lowest <= (wholeTuningCounts ? threshold : threshold - 2);
	}

	// Extended Range or not, or nullopt when that depends on a reference pitch that could not be read. The reference
	// only ever lowers a tuning, so one that is already low enough needs no reference. The game has none in
	// Disconnected mode.
	inline std::optional<bool> DecideTuning(int lowest, bool dropTuning, int threshold, bool allowDropTunings,
		std::optional<int> reference) {
		if (IsLowEnough(lowest, dropTuning, threshold, allowDropTunings)) return true;
		if (!reference) return std::nullopt;

		return *reference <= kOctaveDownReference
			&& IsLowEnough(lowest - 12, dropTuning, threshold, allowDropTunings);
	}

	// The tuner is read every poll instead of after a fixed wait. One read can catch the tuner mid-update, so an
	// answer counts once two resolved reads in a row agree; an unresolved read starts over.
	struct StableReading {
		bool hasCandidate = false;
		bool candidate = false;

		// True when value is settled: the previous read was resolved and gave the same answer.
		bool Feed(bool resolved, bool value) {
			if (!resolved) {
				hasCandidate = false;
				return false;
			}

			const bool settled = hasCandidate && candidate == value;
			hasCandidate = true;
			candidate = value;
			return settled;
		}

		void Reset() { hasCandidate = false; }
	};

	// What the custom-colour scheme should be before the string table is written.
	enum class SchemeChoice { Untouched, Extended, Default };

	// Song beats tuner, tuner beats lesson; the same priority the string pass used before the write.
	inline SchemeChoice ChooseScheme(bool ownsScheme, bool songAttempted, bool songExtended,
		bool tunerAttempted, bool tunerExtended, bool lesson) {
		if (!ownsScheme) return SchemeChoice::Untouched;
		if (songAttempted) return songExtended ? SchemeChoice::Extended : SchemeChoice::Default;
		if (tunerAttempted) return tunerExtended ? SchemeChoice::Extended : SchemeChoice::Default;
		if (lesson) return SchemeChoice::Default;
		return SchemeChoice::Untouched;
	}
}
