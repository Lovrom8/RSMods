#include <gtest/gtest.h>

#include <algorithm>

#include "../../../../Mods/MenuSpeedBytes.hpp"

using namespace MenuSpeedBytes;

TEST(MenuSpeedBytes, ScaleOfOneIsTheStockNumber) {
	const auto stock = Scale(1);

	EXPECT_TRUE(std::equal(stock.begin(), stock.end(), kActions[0].begin() + 4));
}

TEST(MenuSpeedBytes, FindsAMovieByFileNameOnly) {
	ASSERT_NE(Find("gfxassets\\views\\MainMenu.gfx"), nullptr);
	EXPECT_EQ(Find("gfxassets\\views\\mainmenu.gfx")->name, "mainmenu.gfx");
	EXPECT_EQ(Find("gfxassets\\views\\notmainmenu.gfx"), nullptr);
}

TEST(MenuSpeedBytes, LeavesGameplayAndVideoMoviesAlone) {
	for (const char* name : { "las_ingame.gfx", "sm_game.gfx", "guitarcade_game.gfx", "gc_inminigamescene.gfx",
			"commonlibgc.gfx", "videoplayer.gfx" })
		EXPECT_EQ(Find(name), nullptr) << name;
}

TEST(MenuSpeedBytes, PatchesAClockSplitAcrossReads) {
	const Movie& movie = *Find("mainmenu.gfx");
	const GfxDurationBytes::Site site = Site(movie, 1, 3);
	std::array<unsigned char, GfxDurationBytes::kActionSize> bytes = kActions[1];
	const std::span<unsigned char> all(bytes);

	EXPECT_TRUE(GfxDurationBytes::PatchFragment(site, all.first(7), site.actionOffset, kActions[1]));
	EXPECT_TRUE(GfxDurationBytes::PatchFragment(site, all.subspan(7), site.actionOffset + 7, kActions[1]));

	const auto scaled = Scale(3);
	EXPECT_TRUE(std::equal(scaled.begin(), scaled.end(), bytes.begin() + 4));
}

TEST(MenuSpeedBytes, LeavesAnUnexpectedSiteAlone) {
	const GfxDurationBytes::Site site = Site(*Find("mainmenu.gfx"), 0, 3);
	std::array<unsigned char, GfxDurationBytes::kActionSize> bytes{};

	EXPECT_FALSE(GfxDurationBytes::PatchFragment(site, bytes, site.actionOffset, bytes));
}
