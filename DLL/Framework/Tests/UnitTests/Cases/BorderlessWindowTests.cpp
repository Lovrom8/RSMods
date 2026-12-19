#include "BorderlessWindow.hpp"
#include <cmath>
#include <random>
#include <string>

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

// Law-style checks: a seeded generator mixes real display modes with random sizes (zero, negative
// and unknown included) and every case must satisfy the rules below.
namespace {
	std::string Show(Size s) {
		return "{" + std::to_string(s.width) + "," + std::to_string(s.height) + "}";
	}

	bool Same(Size a, Size b) { return a.width == b.width && a.height == b.height; }

	struct Case {
		Size monitor;
		Size client;
		Size window;
		Size physical;
	};

	std::string Show(const Case& c) {
		return "monitor=" + Show(c.monitor) + " client=" + Show(c.client) + " window=" + Show(c.window)
			+ " physical=" + Show(c.physical);
	}

	long Weight(const Case& c) {
		auto a = [](long v) { return v < 0 ? -v : v; };
		return a(c.monitor.width) + a(c.monitor.height) + a(c.client.width) + a(c.client.height)
			+ a(c.window.width) + a(c.window.height) + a(c.physical.width) + a(c.physical.height);
	}

	constexpr Size modes[] = {
		{ 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 },
		{ 2560, 1440 }, { 2560, 1600 }, { 3440, 1440 }, { 3840, 1600 }, { 3840, 2160 }, { 5120, 1440 },
		{ 5120, 2880 }, { 7680, 4320 },
	};
	constexpr double scales[] = { 1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 3.0 };

	Size ScaleUp(Size s, double f) {
		return { std::lround(s.width * f), std::lround(s.height * f) };
	}

	struct Generator {
		std::mt19937 rng;
		explicit Generator(unsigned seed) : rng(seed) {}

		long Below(long n) { return static_cast<long>(rng() % static_cast<unsigned long>(n)); }
		Size Mode() { return modes[Below(static_cast<long>(std::size(modes)))]; }
		double Scale() { return scales[Below(static_cast<long>(std::size(scales)))]; }
		Size Random() {
			switch (Below(6)) {
			case 0: return {};
			case 1: return { Below(9) - 4, Below(9) - 4 };
			case 2: return { Below(400) - 100, Below(400) - 100 };
			default: return { Below(8000), Below(5000) };
			}
		}
		// A client or window as the game could report it: a mode, a mode plus frame padding,
		// the physical or logical desktop, or garbage.
		Size Surface(Size monitor, Size physical) {
			switch (Below(8)) {
			case 0: return monitor;
			case 1: return physical;
			case 2: return { physical.width + Below(40), physical.height + Below(80) };
			case 3: return { physical.width - Below(40), physical.height - Below(80) };
			case 4: return Mode();
			case 5: return { physical.width, monitor.height };
			case 6: return { monitor.width, physical.height };
			default: return Random();
			}
		}
		Case Next() {
			Case c{};
			if (Below(3) == 0) {
				// Fully random, degenerate sizes included.
				c.monitor = Random();
				c.physical = Below(4) == 0 ? Size{} : Random();
			}
			else {
				c.monitor = Mode();
				switch (Below(5)) {
				case 0: c.physical = {}; break;
				case 1: c.physical = Mode(); break;
				default: c.physical = ScaleUp(c.monitor, Scale()); break;
				}
			}
			c.client = Surface(c.monitor, c.physical);
			c.window = Surface(c.monitor, c.physical);
			return c;
		}
	};

	// Runs a law over many generated cases; reports the smallest failing case.
	template <class Law>
	void ForAll(const char* name, Law law, int count = 4000, unsigned seed = 0x4B1D) {
		Generator gen(seed);
		bool failed = false;
		Case worst{};
		std::string why;
		for (int i = 0; i < count; ++i) {
			const Case c = gen.Next();
			const std::string reason = law(c);
			if (!reason.empty() && (!failed || Weight(c) < Weight(worst))) {
				failed = true;
				worst = c;
				why = reason;
			}
		}
		EXPECT_FALSE(failed) << name << " broken by smallest case " << Show(worst) << ": " << why;
	}

	bool Native(Size surface, Size physical) { return Same(surface, physical); }
	bool Covers(Size physical, Size monitor) {
		return physical.width >= monitor.width && physical.height >= monitor.height;
	}
}

TEST(BorderlessWindowLaws, ResultIsMonitorOrPhysical) {
	ForAll("monitor-or-physical", [](const Case& c) -> std::string {
		const Size r = TargetSize(c.monitor, c.client, c.window, c.physical);
		return Same(r, c.monitor) || Same(r, c.physical) ? "" : "got " + Show(r);
	});
}

TEST(BorderlessWindowLaws, PhysicalOnlyWhenNativeAndCovering) {
	ForAll("physical-iff-native-and-covers", [](const Case& c) -> std::string {
		const Size r = TargetSize(c.monitor, c.client, c.window, c.physical);
		const bool want = (Native(c.client, c.physical) || Native(c.window, c.physical)) && Covers(c.physical, c.monitor);
		if (want && !Same(r, c.physical)) return "native and covering but got " + Show(r);
		if (!want && !Same(r, c.monitor)) return "not native or not covering but got " + Show(r);
		return "";
	});
}

TEST(BorderlessWindowLaws, UnknownPhysicalYieldsMonitor) {
	// A real monitor is never negative: monitor={-2,-3} with a {0,0} surface and unknown physical
	// "covers" and returns {0,0}, which the game cannot hit.
	ForAll("unknown-physical", [](const Case& c) -> std::string {
		if (c.monitor.width < 0 || c.monitor.height < 0) return "";
		const Size r = TargetSize(c.monitor, c.client, c.window, {});
		return Same(r, c.monitor) ? "" : "got " + Show(r);
	});
}

TEST(BorderlessWindowLaws, NeverSmallerThanMonitorWhenPhysical) {
	ForAll("covers-monitor", [](const Case& c) -> std::string {
		const Size r = TargetSize(c.monitor, c.client, c.window, c.physical);
		if (Same(r, c.physical) && !Covers(r, c.monitor)) return "physical chosen below monitor, got " + Show(r);
		return "";
	});
}

TEST(BorderlessWindowLaws, ResultIsStable) {
	ForAll("idempotence", [](const Case& c) -> std::string {
		const Size r = TargetSize(c.monitor, c.client, c.window, c.physical);
		const Size again = TargetSize(c.monitor, r, r, c.physical);
		return Same(r, again) ? "" : "first " + Show(r) + " then " + Show(again);
	});
}

TEST(BorderlessWindowLaws, ScaledDisplayKeepsNativeClient) {
	Generator gen(0x5CA1E);
	for (int i = 0; i < 3000; ++i) {
		const Size monitor = gen.Mode();
		const double s = scales[1 + gen.Below(static_cast<long>(std::size(scales)) - 1)];
		const Size physical = ScaleUp(monitor, s);
		const Size frameWindow{ physical.width + gen.Below(40), physical.height + gen.Below(80) };
		SCOPED_TRACE("monitor=" + Show(monitor) + " scale=" + std::to_string(s));
		ExpectSize(TargetSize(monitor, physical, frameWindow, physical), physical);
		ExpectSize(TargetSize(monitor, frameWindow, physical, physical), physical);
		ExpectSize(TargetSize(monitor, monitor, monitor, physical), monitor);
	}
}
