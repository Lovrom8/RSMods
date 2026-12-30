#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Wait on missed notes: when the game counts a note as missed, the song stops until the player plays that note.
// These are the decisions only; the mod reads the game's miss count, the missed note and the detector's onset note,
// and freezes or resumes the song when Step says so.
namespace WaitOnMissedNotesPolicy {
	inline constexpr std::int32_t kNoNote = -1;
	inline constexpr std::int32_t kHighestNote = 127;
	inline constexpr std::size_t kMaxNotes = 6;

	// The MIDI notes that end a wait: the missed note itself, or every note of a missed chord.
	struct NoteTarget {
		std::array<std::int32_t, kMaxNotes> notes{};
		std::size_t count = 0;

		// Ignores anything that is not a MIDI note, a note already held, and notes past the sixth.
		void Add(std::int32_t note) {
			const bool midi = note >= 0 && note <= kHighestNote;
			if (!midi || count == kMaxNotes || Contains(note))
				return;

			notes[count] = note;
			++count;
		}

		bool Contains(std::int32_t note) const {
			for (std::size_t i = 0; i < count; ++i) {
				if (notes[i] == note)
					return true;
			}

			return false;
		}

		bool Empty() const { return count == 0; }
	};

	enum class Action { None, Freeze, Resume };

	// What the mod read from the game this tick.
	struct Frame {
		// The setting is on.
		bool armed = false;
		// The game's own pause flag is set.
		bool paused = false;
		// The freeze flag is set and RSMods did not set it, as in a lesson.
		bool frozenElsewhere = false;
		// The game's running count of missed notes, or -1 when it could not be read.
		std::int32_t missedTotal = -1;
	};

	class Waiter {
	public:
		// True when the game counted a miss since the last call. The first count read, and a count that went down
		// (the song or the section started over), only set the baseline.
		bool CountMisses(std::int32_t missedTotal) {
			if (missedTotal < 0)
				return false;

			const bool newMiss = lastMissed_ >= 0 && missedTotal > lastMissed_;
			lastMissed_ = missedTotal;
			return newMiss;
		}

		void Hold(const NoteTarget& target) {
			target_ = target;
			holding_ = true;
		}

		bool Holding() const { return holding_; }

		const NoteTarget& Target() const { return target_; }

		bool Heard(std::int32_t onsetNote) const { return holding_ && target_.Contains(onsetNote); }

		void Release() {
			holding_ = false;
			target_ = NoteTarget{};
		}

		// A new song: forget the baseline and any wait. The old song's freeze went with its game object.
		void Reset() {
			Release();
			lastMissed_ = -1;
		}

		template <typename Resume>
		bool Reset(Resume&& resume) {
			if (holding_ && !resume())
				return false;

			Reset();
			return true;
		}

	private:
		std::int32_t lastMissed_ = -1;
		bool holding_ = false;
		NoteTarget target_{};
	};

	// One game tick. readMissedNote() returns the NoteTarget of the note the game just counted as missed and
	// readOnsetNote() the detector's onset note or kNoNote; each is called only when its answer decides something,
	// because the second one calls into the game.
	template <typename ReadMissedNote, typename ReadOnsetNote>
	Action Step(Waiter& waiter, const Frame& frame, ReadMissedNote&& readMissedNote, ReadOnsetNote&& readOnsetNote) {
		if (waiter.Holding()) {
			const bool letGo = !frame.armed || frame.paused;
			if (!letGo && !waiter.Heard(readOnsetNote()))
				return Action::None;

			waiter.Release();
			return Action::Resume;
		}

		const bool newMiss = waiter.CountMisses(frame.missedTotal);
		const bool mayFreeze = frame.armed && !frame.paused && !frame.frozenElsewhere;
		if (!newMiss || !mayFreeze)
			return Action::None;

		const NoteTarget target = readMissedNote();
		if (target.Empty())
			return Action::None;

		waiter.Hold(target);
		return Action::Freeze;
	}
}
