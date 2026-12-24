// What note detection hears, read from a detector laid out like the game's.
#include "GameReads/HeardNoteReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <cstdint>
#include <limits>

using namespace HeardNoteReads;

namespace {
	constexpr GameAddress kManager = 0x135F57C;
	constexpr GameAddress kGuitarList = 0x20000;
	constexpr GameAddress kPlayerOne = 0x21000;
	constexpr GameAddress kPlayerTwo = 0x22000;
	constexpr GameAddress kScriptListener = 0x23000;
	constexpr GameAddress kClock = 0x24000;
	constexpr GameAddress kDetectorObject = 0x30000;
	constexpr GameAddress kReadings = 0x40000;
	constexpr std::int32_t kCapacity = 16;

	constexpr int kA2 = 45;
	constexpr int kB2 = 47;

	// Sixteen readings a hundredth of a second apart, the newest in the third slot, all with a ringing A2.
	class HeardNoteReadsTest : public testing::Test {
	protected:
		FakeGameMemory memory;

		void SetUp() override {
			memory.PutPointer(kManager, kGuitarList);
			memory.PutPointer(kGuitarList + 0x10, kPlayerOne);
			memory.PutPointer(kGuitarList + 0x14, 0);
			memory.PutPointer(kPlayerOne + 0x4, kDetectorObject);
			memory.PutPointer(kPlayerOne + 0x8, kScriptListener);
			memory.PutPointer(kScriptListener, kClock);

			memory.Put(kDetectorObject + 0xD38, 90.0f);
			memory.Put(kDetectorObject + 0xDD8, -20.0f);
			memory.Put(kDetectorObject + 0x11EC, 1);
			PutHistory(2, kCapacity);
			PutTime(100.0);
			for (int back = 0; back < kCapacity; ++back)
				PutNote(back, kA2);
			PutLatestNote(kA2);
		}

		static GameAddress ReadingAt(int back) {
			return kReadings + static_cast<GameAddress>((2 - back + kCapacity) % kCapacity) * 0x7D0;
		}

		void PutHistory(std::int32_t newest, std::int32_t count, std::int32_t capacity = kCapacity) {
			memory.Put(kDetectorObject + 0xDB8, History{ kReadings, newest, capacity, 0, count });
		}

		// Moves the clock and every reading, and forgets the picks.
		void PutTime(double now) {
			memory.Put(kClock + 0x30, now);
			for (int back = 0; back < kCapacity; ++back) {
				memory.Put(ReadingAt(back) + 0x730, now - back * 0.01);
				memory.Put<std::uint8_t>(ReadingAt(back) + 0x7B5, 0);
			}
		}

		void PutPick(int back) {
			memory.Put<std::uint8_t>(ReadingAt(back) + 0x7B5, 1);
		}

		// A bass's note has a place of its own.
		void PutNote(int back, int note) {
			memory.Put(ReadingAt(back) + 0x14, note);
			memory.Put(ReadingAt(back) + 0x0C, note - 12);
		}

		void PutLatestNote(int note) {
			memory.Put(kDetectorObject + 0x5E8 + 0x14, note);
			memory.Put(kDetectorObject + 0x5E8 + 0x0C, note - 12);
		}

		int NoteNow() const {
			const auto hearing = Read(memory, kManager, 0);
			return hearing ? hearing->note : -2;
		}
	};
}

TEST_F(HeardNoteReadsTest, ReadsTheNoteAndWhenItWasPicked) {
	PutPick(4);
	const auto hearing = Read(memory, kManager, 0);
	ASSERT_TRUE(hearing);
	EXPECT_EQ(hearing->note, kA2);
	EXPECT_DOUBLE_EQ(hearing->now, 100.0);
	EXPECT_DOUBLE_EQ(hearing->pickedAt.value_or(0.0), 99.96);
}

