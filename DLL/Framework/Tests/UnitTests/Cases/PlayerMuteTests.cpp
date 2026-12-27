#include "Mods/PlayerMute.hpp"

TEST(PlayerMute, OnlyDuringSongPlayback) {
	using Framework::GamePhase;
	for (auto menu : { "LearnASong_Game", "Split_Game", "NonStopPlay_Game", "ScoreAttack_Game",
		"LearnASong_RiffRepeater", "RiffRepeater" })
		EXPECT_TRUE(PlayerMute::CanToggle(GamePhase::Song, menu)) << menu;

	for (auto menu : { "", "LearnASong_Songs", "ProfileName", "MainMenu", "Tuner", "MixerMenu",
		"LearnASong_Pause", "LearnASong_SongReview", "RiffRepeater_AdvancedSettings" })
		EXPECT_FALSE(PlayerMute::CanToggle(GamePhase::Menu, menu)) << menu;

	EXPECT_FALSE(PlayerMute::CanToggle(GamePhase::Menu, "RiffRepeater"));
	EXPECT_FALSE(PlayerMute::CanToggle(GamePhase::Loading, "LearnASong_Game"));
	EXPECT_FALSE(PlayerMute::CanToggle(GamePhase::Song, "LearnASong_Songs"));
}

TEST(PlayerMute, ShowsNewStateAndRestartsTimeout) {
	using namespace std::chrono_literals;
	const std::chrono::steady_clock::time_point start{};
	PlayerMute::Popup popup;
	EXPECT_TRUE(popup.Text(start).empty());

	popup.Show("Player 2", true, start);
	EXPECT_EQ(popup.Text(start), "Player 2 muted");

	popup.Show("Player 2", false, start + 1s);
	EXPECT_EQ(popup.Text(start + 3s), "Player 2 unmuted");
	EXPECT_TRUE(popup.Text(start + 4s).empty());
}

TEST(PlayerMute, UnmutingRestoresTheVolume) {
	PlayerMute::ChannelMute mute;
	EXPECT_FALSE(mute.IsMuted());

	EXPECT_EQ(mute.Toggle(65.f), 0.f);
	EXPECT_TRUE(mute.IsMuted());

	EXPECT_EQ(mute.Toggle(0.f), 65.f);
	EXPECT_FALSE(mute.IsMuted());
}

TEST(PlayerMute, MutesAgainAfterTheVolumeWasTurnedUp) {
	PlayerMute::ChannelMute mute;
	mute.Toggle(65.f);

	EXPECT_EQ(mute.Toggle(10.f), 0.f);
	EXPECT_TRUE(mute.IsMuted());
	EXPECT_EQ(mute.Toggle(0.f), 10.f);
}
