#include <gtest/gtest.h>

#include "../../../../Mods/GuitarcadeTunerSkipPolicy.hpp"

namespace Policy = GuitarcadeTunerSkipPolicy;

TEST(GuitarcadeTunerSkipPolicy, SkipsTunerStageKeys) {
	EXPECT_TRUE(Policy::ShouldSkipResolveStageKey("View.Definition.TunerStageId"));
	EXPECT_TRUE(Policy::ShouldSkipResolveStageKey("View.Definition.GameTunerStageId"));
}

TEST(GuitarcadeTunerSkipPolicy, NeverSkipsGoneWailinCalibration) {
	EXPECT_FALSE(Policy::ShouldSkipResolveStageKey("View.Definition.WRDCalibrationStageId"));
}

TEST(GuitarcadeTunerSkipPolicy, IgnoresUnrelatedStageKeys) {
	EXPECT_FALSE(Policy::ShouldSkipResolveStageKey(""));
	EXPECT_FALSE(Policy::ShouldSkipResolveStageKey("View.Definition.GameStageId"));
	EXPECT_FALSE(Policy::ShouldSkipResolveStageKey("Guitarcade_Tuner"));
}

TEST(GuitarcadeTunerSkipPolicy, PlaynextsMatchesOnlyGuitarcadeTuner) {
	EXPECT_TRUE(Policy::ShouldSkipDirectStageId("Guitarcade_Tuner"));
	EXPECT_FALSE(Policy::ShouldSkipDirectStageId("Guitarcade_Game"));
	EXPECT_FALSE(Policy::ShouldSkipDirectStageId("View.Definition.WRDCalibrationStageId"));
	EXPECT_FALSE(Policy::ShouldSkipDirectStageId(""));
}

TEST(GuitarcadeTunerSkipPolicy, CallSiteBytesMatchTargets2022AndLnp) {
	constexpr std::uint32_t kResolveString2022 = 0x008899F0;
	constexpr std::uint32_t kJsonStringLookupLnp = 0x00489470;
	constexpr std::uint32_t kStringAssign2022 = 0x00407840;
	constexpr std::uint32_t kStringAssignLnp = 0x00007790;

	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x006072C8, kResolveString2022, Policy::kGamesListCall2022));
	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x00207D08, kJsonStringLookupLnp, Policy::kGamesListCallLnp));
	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x0060C81E, kResolveString2022, Policy::kChallengesCall2022));
	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x0020D3CE, kJsonStringLookupLnp, Policy::kChallengesCallLnp));
	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x005C126E, kStringAssign2022, Policy::kPlaynextsCall2022));
	EXPECT_TRUE(Policy::CallBytesMatchTarget(0x001C29EE, kStringAssignLnp, Policy::kPlaynextsCallLnp));

	EXPECT_FALSE(Policy::CallBytesMatchTarget(0x006072C8, kJsonStringLookupLnp, Policy::kGamesListCall2022));
}
