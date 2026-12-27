#include "Mods/DetectionTweakerPolicy.hpp"

#include <cmath>
#include <limits>

using namespace DetectionTweakerPolicy;

TEST(DetectionTweaker, ClampsScalesToBounds) {
	EXPECT_EQ(ClampPitchScale(0), kPitchScaleMin) << "pitch scale clamps below min";
	EXPECT_EQ(ClampPitchScale(50), 50) << "pitch scale preserves min";
	EXPECT_EQ(ClampPitchScale(100), 100) << "pitch scale preserves stock";
	EXPECT_EQ(ClampPitchScale(200), 200) << "pitch scale preserves max";
	EXPECT_EQ(ClampPitchScale(999), kPitchScaleMax) << "pitch scale clamps above max";

	EXPECT_EQ(ClampTimingScale(10), kTimingScaleMin) << "timing scale clamps below min";
	EXPECT_EQ(ClampTimingScale(100), 100) << "timing scale preserves stock";
	EXPECT_EQ(ClampTimingScale(300), kTimingScaleMax) << "timing scale clamps above max";

	EXPECT_EQ(ClampTunerScale(1), kTunerScaleMin) << "tuner scale clamps below min";
	EXPECT_EQ(ClampTunerScale(25), 25) << "tuner scale preserves min";
	EXPECT_EQ(ClampTunerScale(100), 100) << "tuner scale preserves stock";
	EXPECT_EQ(ClampTunerScale(500), kTunerScaleMax) << "tuner scale clamps above max";
}

TEST(DetectionTweaker, StockPassThroughWhenDisabledOrHundred) {
	EXPECT_FLOAT_EQ(ScaleFactor(false, 150), 1.0f) << "disabled returns 1.0";
	EXPECT_FLOAT_EQ(ScaleFactor(true, 100), 1.0f) << "100% returns 1.0";
	EXPECT_FLOAT_EQ(ScaleFactor(true, 50), 0.5f) << "50% returns 0.5";
	EXPECT_FLOAT_EQ(ScaleFactor(true, 200), 2.0f) << "200% returns 2.0";

	EXPECT_FLOAT_EQ(ScaleTolerance(0.35f, false, 180), 0.35f) << "disabled tolerance passes through";
	EXPECT_FLOAT_EQ(ScaleTolerance(0.35f, true, 100), 0.35f) << "100% tolerance passes through";
	EXPECT_FLOAT_EQ(ScaleSignedBound(-0.15f, false, 150), -0.15f) << "disabled early bound passes through";
	EXPECT_FLOAT_EQ(ScaleSignedBound(0.15f, true, 100), 0.15f) << "100% late bound passes through";
}

TEST(DetectionTweaker, ScalesToleranceAndSignedBoundsSafely) {
	EXPECT_NEAR(ScaleTolerance(0.40f, true, 50), 0.20f, 1e-6f) << "50% halves pitch tolerance";
	EXPECT_NEAR(ScaleTolerance(0.40f, true, 150), 0.60f, 1e-6f) << "150% widens pitch tolerance";
	EXPECT_NEAR(ScaleTolerance(0.20f, true, 25), 0.05f, 1e-6f) << "25% tightens tuner tolerance";
	EXPECT_FLOAT_EQ(ScaleTolerance(-0.10f, true, 150), 0.0f) << "negative tolerance clamps to zero";
	EXPECT_FLOAT_EQ(ScaleTolerance(0.0f, true, 200), 0.0f) << "zero tolerance stays zero";

	EXPECT_NEAR(ScaleSignedBound(-0.20f, true, 50), -0.10f, 1e-6f) << "50% tightens early bound";
	EXPECT_NEAR(ScaleSignedBound(0.20f, true, 200), 0.40f, 1e-6f) << "200% widens late bound";

	const float nanVal = std::numeric_limits<float>::quiet_NaN();
	const float infVal = std::numeric_limits<float>::infinity();
	EXPECT_TRUE(std::isnan(ScaleTolerance(nanVal, true, 150))) << "NaN tolerance passes through unchanged";
	EXPECT_TRUE(std::isinf(ScaleTolerance(infVal, true, 150))) << "Inf tolerance passes through unchanged";
	EXPECT_TRUE(std::isnan(ScaleSignedBound(nanVal, true, 150))) << "NaN bound passes through unchanged";
	EXPECT_TRUE(std::isinf(ScaleSignedBound(infVal, true, 150))) << "Inf bound passes through unchanged";
}

TEST(DetectionTweaker, PlansEveryMatchedSite) {
	const HookPlan all = PlanHooks({ true, true, true });

	EXPECT_EQ(all.count, kHookSiteCount) << "all three sites install";
	EXPECT_EQ(all.sites[0], HookSite::PitchTolerance) << "pitch first";
	EXPECT_EQ(all.sites[1], HookSite::TimingWindow) << "timing second";
	EXPECT_EQ(all.sites[2], HookSite::TunerTolerance) << "tuner third";
}

TEST(DetectionTweaker, MissingSiteLeavesTheOthersInstalled) {
	const HookPlan noTuner = PlanHooks({ true, true, false });
	EXPECT_EQ(noTuner.count, 2u) << "tuner site missing";
	EXPECT_EQ(noTuner.sites[0], HookSite::PitchTolerance) << "pitch still installs";
	EXPECT_EQ(noTuner.sites[1], HookSite::TimingWindow) << "timing still installs";

	const HookPlan noPitch = PlanHooks({ false, true, true });
	EXPECT_EQ(noPitch.count, 2u) << "pitch site missing";
	EXPECT_EQ(noPitch.sites[0], HookSite::TimingWindow) << "timing moves to the front";
	EXPECT_EQ(noPitch.sites[1], HookSite::TunerTolerance) << "tuner follows timing";

	const HookPlan onlyTiming = PlanHooks({ false, true, false });
	EXPECT_EQ(onlyTiming.count, 1u) << "only timing matches";
	EXPECT_EQ(onlyTiming.sites[0], HookSite::TimingWindow) << "timing alone";
}

TEST(DetectionTweaker, NoMatchedSiteInstallsNothing) {
	EXPECT_EQ(PlanHooks({ false, false, false }).count, 0u) << "no site matches";
}
