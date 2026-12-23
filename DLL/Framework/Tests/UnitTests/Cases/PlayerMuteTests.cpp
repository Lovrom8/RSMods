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
	for (bool player2 : { false, true }) {
		PlayerMute::Popup popup;
		EXPECT_TRUE(popup.Text(start).empty());

		popup.Show(player2, true, start);
		EXPECT_EQ(popup.Text(start), player2 ? "Player 2 muted" : "Player 1 muted");

		popup.Show(player2, false, start + 1s);
		EXPECT_EQ(popup.Text(start + 3s), player2 ? "Player 2 unmuted" : "Player 1 unmuted");
		EXPECT_TRUE(popup.Text(start + 4s).empty());
	}
}
