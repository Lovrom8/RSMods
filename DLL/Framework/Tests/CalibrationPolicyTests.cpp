#include "../../CalibrationPolicy.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace CalibrationPolicy;

static int failures = 0;

static void Check(bool condition, const char* what) {
	if (!condition) {
		std::printf("FAIL: %s\n", what);
		++failures;
	}
}

static void CheckNear(float actual, float expected, const char* what) {
	const float tolerance = (std::max)(0.000001f, std::fabs(expected) * 0.000001f);
	if (!std::isfinite(actual) || std::fabs(actual - expected) > tolerance) {
		std::printf("FAIL: %s (expected %.3f, got %.3f)\n", what, expected, actual);
		++failures;
	}
}

int main() {
	CheckNear(GainStep(0.5f, -32.5f, 0.01f, true, false), 0.0025f,
		"gain moves toward the target in proportion to error and elapsed time");
	CheckNear(GainStep(0.5f, -12.5f, 0.01f, true, false), -0.0025f,
		"gain decreases when the measured level is too high");
	CheckNear(GainStep(0.5f, -32.5f, 0.02f, true, false), 0.005f,
		"doubling elapsed time doubles the step");
	CheckNear(GainStep(0.5f, -32.5f, 0.01f, false, false), 0.0f,
		"stale signal cannot move gain");
	CheckNear(GainStep(0.5f, -32.5f, 0.01f, true, true), 0.0f,
		"manual gain path does not move gain");
	CheckNear(GainStep(kMaximumGain, -32.5f, 0.01f, true, false), 0.0f,
		"gain cannot step beyond the upper clamp");
	CheckNear(GainStep(kMinimumGain, -12.5f, 0.01f, true, false), 0.0f,
		"gain cannot step beyond the lower clamp");
	Check(GainStep(kMinimumGain, -32.5f, 0.01f, true, false) > 0.0f,
		"minimum gain can move inward from the boundary");
	Check(GainStep(kMaximumGain, -12.5f, 0.01f, true, false) < 0.0f,
		"maximum gain can move inward from the boundary");
	CheckNear(FrameDelta(2.0f), kMaximumFrameDelta, "long frame stalls are bounded");
	CheckNear(FrameDelta(std::numeric_limits<float>::quiet_NaN()), 0.0f, "NaN time cannot advance");
	Check(ClassifyLevel(-25.0f, 0.5f, true, true, false) == LevelStatus::Adjusting,
		"lower broad-window boundary still needs centering");
	Check(ClassifyLevel(-20.0f, 0.5f, true, true, false) == LevelStatus::Adjusting,
		"upper broad-window boundary still needs centering");

	Check(ClassifyLevel(-30.0f, 0.5f, false, true, false) == LevelStatus::TooQuiet,
		"quiet level requests more signal");
	Check(ClassifyLevel(-30.0f, 1.0f, false, true, false) == LevelStatus::TurnUp,
		"quiet input at maximum gain asks for analogue gain");
	Check(ClassifyLevel(-10.0f, 0.01f, false, true, false) == LevelStatus::TurnDown,
		"loud input at minimum gain asks to turn down");
	Check(ClassifyLevel(-30.0f, 0.5f, true, true, false) == LevelStatus::TooQuiet,
		"manual gain path keeps the measured quiet warning");
	Check(ClassifyLevel(-30.0f, 0.5f, false, false, false) == LevelStatus::SignalNeeded,
		"missing fresh signal does not report a measured level");
	Check(ClassifyLevel(0.0f, 0.5f, true, true, false) == LevelStatus::Clipping,
		"detector ceiling is treated as clipping");
	Check(!IsMutePass(false, false) && IsMutePass(true, false) && !IsMutePass(true, true),
		"only the mute-only calibration flag state admits noise-floor samples");

	HoldProgress firstHold{};
	for (int i = 0; i < 5; ++i)
		firstHold = AdvanceHold(firstHold, kTargetDb, 0.1f, true, false, false);
	CheckNear(firstHold.elapsedSeconds, 0.5f, "in-range time accumulates");
	CheckNear(firstHold.percent, 100.0f / 3.0f, "hold progress is normalized to 1.5 seconds");
	Check(!firstHold.accepted, "partial hold is not accepted");
	HoldProgress completed = firstHold;
	for (int i = 0; i < 10; ++i)
		completed = AdvanceHold(completed, kTargetDb, 0.1f, true, false, false);
	Check(completed.accepted && completed.percent == 100.0f, "full hold accepts at 1.5 seconds");
	CheckNear(AdvanceHold({ .elapsedSeconds = 1.0f }, kTargetDb - 1.1f, 0.1f, true, false, false).elapsedSeconds, 1.1f,
		"the recommended range counts toward the hold");
	CheckNear(AdvanceHold({ .elapsedSeconds = 1.0f }, kTargetDb, 0.1f, false, false, false).elapsedSeconds, 0.975f,
		"stale signal slowly loses progress");
	CheckNear(AdvanceHold({ .elapsedSeconds = 1.0f }, -30.0f, 0.1f, true, false, false).elapsedSeconds, 0.975f,
		"quiet strum decay does not erase progress at once");
	CheckNear(StartingGain(0.62f), 0.62f, "a stored calibration is the starting gain");
	CheckNear(StartingGain(1.0f), kDefaultStartingGain, "a gain stored at the maximum clamp is not reused");
	CheckNear(StartingGain(0.0f), kDefaultStartingGain, "no stored gain starts at the game's boot default");
	CheckNear(StartingGain(std::nanf("")), kDefaultStartingGain, "an unreadable gain starts at the boot default");

	HoldProgress quiet{};
	for (int i = 0; i < 30; ++i)
		quiet = AdvanceHold(quiet, -40.0f, 0.1f, true, false, true);
	Check(quiet.elapsedSeconds == 0.0f && !quiet.accepted,
		"quiet detector readings do not advance the short-window assessment");

	HoldProgress steady{};
	for (int i = 0; i < 15; ++i)
		steady = AdvanceHold(steady, kTargetDb, 0.1f, true, false, true);
	Check(steady.accepted && steady.percent == 100.0f,
		"steady target-level signal completes both peak-aware and ordinary holds");

	HoldProgress strummed{};
	for (int i = 0; i < 40; ++i) {
		strummed = AdvanceHold(strummed, kTargetDb, 0.02f, true, false, true);
		strummed = AdvanceHold(strummed, -34.0f, 0.02f, true, false, true);
	}
	Check(strummed.accepted && strummed.detectorPeakReady && strummed.detectorPeakDb == kTargetDb,
		"repeated target-level strums tolerate quiet gaps within the short peak window");
	auto lapsed = AdvanceHold({}, kTargetDb, 0.02f, true, false, true);
	lapsed = AdvanceHold(lapsed, -34.0f, 0.06f, true, false, true);
	Check(lapsed.detectorPeakDb == -34.0f,
		"after a gap longer than the peak window the held peak follows the quieter level");

	const auto clipped = AdvanceHold(strummed, -1.0f, 0.1f, true, true, true);
	Check(clipped.elapsedSeconds == 0.0f && !clipped.detectorPeakReady,
		"clipping immediately resets progress and the held detector peak");

	const auto stageReset = ResetHold();
	Check(stageReset.elapsedSeconds == 0.0f && !stageReset.detectorPeakReady
		&& !stageReset.accepted && stageReset.percent == 0.0f && stageReset.detectorPeakDb == -96.0f
		&& !AdvanceHold(stageReset, -34.0f, 0.1f, true, false, true).accepted,
		"a new playing stage starts without prior progress or a held peak");

	Check(!MuteStepMayFinish(0, 0) && !MuteStepMayFinish(kMuteSettleMilliseconds + 1000, 3000),
		"the mute step waits for enough quiet floor samples");
	Check(MuteStepMayFinish(kMuteSettleMilliseconds + kMuteMinimumQuietMilliseconds, 2600),
		"the mute step may finish once the floor has its quiet window");
	Check(MuteStepMayFinish(0, kMuteStepTimeoutMilliseconds),
		"a noisy room cannot hold the mute step forever");
	Check(kMuteCeilingDb <= kWindowLowDb - 20.0f && kMuteCeilingDb > -113.0f + 20.0f,
		"mute ceiling sits well under the playing window and above a clean interface floor");
	Check(ClampFloorOffset(-100) == -12 && ClampFloorOffset(100) == 12,
		"floor offset stays within the player range");
	CheckNear(FloorWithOffset(-113.0f, 0, 3.0f), -110.0f, "measured jitter is added to the unclamped base");
	CheckNear(FloorWithOffset(-113.0f, -3, 3.0f), -113.0f, "negative offset follows the measured jitter");
	const std::array<float, 5> floorSamples{ -96.0f, -96.0f, -94.0f, -30.0f, -96.0f };
	CheckNear(MeasureFloor(floorSamples, floorSamples.size()).baseDb, -96.0f,
		"median ignores a short loud excursion during the mute pass");
	const std::array<float, 4> evenSamples{ -100.0f, -96.0f, -92.0f, -88.0f };
	CheckNear(MeasureFloor(evenSamples, evenSamples.size()).baseDb, -94.0f,
		"even sample counts average the two middle values");
	const std::array<float, 10> measuredSamples{
		-114.0f, -113.0f, -113.0f, -113.0f, -113.0f,
		-113.0f, -112.0f, -111.0f, -110.0f, -80.0f };
	const auto floor = MeasureFloor(measuredSamples, measuredSamples.size());
	CheckNear(floor.baseDb, -113.0f, "floor uses the median of the mute window");
	CheckNear(floor.jitterDb, 3.0f, "jitter uses p90 minus median");
	CheckNear(FloorWithOffset(floor.baseDb, -3, floor.jitterDb), -113.0f,
		"offset applies after measured base and jitter");

	if (failures) {
		std::printf("%d calibration policy check(s) failed\n", failures);
		return 1;
	}
	std::printf("CalibrationPolicy: all checks passed\n");
	return 0;
}
