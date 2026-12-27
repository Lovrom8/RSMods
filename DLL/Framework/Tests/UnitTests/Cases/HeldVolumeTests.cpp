#include "Mods/HeldVolume.hpp"

TEST(HeldVolume, IsTheLiveVolumeUntilHeld) {
	HeldVolume song;
	EXPECT_FALSE(song.IsHeld());
	EXPECT_EQ(song.Current(70.f), 70.f);
	EXPECT_EQ(song.Current(0.f), 0.f);
}

TEST(HeldVolume, KeepsTheVolumeWhileTheChannelIsSilent) {
	HeldVolume song;
	song.Hold(70.f);
	EXPECT_TRUE(song.IsHeld());
	EXPECT_EQ(song.Current(0.f), 70.f);

	song.Hold(75.f);
	EXPECT_EQ(song.Current(0.f), 75.f) << "turned up while silent";

	song.Release();
	EXPECT_FALSE(song.IsHeld());
	EXPECT_EQ(song.Current(0.f), 0.f);
}

TEST(HeldVolume, KeepsAMutedChannelMuted) {
	HeldVolume song;
	song.Hold(0.f);
	EXPECT_TRUE(song.IsHeld());
	EXPECT_EQ(song.Current(0.f), 0.f);
}

TEST(HeldVolume, AVolumeSetByTheGameWins) {
	HeldVolume song;
	song.Hold(70.f);
	EXPECT_EQ(song.Current(25.f), 25.f);
}
