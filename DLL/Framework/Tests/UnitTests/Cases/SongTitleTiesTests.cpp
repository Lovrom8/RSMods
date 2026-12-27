// The order of songs that share a title, whatever order their packages loaded in.

#include "Mods/SongTitleTies.hpp"

#include <algorithm>
#include <string>
#include <vector>

using SongTitleTies::Song;

namespace {
	struct Row {
		std::string title;
		Song song;
	};

	bool TitleOrder(const Row* a, const Row* b) {
		return a->title < b->title;
	}

	bool NewerRow(const Row* a, const Row* b) {
		return SongTitleTies::IsNewer(a->song, b->song);
	}

	bool ListOrder(const Row* a, const Row* b) {
		return SongTitleTies::ComesBefore(a, b, &TitleOrder, &NewerRow);
	}
}

TEST(SongTitleTies, EqualTitlesGoNewestFirst) {
	const Row older{ "Creep", { 100, "creepv1" } };
	const Row newer{ "Creep", { 200, "creepv2" } };

	EXPECT_TRUE(ListOrder(&newer, &older));
	EXPECT_FALSE(ListOrder(&older, &newer));
	EXPECT_FALSE(ListOrder(&older, &older)) << "a sort needs a strict order";
}

TEST(SongTitleTies, TheTitleOutranksTheDate) {
	const Row first{ "Alive", { 100, "alive" } };
	const Row second{ "Creep", { 200, "creep" } };

	EXPECT_TRUE(ListOrder(&first, &second));
	EXPECT_FALSE(ListOrder(&second, &first));
}

TEST(SongTitleTies, EqualOrUnknownDatesFallBackToTheKey) {
	EXPECT_TRUE(SongTitleTies::IsNewer({ 100, "a" }, { 100, "b" }));
	EXPECT_FALSE(SongTitleTies::IsNewer({ 100, "b" }, { 100, "a" }));
	EXPECT_TRUE(SongTitleTies::IsNewer({ 0, "a" }, { 0, "b" }));
	EXPECT_TRUE(SongTitleTies::IsNewer({ 1, "b" }, { 0, "a" })) << "a song without a date goes last";
}

TEST(SongTitleTies, LoadOrderDoesNotChangeTheList) {
	// Enough equal titles that an unstable sort would shuffle them.
	std::vector<Row> rows;
	for (int i = 0; i < 200; ++i)
		rows.push_back({ i % 2 ? "Creep" : "Alive", { static_cast<uint64_t>(i / 4), {} } });

	std::vector<std::string> keys;
	for (size_t i = 0; i < rows.size(); ++i)
		keys.push_back("song" + std::to_string(i));
	for (size_t i = 0; i < rows.size(); ++i)
		rows[i].song.key = keys[i];

	std::vector<const Row*> forwards;
	for (const Row& row : rows)
		forwards.push_back(&row);
	std::vector<const Row*> backwards(forwards.rbegin(), forwards.rend());

	std::sort(forwards.begin(), forwards.end(), &ListOrder);
	std::sort(backwards.begin(), backwards.end(), &ListOrder);

	EXPECT_EQ(forwards, backwards);
}
