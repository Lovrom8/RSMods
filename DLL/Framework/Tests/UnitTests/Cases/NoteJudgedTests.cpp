// A judged note read from a fake game, and the queue that carries it off the game's thread.
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "Mods/NoteJudgedQueue.hpp"

#include <thread>
#include <vector>

using namespace NoteJudgedReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kPlayer = 0x50000000;
	constexpr Address kPlayerType = 0x011D1430;
	constexpr Address kNote = 0x51000000;
	constexpr Address kChart = 0x52000000;

	FakeGameMemory GameWithNote() {
		FakeGameMemory game;
		game.PutPointer(kPlayer, kPlayerType);
		game.PutPointer(kNote + 0x2C, kChart);
		game.Put(kNote + 0xC4, 12.53f);
		game.PutBytes(kChart, std::vector<unsigned char>(0x24).data(), 0x24);
		game.Put(kChart + 0x00, uint32_t{ 0x40002 });
		game.Put(kChart + 0x0C, 12.5f);
		game.Put(kChart + 0x10, uint8_t{ 3 });
		game.Put(kChart + 0x11, uint8_t{ 7 });
		game.Put(kChart + 0x14, int32_t{ 21 });
		game.Put(kChart + 0x20, int32_t{ 4 });
		return game;
	}

	NoteJudged Numbered(int number) {
		NoteJudged note;
		note.chordId = number;
		return note;
	}
}

TEST(NoteJudgedReads, ReadsAHit) {
	const auto note = Read(GameWithNote(), kPlayer, kNote, true);

	ASSERT_TRUE(note);
	EXPECT_EQ(note->player, kPlayer);
	EXPECT_EQ(note->playerType, kPlayerType);
	EXPECT_TRUE(note->hit);
	EXPECT_EQ(note->noteTime, 12.5f);
	EXPECT_EQ(note->hitTime, 12.53f);
	EXPECT_EQ(note->flags, 0x40002u);
	EXPECT_EQ(note->string, 3);
	EXPECT_EQ(note->fret, 7);
	EXPECT_EQ(note->chordId, 21);
	EXPECT_EQ(note->phraseIteration, 4);
}

TEST(NoteJudgedReads, AMissHasNoHitTime) {
	const auto note = Read(GameWithNote(), kPlayer, kNote, false);

	ASSERT_TRUE(note);
	EXPECT_FALSE(note->hit);
	EXPECT_EQ(note->hitTime, 0.f);
}

TEST(NoteJudgedReads, IgnoredNotesAndNotesOutsideAPhraseAreNotCounted) {
	NoteJudged note;
	note.phraseIteration = 0;
	EXPECT_TRUE(IsCounted(note));

	note.flags = 0x40002;
	EXPECT_FALSE(IsCounted(note));

	note.flags = 2;
	note.phraseIteration = -1;
	EXPECT_FALSE(IsCounted(note));
}

TEST(NoteJudgedReads, UnreadableNoteIsSkipped) {
	EXPECT_FALSE(Read(FakeGameMemory{}, kPlayer, kNote, true));
	EXPECT_FALSE(Read(GameWithNote(), kPlayer, 0, true));
	EXPECT_FALSE(Read(GameWithNote(), 0, kNote, true));

	FakeGameMemory game = GameWithNote();
	game.Erase(kChart + 0x20, 4);
	EXPECT_FALSE(Read(game, kPlayer, kNote, true));
}

TEST(NoteJudgedQueue, KeepsOrderAndDropsWhenFull) {
	NoteJudgedQueue queue;
	const int capacity = static_cast<int>(NoteJudgedQueue::kCapacity);
	for (int i = 0; i < capacity + 2; ++i)
		queue.Push(Numbered(i));

	EXPECT_EQ(queue.TakeDropped(), 2u);
	EXPECT_EQ(queue.TakeDropped(), 0u);

	for (int i = 0; i < capacity; ++i) {
		const auto note = queue.Pop();
		ASSERT_TRUE(note);
		EXPECT_EQ(note->chordId, i);
	}
	EXPECT_FALSE(queue.Pop());

	queue.Push(Numbered(7));
	EXPECT_EQ(queue.Pop()->chordId, 7);
}

TEST(NoteJudgedQueue, EveryNoteArrivesOnceOrIsCountedAsDropped) {
	constexpr int kNotes = 50000;
	NoteJudgedQueue queue;
	std::atomic<int> running{ 2 };
	const auto push = [&](int first) {
		for (int i = first; i < first + kNotes; ++i)
			queue.Push(Numbered(i));
		--running;
	};
	std::thread one(push, 0);
	std::thread two(push, kNotes);

	std::vector<int> seen(2 * kNotes);
	const auto drain = [&] {
		while (const auto note = queue.Pop())
			++seen[note->chordId];
	};
	while (running)
		drain();
	one.join();
	two.join();
	drain();

	size_t received = 0;
	for (const int count : seen) {
		EXPECT_LE(count, 1);
		received += count;
	}
	EXPECT_EQ(received + queue.TakeDropped(), seen.size());
}
