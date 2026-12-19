#include "Framework/ProfilePatchPolicy.hpp"

#include <array>

using Framework::ProfilePatchPolicy::CanRetrySuspension;
using Framework::ProfilePatchPolicy::BuildLearnAndPlayLoadTickExpected;
using Framework::ProfilePatchPolicy::ModeLatch;
using Framework::ProfilePatchPolicy::kMaxSuspensionPasses;
using Framework::ProfilePatchPolicy::kLoadTickInstructionSize;

TEST(ProfilePatchPolicy, SuspensionRetries) {
	for (unsigned pass = 1; pass < kMaxSuspensionPasses; ++pass)
		EXPECT_TRUE(CanRetrySuspension(pass));
	EXPECT_TRUE(!CanRetrySuspension(0));
	EXPECT_TRUE(!CanRetrySuspension(kMaxSuspensionPasses));
	EXPECT_TRUE(!CanRetrySuspension(kMaxSuspensionPasses + 1));
}

TEST(ProfilePatchPolicy, ModeLatch) {
	ModeLatch mode;
	EXPECT_TRUE(!mode.Begin(false));
	EXPECT_TRUE(!mode.Enabled());
	EXPECT_TRUE(!mode.Enabled());
	mode.End();

	EXPECT_TRUE(mode.Begin(true));
	EXPECT_TRUE(mode.Enabled());
	mode.End();
	EXPECT_TRUE(!mode.Enabled());
}

TEST(ProfilePatchPolicy, LearnAndPlayLoadTickExpected) {
	std::array<unsigned char, kLoadTickInstructionSize> expected{};
	EXPECT_TRUE(BuildLearnAndPlayLoadTickExpected(0x001D0000, expected));
	EXPECT_TRUE((expected == std::array<unsigned char, kLoadTickInstructionSize>{ 0x83, 0x3D, 0x94, 0x5E, 0x14, 0x01, 0x00 }));
	EXPECT_TRUE(BuildLearnAndPlayLoadTickExpected(0x2A000000, expected));
	EXPECT_TRUE((expected == std::array<unsigned char, kLoadTickInstructionSize>{ 0x83, 0x3D, 0x94, 0x5E, 0xF7, 0x2A, 0x00 }));
}
