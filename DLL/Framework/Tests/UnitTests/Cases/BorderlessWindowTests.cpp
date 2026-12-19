#include "BorderlessWindow.hpp"

namespace {
	using BorderlessWindow::Size;
	using BorderlessWindow::TargetSize;

	constexpr Size desktop{ 3840, 2160 };
	constexpr Size scaled{ 2560, 1440 };

	void ExpectSize(Size actual, Size expected) {
		EXPECT_EQ(actual.width, expected.width);
		EXPECT_EQ(actual.height, expected.height);
	}
}

TEST(BorderlessWindowTests, PreserveNativeClientAt150Percent) {
	ExpectSize(TargetSize(scaled, desktop, { 3856, 2199 }, desktop), desktop);
}

TEST(BorderlessWindowTests, StripFrameFromNativeWindow) {
	ExpectSize(TargetSize(scaled, { 3824, 2121 }, desktop, desktop), desktop);
}

TEST(BorderlessWindowTests, KeepLogicalFullscreen) {
	ExpectSize(TargetSize(scaled, scaled, scaled, desktop), scaled);
}

TEST(BorderlessWindowTests, ExpandWindowedClient) {
	ExpectSize(TargetSize(desktop, scaled, scaled, desktop), desktop);
}

TEST(BorderlessWindowTests, FitSmallerExternalMonitor) {
	ExpectSize(TargetSize(scaled, desktop, desktop, scaled), scaled);
}

TEST(BorderlessWindowTests, RejectPartialMatch) {
	ExpectSize(TargetSize(scaled, { 3840, 1440 }, { 3856, 1479 }, desktop), scaled);
}

TEST(BorderlessWindowTests, UnknownDisplayMode) {
	ExpectSize(TargetSize(desktop, desktop, desktop, {}), desktop);
}

TEST(BorderlessWindowTests, RejectOneAxisCoverage) {
	// Native width matches but the mode is shorter than the monitor.
	ExpectSize(TargetSize({ 2560, 1600 }, { 1920, 1080 }, { 1936, 1119 }, { 1920, 1080 }), (Size{ 2560, 1600 }));
}

TEST(BorderlessWindowTests, UnknownDisplayModeWithOversizedInput) {
	ExpectSize(TargetSize(scaled, desktop, desktop, {}), scaled);
}
