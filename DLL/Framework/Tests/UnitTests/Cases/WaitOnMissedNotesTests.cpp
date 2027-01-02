// Wait on missed notes: when the song stops and goes on, and what is read of the missed note, against a fake game laid
// out the way the game's missed-note component and its rating record are.

#include "WaitOnMissedNotesPolicy.hpp"
#include "GameReads/MissedNoteReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <array>
#include <initializer_list>

using namespace WaitOnMissedNotesPolicy;

namespace {
	NoteTarget Notes(std::initializer_list<std::int32_t> notes) {
		NoteTarget target;
		for (const std::int32_t note : notes)
			target.Add(note);

		return target;
	}

	Frame Playing(std::int32_t missedTotal) {
		Frame frame;
		frame.armed = true;
		frame.missedTotal = missedTotal;
		return frame;
	}

	// Runs one tick and counts the reads Step asked for.
	struct Tick {
		NoteTarget missed;
		std::int32_t onset = kNoNote;
		int missedReads = 0;
		int onsetReads = 0;

		Action Run(Waiter& waiter, const Frame& frame) {
			const auto readMissed = [this] {
				++missedReads;
				return missed;
			};
			const auto readOnset = [this] {
				++onsetReads;
				return onset;
			};
			return Step(waiter, frame, readMissed, readOnset);
		}
	};

	// A waiter holding E2 (MIDI 40) after a first miss.
	Waiter HoldingE2() {
		Waiter waiter;
		Tick tick;
		tick.missed = Notes({ 40 });
		tick.Run(waiter, Playing(0));
		tick.Run(waiter, Playing(1));
		return waiter;
	}
}

TEST(WaitOnMissedNotes, TargetKeepsMidiNotesOnce) {
	const NoteTarget target = Notes({ -1, 40, 40, 128, 45, 50, 55, 59, 64, 69 });

	EXPECT_EQ(target.count, 6u);
	EXPECT_TRUE(target.Contains(40) && target.Contains(64));
	EXPECT_FALSE(target.Contains(-1)) << "an unused chord string is not a note";
	EXPECT_FALSE(target.Contains(128));
	EXPECT_FALSE(target.Contains(69)) << "a chord has at most six notes";
}

TEST(WaitOnMissedNotes, FirstCountOnlySetsTheBaseline) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });

	EXPECT_EQ(tick.Run(waiter, Playing(7)), Action::None) << "misses made before the wait was armed";
	EXPECT_EQ(tick.missedReads, 0);
	EXPECT_FALSE(waiter.Holding());
}

TEST(WaitOnMissedNotes, NewMissFreezesOnThatNote) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(3));

	EXPECT_EQ(tick.Run(waiter, Playing(4)), Action::Freeze);
	EXPECT_EQ(tick.missedReads, 1);
	EXPECT_TRUE(waiter.Holding());
	EXPECT_EQ(tick.onsetReads, 0) << "the detector is not called before the song is frozen";
}

TEST(WaitOnMissedNotes, SameCountDoesNothing) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(3));

	EXPECT_EQ(tick.Run(waiter, Playing(3)), Action::None);
	EXPECT_EQ(tick.missedReads, 0);
}

TEST(WaitOnMissedNotes, RestartedCountDoesNotFreeze) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(9));

	EXPECT_EQ(tick.Run(waiter, Playing(2)), Action::None) << "the section started over";
	EXPECT_EQ(tick.Run(waiter, Playing(3)), Action::Freeze) << "the next miss after the restart";
}

TEST(WaitOnMissedNotes, UnreadCountKeepsTheBaseline) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(3));

	EXPECT_EQ(tick.Run(waiter, Playing(-1)), Action::None);
	EXPECT_EQ(tick.Run(waiter, Playing(4)), Action::Freeze);
}

TEST(WaitOnMissedNotes, MissWithoutANoteDoesNotFreeze) {
	Waiter waiter;
	Tick tick;
	tick.Run(waiter, Playing(0));

	EXPECT_EQ(tick.Run(waiter, Playing(1)), Action::None) << "the game kept no rating for this miss";
	EXPECT_EQ(tick.missedReads, 1);
	EXPECT_FALSE(waiter.Holding());
}

