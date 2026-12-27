#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace DetectionTweakerPolicy {
	inline constexpr int kPitchScaleMin = 50;
	inline constexpr int kPitchScaleMax = 200;
	inline constexpr int kPitchScaleDefault = 100;

	inline constexpr int kTimingScaleMin = 50;
	inline constexpr int kTimingScaleMax = 200;
	inline constexpr int kTimingScaleDefault = 100;

	inline constexpr int kTunerScaleMin = 25;
	inline constexpr int kTunerScaleMax = 200;
	inline constexpr int kTunerScaleDefault = 100;

	inline constexpr int ClampPitchScale(int percent) noexcept {
		return std::clamp(percent, kPitchScaleMin, kPitchScaleMax);
	}

	inline constexpr int ClampTimingScale(int percent) noexcept {
		return std::clamp(percent, kTimingScaleMin, kTimingScaleMax);
	}

	inline constexpr int ClampTunerScale(int percent) noexcept {
		return std::clamp(percent, kTunerScaleMin, kTunerScaleMax);
	}

	inline constexpr float ScaleFactor(bool enabled, int clampedPercent) noexcept {
		if (!enabled || clampedPercent == 100)
			return 1.0f;

		return static_cast<float>(clampedPercent) * 0.01f;
	}

	inline float ScaleTolerance(float value, bool enabled, int clampedPercent) noexcept {
		if (!enabled || clampedPercent == 100)
			return value;

		if (!std::isfinite(value))
			return value;

		if (value <= 0.0f)
			return 0.0f;

		const float scaled = value * ScaleFactor(enabled, clampedPercent);
		if (!std::isfinite(scaled) || scaled < 0.0f)
			return 0.0f;

		return scaled;
	}

	inline float ScaleSignedBound(float bound, bool enabled, int clampedPercent) noexcept {
		if (!enabled || clampedPercent == 100)
			return bound;

		if (!std::isfinite(bound))
			return bound;

		const float scaled = bound * ScaleFactor(enabled, clampedPercent);
		if (!std::isfinite(scaled))
			return bound;

		return scaled;
	}

	// The three game functions the tweaker hooks, in the order the sliders use them.
	enum class HookSite : std::size_t {
		PitchTolerance,
		TimingWindow,
		TunerTolerance,
	};

	inline constexpr std::size_t kHookSiteCount = 3;

	// The sites to hook, in order. A site that did not match this build is left out and the others still install.
	struct HookPlan {
		std::array<HookSite, kHookSiteCount> sites{};
		std::size_t count = 0;
	};

	constexpr HookPlan PlanHooks(const std::array<bool, kHookSiteCount>& matched) noexcept {
		HookPlan plan;

		for (std::size_t i = 0; i < kHookSiteCount; ++i) {
			if (!matched[i])
				continue;

			plan.sites[plan.count] = static_cast<HookSite>(i);
			++plan.count;
		}

		return plan;
	}
}
