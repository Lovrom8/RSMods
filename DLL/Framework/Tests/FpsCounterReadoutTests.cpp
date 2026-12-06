#include "../../Mods/FpsCounterReadout.hpp"

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

namespace {
	int g_failures = 0;

	void Check(const std::string& name, bool ok) {
		if (ok) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << "\n";
	}

	bool Near(double actual, double expected) {
		return std::abs(actual - expected) < 0.01;
	}
}

int main() {
	std::cout << "FPS counter readout tests\n";

	FpsCounter::Timing timing;
	timing.RecordFrame(0.001);
	Check("duplicate sub-2 ms render callbacks are ignored", timing.Current().framesPerSecond == 0.0);

	// Alternating 10 ms and 30 ms frames average 50 FPS, while the final frame alone suggests 33 FPS.
	for (int index = 0; index < 25; ++index) {
		timing.RecordFrame(0.01);
		timing.RecordFrame(0.03);
	}
	const auto readings = timing.Current();
	Check("FPS uses the elapsed window, not the last interval", Near(readings.framesPerSecond, 50.0));
	Check("longest frame is measured over its one-second window", Near(readings.longestFrameMilliseconds, 30.0));

	const auto text = FpsCounter::FormatReadout(readings, true, true, true, 24.75, 181.2);
	Check("all selected readouts are formatted", std::strcmp(text.data(), "50 fps  20.0 ms  max 30.0 ms  boot 24.75 s  up 181.20 s") == 0);

	const auto clockOnly = FpsCounter::FormatReadout(readings, false, false, false, std::nullopt, 12.0);
	Check("uptime can show without FPS", std::strcmp(clockOnly.data(), "up 12.00 s") == 0);

	std::cout << (g_failures == 0 ? "ALL FPS COUNTER READOUT TESTS PASSED\n" : "FPS COUNTER READOUT TESTS FAILED\n");
	return g_failures == 0 ? 0 : 1;
}