TEST(WaitOnMissedNotes, WrongNoteKeepsWaiting) {
	Waiter waiter = HoldingE2();
	Tick tick;
	tick.onset = 41;

	EXPECT_EQ(tick.Run(waiter, Playing(1)), Action::None);
	tick.onset = kNoNote;
	EXPECT_EQ(tick.Run(waiter, Playing(1)), Action::None);
	EXPECT_TRUE(waiter.Holding());
	EXPECT_EQ(tick.onsetReads, 2);
}

TEST(WaitOnMissedNotes, RightNoteResumes) {
	Waiter waiter = HoldingE2();
	Tick tick;
	tick.onset = 40;

	EXPECT_EQ(tick.Run(waiter, Playing(1)), Action::Resume);
	EXPECT_FALSE(waiter.Holding());
	EXPECT_EQ(tick.Run(waiter, Playing(1)), Action::None) << "the waited miss does not freeze again";
}

TEST(WaitOnMissedNotes, AnyNoteOfAMissedChordResumes) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ -1, 47, 52, -1, -1, -1 });
	tick.Run(waiter, Playing(5));
	ASSERT_EQ(tick.Run(waiter, Playing(6)), Action::Freeze);

	tick.onset = 45;
	EXPECT_EQ(tick.Run(waiter, Playing(6)), Action::None);
	tick.onset = 52;
	EXPECT_EQ(tick.Run(waiter, Playing(6)), Action::Resume);
}

TEST(WaitOnMissedNotes, SwitchingOffResumesWithoutTheDetector) {
	Waiter waiter = HoldingE2();
	Tick tick;
	Frame off = Playing(1);
	off.armed = false;

	EXPECT_EQ(tick.Run(waiter, off), Action::Resume);
	EXPECT_EQ(tick.onsetReads, 0);
	EXPECT_FALSE(waiter.Holding());
}

TEST(WaitOnMissedNotes, PauseEndsTheWait) {
	Waiter waiter = HoldingE2();
	Tick tick;
	Frame paused = Playing(1);
	paused.paused = true;

	EXPECT_EQ(tick.Run(waiter, paused), Action::Resume);
	EXPECT_EQ(tick.onsetReads, 0);
}

TEST(WaitOnMissedNotes, NoFreezeWhilePausedAndNoLateFreezeAfter) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(1));
	Frame paused = Playing(2);
	paused.paused = true;

	EXPECT_EQ(tick.Run(waiter, paused), Action::None);
	EXPECT_EQ(tick.Run(waiter, Playing(2)), Action::None) << "a miss counted during the pause is not waited on later";
}

TEST(WaitOnMissedNotes, LeavesAnotherFreezeAlone) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	tick.Run(waiter, Playing(1));
	Frame lesson = Playing(2);
	lesson.frozenElsewhere = true;

	EXPECT_EQ(tick.Run(waiter, lesson), Action::None);
	EXPECT_FALSE(waiter.Holding());
}

TEST(WaitOnMissedNotes, OffNeverFreezes) {
	Waiter waiter;
	Tick tick;
	tick.missed = Notes({ 40 });
	Frame off = Playing(1);
	off.armed = false;
	tick.Run(waiter, off);
	off.missedTotal = 2;

	EXPECT_EQ(tick.Run(waiter, off), Action::None);
	EXPECT_EQ(tick.missedReads, 0);
}

TEST(WaitOnMissedNotes, ResetResumesBeforeDroppingTheHoldAndRetriesOnFailure) {
	Waiter waiter = HoldingE2();
	int attempts = 0;
	const auto resume = [&] {
		EXPECT_TRUE(waiter.Holding());
		return ++attempts == 2;
	};

	EXPECT_FALSE(waiter.Reset(resume));
	EXPECT_TRUE(waiter.Holding());
	EXPECT_TRUE(waiter.Reset(resume));
	EXPECT_FALSE(waiter.Holding());
	EXPECT_TRUE(waiter.Reset(resume));
	EXPECT_EQ(attempts, 2);
}