TEST_F(HeardNoteReadsTest, ReadsABassesNoteFromItsOwnPlace) {
	memory.Put(kDetectorObject + 0x11EC, 2);
	EXPECT_EQ(NoteNow(), kA2 - 12);
	EXPECT_EQ(ReadLatestNote(memory, kManager, 0), kA2 - 12);
}

TEST_F(HeardNoteReadsTest, HearsNoNoteTheGameWouldNotTake) {
	PutNote(1, kB2);
	EXPECT_EQ(NoteNow(), -1) << "the last two readings differ";
	PutNote(1, kA2);

	memory.Put(kDetectorObject + 0xDD8, -55.1f);
	EXPECT_EQ(NoteNow(), -1) << "too quiet";
	memory.Put(kDetectorObject + 0xDD8, -55.0f);
	EXPECT_EQ(NoteNow(), kA2) << "just loud enough";

	memory.Put(kDetectorObject + 0xD38, 49.9f);
	EXPECT_EQ(NoteNow(), -1) << "too uncertain";
	memory.Put(kDetectorObject + 0xD38, std::numeric_limits<float>::quiet_NaN());
	EXPECT_EQ(NoteNow(), -1) << "no number";
	memory.Put(kDetectorObject + 0xD38, 50.0f);
	EXPECT_EQ(NoteNow(), kA2) << "just certain enough";

	memory.Put(kDetectorObject + 0x11EC, 0);
	EXPECT_EQ(NoteNow(), -1) << "an instrument RSMods doesn't know";
}

TEST_F(HeardNoteReadsTest, HearsNoNoteWithoutOne) {
	PutNote(0, -1);
	PutNote(1, -1);
	EXPECT_EQ(NoteNow(), -1);

	PutNote(0, 128);
	PutNote(1, 128);
	EXPECT_EQ(NoteNow(), -1) << "beyond MIDI's notes";

	PutHistory(2, 1);
	EXPECT_EQ(NoteNow(), -1) << "a single reading so far";
}

TEST_F(HeardNoteReadsTest, LeavesOutAPickTheNoteMayNotShowYet) {
	PutPick(0);
	PutPick(1);
	EXPECT_FALSE(Read(memory, kManager, 0)->pickedAt);

	PutPick(2);
	EXPECT_DOUBLE_EQ(Read(memory, kManager, 0)->pickedAt.value_or(0.0), 99.98);
}

TEST_F(HeardNoteReadsTest, ForgetsAnOldPick) {
	PutPick(5);
	memory.Put(ReadingAt(5) + 0x730, 99.4);
	EXPECT_FALSE(Read(memory, kManager, 0)->pickedAt);

	memory.Put(ReadingAt(5) + 0x730, std::numeric_limits<double>::quiet_NaN());
	EXPECT_FALSE(Read(memory, kManager, 0)->pickedAt) << "a reading without a time";
}

TEST_F(HeardNoteReadsTest, IsEmptyWhileTheGameIsNotListening) {
	EXPECT_FALSE(Read(memory, kManager, 1)) << "nobody plays as player 2";
	EXPECT_FALSE(Read(memory, kManager, 2)) << "there is no third player";
	EXPECT_FALSE(Read(FakeGameMemory{}, kManager, 0)) << "no pitch manager yet";
	EXPECT_FALSE(ReadLatestNote(memory, kManager, 1));

	memory.PutPointer(kPlayerOne + 0x8, 0);
	EXPECT_FALSE(Read(memory, kManager, 0)) << "no clock";
	EXPECT_EQ(ReadLatestNote(memory, kManager, 0), kA2) << "which the latest note doesn't need";

	memory.PutPointer(kPlayerOne + 0x4, 0);
	EXPECT_FALSE(ReadLatestNote(memory, kManager, 0)) << "no detector";
}

