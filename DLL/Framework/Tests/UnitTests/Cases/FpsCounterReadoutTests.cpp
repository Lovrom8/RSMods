#include "Mods/FpsCounterReadout.hpp"

#include <cmath>
#include <cstring>
#include <optional>

namespace {
	bool Near(double actual, double expected) {
		return std::abs(actual - expected) < 0.01;
	}
}

// One timing object runs through every step, so the checks share a test.
TEST(FpsCounterReadout, TimingAndReadout) {
	FpsCounter::Timing timing;
	timing.RecordFrame(0.001);
	EXPECT_TRUE(timing.Current().framesPerSecond == 0.0) << "duplicate sub-2 ms render callbacks are ignored";

	// Alternating 10 ms and 30 ms frames average 50 FPS, while the final frame alone suggests 33 FPS.
	for (int index = 0; index < 25; ++index) {
		timing.RecordFrame(0.01);
		timing.RecordFrame(0.03);
	}
	const auto readings = timing.Current();
	EXPECT_TRUE(Near(readings.framesPerSecond, 50.0)) << "FPS uses the elapsed window, not the last interval";
	EXPECT_TRUE(Near(readings.longestFrameMilliseconds, 30.0)) << "longest frame is measured over its one-second window";

	const auto text = FpsCounter::FormatReadout(readings, true, true, true, 24.75, 181.2);
	EXPECT_TRUE(std::strcmp(text.data(), "50 fps  20.0 ms  max 30.0 ms  boot 24.75 s  up 181.20 s") == 0)
		<< "all selected readouts are formatted";

	const auto clockOnly = FpsCounter::FormatReadout(readings, false, false, false, std::nullopt, 12.0);
	EXPECT_TRUE(std::strcmp(clockOnly.data(), "up 12.00 s") == 0) << "uptime can show without FPS";
}