TEST(WaitOnMissedNotes, ResetForgetsTheBaseline) {
	Waiter waiter = HoldingE2();
	waiter.Reset();
	Tick tick;
	tick.missed = Notes({ 40 });

	EXPECT_FALSE(waiter.Holding());
	EXPECT_EQ(tick.Run(waiter, Playing(2)), Action::None) << "a new song starts from its own count";
}

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kMissedBeat = 0x52000000;
	constexpr Address kRating = 0x52001000;
	constexpr Address kChord = 0x52002000;
	constexpr Address kCounters = 0x52003000;
	constexpr Address kGame = 0x52004000;
}

TEST(MissedNoteReads, SingleNoteIsTheRatingsNote) {
	FakeGameMemory game;
	game.PutPointer(kMissedBeat + MissedNoteReads::kMissedRating, kRating);
	game.Put<std::int32_t>(kRating + MissedNoteReads::kRatingNote, 52);
	game.PutPointer(kRating + MissedNoteReads::kRatingChord, 0);

	const NoteTarget target = MissedNoteReads::MissedNote(game, kMissedBeat);

	EXPECT_EQ(target.count, 1u);
	EXPECT_TRUE(target.Contains(52));
}

TEST(MissedNoteReads, ChordIsEveryNoteOfItsRecord) {
	FakeGameMemory game;
	game.PutPointer(kMissedBeat + MissedNoteReads::kMissedRating, kRating);
	game.Put<std::int32_t>(kRating + MissedNoteReads::kRatingNote, -1);
	game.PutPointer(kRating + MissedNoteReads::kRatingChord, kChord);
	game.Put(kChord + MissedNoteReads::kChordNotes, std::array<std::int32_t, 6>{ 40, 47, 52, -1, -1, -1 });

	const NoteTarget target = MissedNoteReads::MissedNote(game, kMissedBeat);

	EXPECT_EQ(target.count, 3u);
	EXPECT_TRUE(target.Contains(40) && target.Contains(47) && target.Contains(52));
}

TEST(MissedNoteReads, NoRatingIsNoTarget) {
	FakeGameMemory game;
	game.PutPointer(kMissedBeat + MissedNoteReads::kMissedRating, 0);

	EXPECT_TRUE(MissedNoteReads::MissedNote(game, kMissedBeat).Empty()) << "the game cleared the rating";
	EXPECT_TRUE(MissedNoteReads::MissedNote(game, 0).Empty());
}

TEST(MissedNoteReads, UnreadableChordIsNoTarget) {
	FakeGameMemory game;
	game.PutPointer(kMissedBeat + MissedNoteReads::kMissedRating, kRating);
	game.Put<std::int32_t>(kRating + MissedNoteReads::kRatingNote, 52);
	game.PutPointer(kRating + MissedNoteReads::kRatingChord, kChord);

	EXPECT_TRUE(MissedNoteReads::MissedNote(game, kMissedBeat).Empty()) << "never falls back to the single note field";
}

TEST(MissedNoteReads, MissedTotal) {
	FakeGameMemory game;
	game.Put<std::int32_t>(kCounters + MissedNoteReads::kMissedTotal, 12);

	EXPECT_EQ(MissedNoteReads::MissedTotal(game, kCounters), 12);
	EXPECT_EQ(MissedNoteReads::MissedTotal(game, 0), -1);
	game.Put<std::int32_t>(kCounters + MissedNoteReads::kMissedTotal, -3);
	EXPECT_EQ(MissedNoteReads::MissedTotal(game, kCounters), -1);
}

TEST(MissedNoteReads, GameFlags) {
	FakeGameMemory game;
	game.Put<std::uint32_t>(kGame + MissedNoteReads::kGameFlags, MissedNoteReads::kFreezeFlag);

	EXPECT_EQ(MissedNoteReads::GameFlags(game, kGame), MissedNoteReads::kFreezeFlag);
	EXPECT_FALSE(MissedNoteReads::GameFlags(game, 0).has_value());
	EXPECT_FALSE(MissedNoteReads::GameFlags(game, kGame + 0x100).has_value());
}
