// The ARTIST sort's album groups against fake song rows. The row layout is what RSMods believes the game looks like, so
// these cases show how the code reacts to a row, not that the offsets are right.

#include "Mods/SongAlbumGroups.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <string>

using namespace SongAlbumGroups;
using namespace SongRowReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kRowA = 0x20000000;
	constexpr Address kRowB = 0x20001000;
	constexpr Address kRowC = 0x20002000;
	// Far enough from the rows for a string that needs its own buffer.
	constexpr Address kBuffers = 0x10000000;

	void PutString(FakeGameMemory& game, Address address, const std::string& text) {
		game.PutString(address, text, address + kBuffers);
	}

	struct Song {
		std::string artist;
		std::string album;
		std::string title;
	};

	void PutRow(FakeGameMemory& game, Address row, const Song& song) {
		PutString(game, row + kTitleSort, song.title);
		PutString(game, row + kArtistSort, song.artist);
		PutString(game, row + kAlbumSort, song.album);
		PutString(game, row + kArtist, song.artist);
		PutString(game, row + kAlbum, song.album);
	}

	std::string HeadingOf(const FakeGameMemory& game, Address row) {
		std::array<char, kMaxText> heading{};
		WriteHeading(game, row, heading);
		return heading.data();
	}
}

TEST(SongAlbumGroups, OrdersByArtistThenAlbumThenTitle) {
	FakeGameMemory game;
	PutRow(game, kRowA, { "Muse", "Absolution", "Time Is Running Out" });
	PutRow(game, kRowB, { "Muse", "Showbiz", "Cave" });
	PutRow(game, kRowC, { "Nirvana", "Bleach", "About a Girl" });

	EXPECT_TRUE(ComesBefore(game, kRowA, kRowB)) << "the album outranks the title";
	EXPECT_FALSE(ComesBefore(game, kRowB, kRowA));
	EXPECT_TRUE(ComesBefore(game, kRowB, kRowC)) << "the artist outranks the album";

	PutRow(game, kRowB, { "Muse", "Absolution", "Hysteria" });
	EXPECT_TRUE(ComesBefore(game, kRowB, kRowA)) << "one album is listed by title";
	EXPECT_FALSE(ComesBefore(game, kRowA, kRowA)) << "a sort needs a strict order";
}

TEST(SongAlbumGroups, AlbumsOfDifferentArtistsStayApart) {
	FakeGameMemory game;
	PutRow(game, kRowA, { "Queen", "Greatest Hits", "Bicycle Race" });
	PutRow(game, kRowB, { "The Police", "Greatest Hits", "Roxanne" });
	PutRow(game, kRowC, { "QUEEN", "greatest hits", "Killer Queen" });

	EXPECT_FALSE(SameAlbum(game, kRowA, kRowB));
	EXPECT_TRUE(SameAlbum(game, kRowA, kRowC)) << "case doesn't split an album";
}

TEST(SongAlbumGroups, UnreadableRowsKeepAStrictOrder) {
	FakeGameMemory game;
	PutRow(game, kRowA, { "Muse", "Showbiz", "Cave" });

	EXPECT_TRUE(ComesBefore(game, kRowB, kRowA));
	EXPECT_FALSE(ComesBefore(game, kRowA, kRowB));
	EXPECT_FALSE(ComesBefore(game, kRowB, kRowC));
}

TEST(SongAlbumGroups, HeadingNamesTheAlbum) {
	FakeGameMemory game;
	PutRow(game, kRowA, { "Deftones", "Around the Fur", "My Own Summer" });
	EXPECT_EQ(HeadingOf(game, kRowA), "Around the Fur");

	PutRow(game, kRowA, { "Deftones", "", "My Own Summer" });
	EXPECT_EQ(HeadingOf(game, kRowA), "Deftones") << "no album";
}

TEST(SongAlbumGroups, LongHeadingsAreCutToFit) {
	FakeGameMemory game;
	PutRow(game, kRowA, { "A", std::string(kMaxHeadingCharacters, 'x'), "T" });
	EXPECT_EQ(HeadingOf(game, kRowA), std::string(kMaxHeadingCharacters, 'x')) << "the longest that fits";

	PutRow(game, kRowA, { "A", std::string(kMaxHeadingCharacters + 1, 'x'), "T" });
	EXPECT_EQ(HeadingOf(game, kRowA), std::string(kMaxHeadingCharacters - 3, 'x') + "...");

	PutRow(game, kRowA, { "A", std::string(kMaxText - 1, 'x'), "T" });
	EXPECT_EQ(HeadingOf(game, kRowA).size(), kMaxHeadingCharacters);
}

TEST(SongAlbumGroups, CuttingAHeadingKeepsWholeCharacters) {
	std::string accents;
	for (size_t i = 0; i < kMaxHeadingCharacters; ++i)
		accents += "\xC3\xA9";

	FakeGameMemory game;
	PutRow(game, kRowA, { "A", accents, "T" });
	EXPECT_EQ(HeadingOf(game, kRowA), accents) << "two bytes each, but still short enough";

	PutRow(game, kRowA, { "A", accents + "\xC3\xA9", "T" });
	EXPECT_EQ(HeadingOf(game, kRowA), accents.substr(0, 2 * (kMaxHeadingCharacters - 3)) + "...");
}
