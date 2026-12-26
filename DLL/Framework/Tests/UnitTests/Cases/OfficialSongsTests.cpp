#include "Mods/OfficialSongs.hpp"

#include <algorithm>
#include <iterator>

TEST(OfficialSongs, Crc32MatchesZlib) {
	EXPECT_EQ(OfficialSongs::Crc32("123456789"), 0xCBF43926u) << "the standard check value";
	EXPECT_EQ(OfficialSongs::Crc32(""), 0u) << "empty text";
	EXPECT_EQ(OfficialSongs::Crc32("\xE9"), 0x0BD4B551u) << "a byte above 0x7F is not sign-extended";
}

TEST(OfficialSongs, TableIsSortedWithoutRepeats) {
	const auto notAfter = [](const OfficialSongs::Song& a, const OfficialSongs::Song& b) { return a.keyHash >= b.keyHash; };
	const auto* unordered = std::adjacent_find(std::begin(OfficialSongs::kSongs), std::end(OfficialSongs::kSongs), notAfter);

	EXPECT_EQ(unordered, std::end(OfficialSongs::kSongs)) << "the lookup is a binary search";
}

TEST(OfficialSongs, FindsOfficialSongs) {
	const OfficialSongs::Song* song = OfficialSongs::Find("thembones");

	ASSERT_NE(song, nullptr);
	EXPECT_EQ(song->year, 2013);
	EXPECT_EQ(song->month, 11);
	EXPECT_EQ(song->day, 12);
}

TEST(OfficialSongs, RejectsOtherKeys) {
	EXPECT_EQ(OfficialSongs::Find("mycustomsong"), nullptr) << "custom song";
	EXPECT_EQ(OfficialSongs::Find("ThemBones"), nullptr) << "keys are looked up in lowercase";
	EXPECT_EQ(OfficialSongs::Find(""), nullptr) << "empty key";
}
