#include "Mods/LoopMute.hpp"

TEST(LoopMute, SilencesEveryOtherPass) {
	LoopMute mute;
	EXPECT_FALSE(mute.IsSilentPass());

	mute.NextPass();
	EXPECT_TRUE(mute.IsSilentPass());

	mute.NextPass();
	EXPECT_FALSE(mute.IsSilentPass());
}

TEST(LoopMute, ANewLoopStartsAudible) {
	LoopMute mute;
	mute.NextPass();
	mute.Restart();

	EXPECT_FALSE(mute.IsSilentPass());
}

TEST(LoopMute, RestoresTheVolumeOnce) {
	LoopMute mute;
	EXPECT_EQ(mute.SetSilenced(false, 70.f), std::nullopt);

	EXPECT_EQ(mute.SetSilenced(true, 70.f), 0.f);
	EXPECT_EQ(mute.SetSilenced(true, 0.f), std::nullopt);

	EXPECT_EQ(mute.SetSilenced(false, 0.f), 70.f);
	EXPECT_EQ(mute.SetSilenced(false, 70.f), std::nullopt);
}

TEST(LoopMute, KeepsAVolumeSetDuringTheSilentPass) {
	LoopMute mute;
	mute.SetSilenced(true, 70.f);

	EXPECT_EQ(mute.SetSilenced(false, 25.f), std::nullopt);
	EXPECT_FALSE(mute.IsSilenced());
}
