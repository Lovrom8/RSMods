#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace CalibrationPolicy {
	inline constexpr float kTargetDb = -22.5f;
	inline constexpr float kWindowLowDb = -25.0f;
	inline constexpr float kWindowHighDb = -20.0f;
	inline constexpr float kCenterToleranceDb = 1.0f;
	inline constexpr float kHoldSeconds = 1.5f;
	inline constexpr float kDetectorPeakHoldSeconds = 0.05f;
	inline constexpr float kOutsideDecayRate = 0.25f;
	inline constexpr unsigned kMuteSettleMilliseconds = 1000;
	// A mute reading above this is not a noise floor: a string still sounding, or an interface too
	// noisy to play cleanly.
	inline constexpr float kMuteCeilingDb = -88.0f;
	// The game ends the mute step after about 1.8 s of quiet; hold it until the floor has this much
	// quiet after the settle, but never longer than the timeout (a noisy room keeps the old floor).
	inline constexpr unsigned kMuteMinimumQuietMilliseconds = 1500;
	inline constexpr unsigned kMuteStepTimeoutMilliseconds = 8000;
	inline constexpr float kMinimumGain = 0.01f;
	inline constexpr float kMaximumGain = 1.0f;
	inline constexpr float kGainRatePerDb = 0.05f;
	inline constexpr float kMaximumGainRate = 0.6f;
	inline constexpr float kMaximumFrameDelta = 0.1f;
	inline constexpr float kDetectorToInputRmsDb = 4.3f;
	inline constexpr float kStockFloorOffsetDb = 8.0f;
	inline constexpr int kDefaultFloorOffsetDb = 0;
	inline constexpr int kMinimumFloorOffsetDb = -12;
	inline constexpr int kMaximumFloorOffsetDb = 12;

	enum class LevelStatus {
		SignalNeeded,
		Adjusting,
		Settling,
		TooQuiet,
		TooLoud,
		TurnUp,
		TurnDown,
		Clipping,
	};

	struct HoldProgress {
		float elapsedSeconds = 0.0f;
		float percent = 0.0f;
		bool accepted = false;
		float detectorPeakDb = -96.0f;
		float detectorPeakRemainingSeconds = 0.0f;
		bool detectorPeakReady = false;
	};

	inline HoldProgress ResetHold() noexcept {
		return {};
	}

	inline float FrameDelta(float seconds) noexcept {
		if (!std::isfinite(seconds))
			return 0.0f;
		return std::clamp(seconds, 0.0f, kMaximumFrameDelta);
	}

	inline bool IsInsideTarget(float levelDb) noexcept {
		return std::isfinite(levelDb) && std::fabs(levelDb - kTargetDb) <= kCenterToleranceDb;
	}

	inline bool IsMutePass(bool validationFlag, bool secondPassFlag) noexcept {
		return validationFlag && !secondPassFlag;
	}

	inline float GainStep(float gain, float levelDb, float frameDelta, bool freshSignal, bool manualGain) noexcept {
		if (!freshSignal || manualGain || !std::isfinite(gain) || !std::isfinite(levelDb))
			return 0.0f;

		const float boundedGain = std::clamp(gain, kMinimumGain, kMaximumGain);
		const float errorDb = kTargetDb - levelDb;
		const float rate = std::clamp(errorDb * kGainRatePerDb * boundedGain,
			-kMaximumGainRate, kMaximumGainRate);
		if ((boundedGain >= kMaximumGain && rate > 0.0f)
			|| (boundedGain <= kMinimumGain && rate < 0.0f))
			return 0.0f;

		return rate * FrameDelta(frameDelta);
	}

	inline LevelStatus ClassifyLevel(float levelDb, float gain, bool manualGain,
		bool freshSignal, bool clipping) noexcept {
		if (!freshSignal)
			return LevelStatus::SignalNeeded;
		if (clipping || !std::isfinite(levelDb) || levelDb >= 0.0f)
			return LevelStatus::Clipping;
		if (levelDb < kWindowLowDb) {
			if (!manualGain && std::isfinite(gain) && gain >= kMaximumGain)
				return LevelStatus::TurnUp;
			return LevelStatus::TooQuiet;
		}
		if (levelDb > kWindowHighDb) {
			if (!manualGain && std::isfinite(gain) && gain <= kMinimumGain)
				return LevelStatus::TurnDown;
			return LevelStatus::TooLoud;
		}
		return IsInsideTarget(levelDb) ? LevelStatus::Settling : LevelStatus::Adjusting;
	}

	inline HoldProgress AdvanceHold(HoldProgress progress, float levelDb, float frameDelta,
		bool freshSignal, bool clipping, bool useDetectorPeak) noexcept {
		if (clipping || !std::isfinite(levelDb))
			return {};

		const float delta = FrameDelta(frameDelta);
		bool inRange = freshSignal && levelDb >= kWindowLowDb && levelDb <= kWindowHighDb;
		if (useDetectorPeak) {
			if (progress.detectorPeakReady) {
				progress.detectorPeakRemainingSeconds = (std::max)(0.0f,
					progress.detectorPeakRemainingSeconds - delta);
				if (progress.detectorPeakRemainingSeconds == 0.0f)
					progress.detectorPeakReady = false;
			}

			if (freshSignal && (!progress.detectorPeakReady || levelDb >= progress.detectorPeakDb)) {
				progress.detectorPeakDb = levelDb;
				progress.detectorPeakRemainingSeconds = kDetectorPeakHoldSeconds;
				progress.detectorPeakReady = true;
			}

			inRange = progress.detectorPeakReady && progress.detectorPeakDb >= kWindowLowDb
				&& progress.detectorPeakDb <= kWindowHighDb;
		}
		else {
			progress.detectorPeakDb = -96.0f;
			progress.detectorPeakRemainingSeconds = 0.0f;
			progress.detectorPeakReady = false;
		}

		progress.elapsedSeconds = std::clamp(progress.elapsedSeconds
			+ (inRange ? delta : -delta * kOutsideDecayRate), 0.0f, kHoldSeconds);
		progress.accepted = progress.elapsedSeconds >= kHoldSeconds;
		progress.percent = progress.accepted ? 100.0f
			: progress.elapsedSeconds * (100.0f / kHoldSeconds);
		return progress;
	}

	// The game boots the input at 0.17 when no calibration is stored.
	inline constexpr float kDefaultStartingGain = 0.17f;

	// A stored gain pinned at either clamp is a failed calibration, not a starting point.
	inline float StartingGain(float storedGain) noexcept {
		if (!std::isfinite(storedGain) || storedGain <= kMinimumGain || storedGain >= kMaximumGain)
			return kDefaultStartingGain;
		return storedGain;
	}

	inline bool MuteStepMayFinish(unsigned quietMilliseconds, unsigned stepMilliseconds) noexcept {
		return quietMilliseconds >= kMuteSettleMilliseconds + kMuteMinimumQuietMilliseconds
			|| stepMilliseconds >= kMuteStepTimeoutMilliseconds;
	}

	inline int ClampFloorOffset(int offsetDb) noexcept {
		return std::clamp(offsetDb, kMinimumFloorOffsetDb, kMaximumFloorOffsetDb);
	}

	inline float FloorWithOffset(float floorDb, int offsetDb, float jitterDb = 0.0f) noexcept {
		if (!std::isfinite(floorDb))
			return floorDb;
		return floorDb + jitterDb + static_cast<float>(ClampFloorOffset(offsetDb));
	}

	struct FloorMeasurement {
		float baseDb;
		float jitterDb;
	};

	template <std::size_t Size>
	inline FloorMeasurement MeasureFloor(std::array<float, Size> samples, std::size_t count) noexcept {
		count = (std::min)(count, Size);
		if (count == 0)
			return { 0.0f, 0.0f };
		std::sort(samples.begin(), samples.begin() + count);
		const std::size_t middle = count / 2;
		const float median = count % 2 ? samples[middle]
			: samples[middle - 1] * 0.5f + samples[middle] * 0.5f;
		const std::size_t p90 = (count * 9 + 9) / 10 - 1;
		return { median, (std::max)(0.0f, samples[p90] - median) };
	}

}
