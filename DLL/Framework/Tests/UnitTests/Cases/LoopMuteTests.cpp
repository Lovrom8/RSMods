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
