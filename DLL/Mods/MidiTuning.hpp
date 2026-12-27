#pragma once

#include <cstdlib>

// The pedal's tuning decisions, without anything from the game, so they run in the portable unit tests.
namespace MidiTuning {
	// A player's tuning as the decisions read it: offsets for strings 0..5, the capo fret and whether the
	// reference pitch is A440 or an octave below.
	struct Tuning {
		const int* offsets;
		int capo;
		bool octaveReference;
	};

	// Bit n of shifts says the pedal can send a shift of n - 12 semitones.
	inline bool CanShift(unsigned shifts, int shift) {
		return shift >= -12 && shift <= 12 && (shifts & (1u << (shift + 12))) != 0;
	}

	// A pitch pedal cannot undo a manual drop on just one string.
	inline bool UniformChange(const int* previous, const int* current, bool bass) {
		if (!previous)
			return false;
		const int shift = current[0] - previous[0];
		for (int i = 1; i < (bass ? 4 : 6); ++i) {
			if (current[i] - previous[i] != shift)
				return false;
		}
		return true;
	}

	// Standard or drop tuning on strings 0..N-1 within the pedal's +/-12 semitone range.
	inline bool StandardOrDropInRange(const int* offsets, bool bass, int tuningOffset) {
		if (!offsets)
			return false;
		const int strings = bass ? 4 : 6;
		const int base = offsets[1];
		for (int i = 2; i < strings; ++i) {
			if (offsets[i] != base)
				return false;
		}
		if (offsets[0] != base && offsets[0] != base - 2)
			return false;
		return std::abs(base + tuningOffset) <= 12;
	}

	// Standard or drop, no capo, the octave reference, and a shift the pedal can send.
	inline bool CoversStandardOrDrop(const Tuning& tuning, bool bass, int tuningOffset, unsigned shifts) {
		if (!tuning.offsets || tuning.capo != 0 || !tuning.octaveReference)
			return false;
		return StandardOrDropInRange(tuning.offsets, bass, tuningOffset)
			&& CanShift(shifts, tuning.offsets[1] + tuningOffset);
	}

	// Every string moved by the same amount, between tunings whose shifts the pedal can send. A previous shift
	// it cannot send means the player retuned by hand, so the guitar is not where the pedal left it.
	inline bool CoversUniformShift(const Tuning& previous, const Tuning& current, bool bass, int tuningOffset,
		unsigned shifts) {
		if (!previous.offsets || !current.offsets || !previous.octaveReference || !current.octaveReference)
			return false;

		const int strings = bass ? 4 : 6;
		for (int i = 1; i < strings; ++i) {
			if (current.offsets[i] != current.offsets[0])
				return false;
		}

		const bool currentSendable = CanShift(shifts, current.offsets[0] + tuningOffset);
		const bool previousSendable = CanShift(shifts, previous.offsets[0] + tuningOffset);

		return currentSendable && previousSendable && UniformChange(previous.offsets, current.offsets, bass);
	}

	// Both tunings are standard or drop, so the pedal covers the move and the pre-song tuner can be skipped.
	inline bool SkipsPreSongTuner(bool skipMode, const Tuning& previous, const Tuning& current, bool bass,
		int tuningOffset, unsigned shifts) {
		return skipMode && CoversStandardOrDrop(previous, bass, tuningOffset, shifts)
			&& CoversStandardOrDrop(current, bass, tuningOffset, shifts);
	}

	// The game's tuning checks answer "unchanged" when this is true. Skip mode adds standard and drop moves to
	// the uniform shifts the pedal always covered.
	inline bool PlaysTuningChange(bool skipMode, const Tuning& previous, const Tuning& current, bool bass,
		int tuningOffset, unsigned shifts) {
		return SkipsPreSongTuner(skipMode, previous, current, bass, tuningOffset, shifts)
			|| CoversUniformShift(previous, current, bass, tuningOffset, shifts);
	}
}
