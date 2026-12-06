#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <optional>

namespace FpsCounter {
	struct Readings {
		double framesPerSecond = 0.0;
		double longestFrameMilliseconds = 0.0;
	};

	class Timing {
	public:
		void Reset() noexcept {
			fpsWindowSeconds_ = 0.0;
			longestWindowSeconds_ = 0.0;
			longestFrameSeconds_ = 0.0;
			fpsFrameCount_ = 0;
			readings_ = {};
		}

		void RecordFrame(double frameSeconds) noexcept {
			if (!std::isfinite(frameSeconds) || frameSeconds < kMinimumFrameSeconds)
				return;

			fpsWindowSeconds_ += frameSeconds;
			longestWindowSeconds_ += frameSeconds;
			++fpsFrameCount_;
			longestFrameSeconds_ = (std::max)(longestFrameSeconds_, frameSeconds);

			if (fpsWindowSeconds_ >= kFpsWindowSeconds) {
				readings_.framesPerSecond = fpsFrameCount_ / fpsWindowSeconds_;
				fpsFrameCount_ = 0;
				fpsWindowSeconds_ = 0.0;
			}

			if (longestWindowSeconds_ >= kLongestWindowSeconds) {
				readings_.longestFrameMilliseconds = longestFrameSeconds_ * 1000.0;
				longestFrameSeconds_ = 0.0;
				longestWindowSeconds_ = 0.0;
			}
		}

		Readings Current() const noexcept {
			return readings_;
		}

	private:
		static constexpr double kMinimumFrameSeconds = 0.002;
		static constexpr double kFpsWindowSeconds = 0.5;
		static constexpr double kLongestWindowSeconds = 1.0;

		double fpsWindowSeconds_ = 0.0;
		double longestWindowSeconds_ = 0.0;
		double longestFrameSeconds_ = 0.0;
		unsigned int fpsFrameCount_ = 0;
		Readings readings_{};
	};

	inline std::array<char, 128> FormatReadout(const Readings& readings, bool showFps,
		bool showFrameTime, bool showLongestFrame, std::optional<double> bootSeconds,
		std::optional<double> uptimeSeconds) {
		std::array<char, 128> text{};
		std::size_t length = 0;
		const auto append = [&text, &length](const char* format, auto... values) {
			const std::size_t remaining = text.size() - length;
			const int written = std::snprintf(text.data() + length, remaining, format, values...);
			if (written < 0)
				return;

			length += (std::min)(static_cast<std::size_t>(written), remaining - 1);
		};

		if (showFps) {
			append("%.0f fps", readings.framesPerSecond);
			if (showFrameTime && readings.framesPerSecond > 0.0)
				append("  %.1f ms", 1000.0 / readings.framesPerSecond);
			if (showLongestFrame)
				append("  max %.1f ms", readings.longestFrameMilliseconds);
		}

		if (bootSeconds)
			append("%sboot %.2f s", length ? "  " : "", *bootSeconds);
		if (uptimeSeconds)
			append("%sup %.2f s", length ? "  " : "", *uptimeSeconds);

		return text;
	}
}