TEST_F(HeardNoteReadsTest, RefusesABrokenHistory) {
	PutHistory(kCapacity, kCapacity);
	EXPECT_FALSE(Read(memory, kManager, 0)) << "the newest reading is outside it";
	PutHistory(-1, kCapacity);
	EXPECT_FALSE(Read(memory, kManager, 0));
	PutHistory(2, kCapacity + 1);
	EXPECT_FALSE(Read(memory, kManager, 0)) << "more readings than fit";
	PutHistory(0, 0, 0);
	EXPECT_FALSE(Read(memory, kManager, 0)) << "no room for any";
	PutHistory(0, 0, 1 << 20);
	EXPECT_FALSE(Read(memory, kManager, 0)) << "room for far too many";
}

TEST_F(HeardNoteReadsTest, SurvivesReadingsFreedMeanwhile) {
	PutPick(4);
	memory.ChangeAfterReading(kDetectorObject + 0xDB8, [this] { memory.Erase(kReadings, kCapacity * 0x7D0); });
	const auto hearing = Read(memory, kManager, 0);
	ASSERT_TRUE(hearing);
	EXPECT_EQ(hearing->note, -1);
	EXPECT_FALSE(hearing->pickedAt);
}

TEST_F(HeardNoteReadsTest, ReadsAPlayerTwoOfTheirOwn) {
	memory.PutPointer(kGuitarList + 0x14, kPlayerTwo);
	memory.PutPointer(kPlayerTwo + 0x4, kDetectorObject);
	memory.PutPointer(kPlayerTwo + 0x8, kScriptListener);
	memory.PutPointer(kGuitarList + 0x10, 0);
	EXPECT_EQ(Read(memory, kManager, 1)->note, kA2);
	EXPECT_FALSE(Read(memory, kManager, 0));
}

TEST_F(HeardNoteReadsTest, TheLatestNoteIsReadHoweverUnsure) {
	memory.Put(kDetectorObject + 0xDD8, -80.0f);
	EXPECT_EQ(ReadLatestNote(memory, kManager, 0), kA2);
	PutLatestNote(-1);
	EXPECT_EQ(ReadLatestNote(memory, kManager, 0), -1);
	memory.Put(kDetectorObject + 0x11EC, 7);
	EXPECT_FALSE(ReadLatestNote(memory, kManager, 0));
}

TEST_F(HeardNoteReadsTest, TellsTheSameNotePickedTwiceApart) {
	Listener listener;
	EXPECT_EQ(listener.Listen(memory, kManager, 0)->pick, 0u) << "a ringing note nobody was seen picking";

	PutPick(3);
	const auto first = listener.Listen(memory, kManager, 0);
	EXPECT_EQ(first->pick, 1u);
	EXPECT_NEAR(first->pickedAgo, 0.03f, 1e-4f);
	EXPECT_EQ(listener.Listen(memory, kManager, 0)->pick, 1u) << "asking again isn't another pick";

	PutTime(100.2);
	const auto ringing = listener.Listen(memory, kManager, 0);
	EXPECT_EQ(ringing->pick, 1u);
	EXPECT_NEAR(ringing->pickedAgo, 0.23f, 1e-4f);

	PutPick(3);
	EXPECT_EQ(listener.Listen(memory, kManager, 0)->pick, 2u);
}

TEST_F(HeardNoteReadsTest, CountsAPickSeenInSeveralReadingsOnce) {
	Listener listener;
	PutPick(5);
	listener.Listen(memory, kManager, 0);
	PutPick(3);
	EXPECT_EQ(listener.Listen(memory, kManager, 0)->pick, 1u);
}

TEST_F(HeardNoteReadsTest, KeepsCountingWhenTheClockStartsAgain) {
	Listener listener;
	PutPick(3);
	listener.Listen(memory, kManager, 0);

	PutTime(2.0);
	const auto quiet = listener.Listen(memory, kManager, 0);
	EXPECT_EQ(quiet->pick, 1u);
	EXPECT_GE(quiet->pickedAgo, 0.5f) << "the old pick is no new one";

	PutPick(3);
	const auto picked = listener.Listen(memory, kManager, 0);
	EXPECT_EQ(picked->pick, 2u);
	EXPECT_NEAR(picked->pickedAgo, 0.03f, 1e-4f);
}
