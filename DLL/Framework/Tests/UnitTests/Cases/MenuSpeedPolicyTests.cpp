#include "MenuSpeedPolicy.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <cstdint>

using MenuSpeedPolicy::ScaledClock;
using MenuSpeedPolicy::Speed;

TEST(MenuSpeedPolicy, MenusRunFast) {
	EXPECT_EQ(Speed("MainMenu", false, 3), 3);
	EXPECT_EQ(Speed("LearnASong_PreSongTuner", false, 3), 3);
	EXPECT_EQ(Speed("SessionMode_PauseGame", false, 3), 3);
	EXPECT_EQ(Speed("Guitarcade_Pause", false, 3), 3);
}

TEST(MenuSpeedPolicy, GameplayRunsAtNormalSpeed) {
	EXPECT_EQ(Speed("LearnASong_Game", true, 3), 1);
	EXPECT_EQ(Speed("Guitarcade_Game", false, 3), 1);
	EXPECT_EQ(Speed("SessionMode_Game", false, 3), 1);
	EXPECT_EQ(Speed("GuidedExperience_Game", false, 3), 1);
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

TEST(MenuSpeedPolicy, ClockSurvivesWrapping) {
	ScaledClock<std::uint32_t> clock;
	clock.Start(0xFFFFFFF0u);
	clock.SetSpeed(0xFFFFFFF0u, 3);

	EXPECT_EQ(clock.ReadAt(0x10u), 0x50u);
}
