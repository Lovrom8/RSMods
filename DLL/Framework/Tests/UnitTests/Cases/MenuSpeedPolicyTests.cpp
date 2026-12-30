#include "MenuSpeedPolicy.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <cstdint>

using MenuSpeedPolicy::ScaledClock;
using MenuSpeedPolicy::Speed;

TEST(MenuSpeedPolicy, MenusAndTunersRunAtMenuSpeed) {
	for (const char* menu : { "MainMenu", "LearnASong_Pause", "Tuner", "LearnASong_PreSongTuner" })
		EXPECT_EQ(Speed(menu, 3, 1, false), 3) << menu;
}

TEST(MenuSpeedPolicy, SongsRunAtTheirOwnSpeed) {
	for (const char* menu : { "LearnASong_Game", "NonStopPlay_Game", "ScoreAttack_Game", "Split_Game" }) {
		EXPECT_EQ(Speed(menu, 3, 1, false), 1) << menu;
		EXPECT_EQ(Speed(menu, 3, 2, false), 2) << menu;
	}
}

TEST(MenuSpeedPolicy, GamesAndVideosAlwaysRunAtNormalSpeed) {
	for (const char* menu : { "SessionMode_Game", "GuidedExperience_Game", "VideoPlayer" })
		EXPECT_EQ(Speed(menu, 3, 2, false), 1) << menu;
}

TEST(MenuSpeedPolicy, GuitarcadeRunsNormallyOnlyDuringARound) {
	EXPECT_EQ(Speed("Guitarcade_Game", 3, 2, true), 1);
	EXPECT_EQ(Speed("Guitarcade_Game", 3, 2, false), 3);
}

TEST(MenuSpeedPolicy, ClockScalesOnlyTheTimeAfterTheSpeedChanged) {
	ScaledClock<std::uint32_t> clock;
	clock.Start(100);
	EXPECT_EQ(clock.ReadAt(110), 110u);

	clock.SetSpeed(110, 3);
	EXPECT_EQ(clock.ReadAt(120), 140u);

	clock.SetSpeed(120, 1);
	EXPECT_EQ(clock.ReadAt(130), 150u);
}

TEST(MenuSpeedPolicy, ClockNeverRunsBackwards) {
	ScaledClock<std::uint32_t> clock;
	clock.Start(100);
	clock.SetSpeed(100, 3);
	EXPECT_EQ(clock.ReadAt(110), 130u);

	EXPECT_EQ(clock.ReadAt(105), 130u);
	clock.SetSpeed(105, 1);
	EXPECT_EQ(clock.ReadAt(105), 130u);
}

TEST(MenuSpeedPolicy, ReaderHeldAcrossManySpeedChangesReadsOneWholeAnchor) {
	ScaledClock<std::uint64_t> clock;
	clock.Start(0);

	bool changed = false;
	const std::uint64_t value = clock.ReadAt(1000, [&] {
		if (changed)
			return;

		changed = true;
		for (std::uint64_t i = 1; i <= 20; ++i)
			clock.SetSpeed(i * 10, 2);
	});

	// 0 to 10 at 1x, then 2x up to the read.
	EXPECT_EQ(value, 1990u);
}

TEST(MenuSpeedPolicy, ClockSurvivesWrapping) {
	ScaledClock<std::uint32_t> clock;
	clock.Start(0xFFFFFFF0u);
	clock.SetSpeed(0xFFFFFFF0u, 3);

	EXPECT_EQ(clock.ReadAt(0x10u), 0x50u);
}
