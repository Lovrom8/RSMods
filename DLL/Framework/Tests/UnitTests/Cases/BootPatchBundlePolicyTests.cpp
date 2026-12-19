#include "Framework/BootPatchBundlePolicy.hpp"
#include "Mods/NativeBegin.hpp"

#include <string_view>

using Framework::BootPatch::Bundle;
using Framework::BootPatch::BundleFor;
using Framework::BootPatch::DisabledFeatures;
using Framework::BootPatch::Member;

TEST(BootPatchBundlePolicy, TitleOwnsProfileCompletion) {
	EXPECT_TRUE(!NativeBegin::TitleOwnsProfileCompletion(false, false));
	EXPECT_TRUE(NativeBegin::TitleOwnsProfileCompletion(false, true));
	EXPECT_TRUE(!NativeBegin::TitleOwnsProfileCompletion(true, true));
}

TEST(BootPatchBundlePolicy, BundleFor) {
	EXPECT_TRUE(BundleFor(Member::SourceSignIn) == Bundle::SignIn);
	EXPECT_TRUE(BundleFor(Member::ProfileCompletion) == Bundle::SignIn);
	EXPECT_TRUE(BundleFor(Member::ProfileAutoLoad) == Bundle::ProfileAutoLoad);
	EXPECT_TRUE(BundleFor(Member::DlcStorePrefetch) == Bundle::UltrafastCore);
	EXPECT_TRUE(BundleFor(Member::DlcOwnership) == Bundle::UltrafastCore);
	EXPECT_TRUE(BundleFor(Member::LazyVfs) == Bundle::UltrafastCore);
	EXPECT_TRUE(BundleFor(Member::NativeBegin) == Bundle::UltrafastCore);
	EXPECT_TRUE(BundleFor(Member::BootIntro) == Bundle::BootIntro);
	EXPECT_TRUE(BundleFor(Member::BootLoft) == Bundle::BootLoft);
	EXPECT_TRUE(BundleFor(Member::TitleFade) == Bundle::TitleFade);
	EXPECT_TRUE(BundleFor(Member::DxvkFrameBudget) == Bundle::DxvkFrameBudget);
}

TEST(BootPatchBundlePolicy, DisabledFeatures) {
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::SignIn)) == "source sign-in and profile completion");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::ProfileAutoLoad)) == "profile autoload");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::UltrafastCore))
		== "DLC store prefetch, DLC ownership, LazyVfs, NativeBegin");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::DxvkFrameBudget)) == "DXVK frame budget");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::BootIntro)) == "boot intro");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::BootLoft)) == "boot loft");
	EXPECT_TRUE(std::string_view(DisabledFeatures(Bundle::TitleFade)) == "title fade");
}
