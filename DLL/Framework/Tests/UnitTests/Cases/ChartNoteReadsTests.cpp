// ChartNoteReads against a fake chart laid out as RSMods believes the game lays it out, and the targets the pickup
// worker builds from it.

#include "GameReads/ChartNoteReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace {
	using namespace ChartNoteReads;
	using Address = FakeGameMemory::Address;

	constexpr Address kSong = 0x40000000;
	constexpr Address kLevels = 0x41000000;
	constexpr Address kNotes = 0x42000000;

	void PutNote(FakeGameMemory& game, Address note, float time, std::int8_t string, std::int8_t fret, std::uint32_t mask) {
		game.Put(note + kNoteMask, mask);
		game.Put(note + kNoteTime, time);
		game.Put(note + kNoteString, string);
		game.Put(note + kNoteFret, fret);
	}

	// Level 0 holds one note; level 1 the same note, a chord and a slide.
	FakeGameMemory TwoLevels() {
		FakeGameMemory game;
		game.Put(kSong + kSongLevels, std::array<Address, 2>{ kLevels, kLevels + 2 * kLevelSize });
		const Address first = kNotes;
		const Address second = kNotes + 0x10000;
		game.Put(kLevels + kLevelNotes, std::array<Address, 2>{ first, first + kNoteSize });
		game.Put(kLevels + kLevelSize + kLevelNotes, std::array<Address, 2>{ second, second + 3 * kNoteSize });
		PutNote(game, first, 1.0f, 2, 5, 0);
		PutNote(game, second, 1.0f, 2, 5, 0x2000);
		PutNote(game, second + kNoteSize, 2.0f, -1, -1, PickupSongNotes::kChord);
		PutNote(game, second + 2 * kNoteSize, 3.0f, 1, 7, 0x800);
		return game;
	}
}

TEST(ChartNoteReads, ReadsEveryLevel) {
	const FakeGameMemory game = TwoLevels();
	const auto notes = ReadAllLevels(game, kSong);
	ASSERT_TRUE(notes);
	ASSERT_EQ(notes->size(), 4u);
	EXPECT_EQ((*notes)[0].string, 2);
	EXPECT_EQ((*notes)[0].fret, 5);
	EXPECT_EQ((*notes)[3].mask, 0x800u);
}

TEST(ChartNoteReads, LoadingSongReadsAsNothing) {
	FakeGameMemory game;
	EXPECT_FALSE(ReadAllLevels(game, kSong));
	game.Put(kSong + kSongLevels, std::array<Address, 2>{ kLevels, kLevels });
	EXPECT_FALSE(ReadAllLevels(game, kSong));
	EXPECT_FALSE(ReadAllLevels(game, 0));
}

// The sustained note on both levels is one plain target; the chord and the slide are targets the model abstains on.
TEST(ChartNoteReads, MergedTargetsKeepOnlyPlainSingleNotes) {
	const auto targets = PickupSongNotes::MergeLevels(*ReadAllLevels(TwoLevels(), kSong));
	ASSERT_EQ(targets.size(), 3u);
	EXPECT_FALSE(targets[0].abstain);
	EXPECT_EQ(targets[0].string, 2);
	EXPECT_TRUE(targets[1].abstain);
	EXPECT_TRUE(targets[2].abstain);
}

TEST(ChartNoteReads, LevelsThatDisagreeAbstain) {
	const std::vector<PickupSongNotes::ChartNote> notes{ { 1.0f, 2, 5, 0 }, { 1.0f, 3, 0, 0 } };
	const auto targets = PickupSongNotes::MergeLevels(notes);
	ASSERT_EQ(targets.size(), 1u);
	EXPECT_TRUE(targets[0].abstain);
}

TEST(ChartNoteReads, AnOnsetBelongsToOneNoteInReach) {
	const std::vector<PickupSongNotes::Target> targets{ { 1.0f, 0, 0, false }, { 1.05f, 1, 0, false }, { 3.0f, 2, 0, false } };
	EXPECT_EQ(PickupSongNotes::TargetFor(targets, 3.05), &targets[2]);
	EXPECT_EQ(PickupSongNotes::TargetFor(targets, 1.04), nullptr) << "two notes in reach";
	EXPECT_EQ(PickupSongNotes::TargetFor(targets, 2.0), nullptr) << "none in reach";
	EXPECT_EQ(PickupSongNotes::TargetFor(targets, std::numeric_limits<double>::quiet_NaN()), nullptr);
}
