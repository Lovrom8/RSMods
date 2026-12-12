#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

namespace CalibrationPolicy {
	// FCOMP m32real retains the original instruction width, with a DLL-owned operand.
	inline constexpr std::array<unsigned char, 6> SustainComparison(std::uint32_t operand) noexcept {
		return { 0xD8, 0x1D, static_cast<unsigned char>(operand), static_cast<unsigned char>(operand >> 8),
			static_cast<unsigned char>(operand >> 16), static_cast<unsigned char>(operand >> 24) };
	}

	// Only live meter publications show the calibration overlay.
	inline float OverlayOpacity(unsigned lastSeen, unsigned now) {
		const unsigned age = now - lastSeen;
		return lastSeen && age < 600
			? age <= 250 ? 1.0f : 1.0f - static_cast<float>(age - 250) / 350.0f
			: 0.0f;
	}

	inline constexpr unsigned kNoticeMinimumMilliseconds = 1200;
	struct Notice {
		bool visible = false;
		unsigned lastTrueAt = 0;
	};

	// The notice stays up while its condition holds and for the minimum interval after the last frame it held.
	inline bool UpdateNotice(Notice& notice, bool condition, unsigned now) noexcept {
		if (condition) {
			notice.visible = true;
			notice.lastTrueAt = now;
		}
		else if (notice.visible && now - notice.lastTrueAt >= kNoticeMinimumMilliseconds) {
			notice.visible = false;
		}
		return notice.visible;
	}

	inline constexpr float kTargetDb = -22.5f;
	inline constexpr float kWindowLowDb = -26.0f;
	inline constexpr float kWindowHighDb = -17.0f;
	inline constexpr float kCenterToleranceDb = 1.0f;
	inline constexpr float kHoldSeconds = 1.5f;
	inline constexpr float kDetectorPeakHoldSeconds = 0.05f;
	inline constexpr float kOutsideDecayRate = 0.25f;
	inline constexpr unsigned kMuteSettleMilliseconds = 1000;
	inline constexpr unsigned kMuteFallStopMilliseconds = 250;
	inline constexpr float kMuteFallToleranceDb = 0.25f;
	inline constexpr unsigned kMuteWindowMilliseconds = 3000;
	inline constexpr std::size_t kMuteMinimumSamples = 16;
	inline constexpr float kMuteCeilingDb = -60.0f;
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

	enum class CaptureMode : std::uint32_t { Unknown, Wasapi, Asio };
	inline int SelectedInputId(std::uint32_t mode, const std::array<std::uint32_t, 10>& modes) noexcept {
		if (mode == 5)
			return -1;
		int match = -1;
		for (std::size_t i = 0; i < modes.size(); ++i) {
			if (modes[i] == mode) {
				if (match >= 0)
					return -1;
				match = static_cast<int>(i);
			}
		}
		return match;
	}

	inline constexpr CaptureMode ClassifyCaptureMode(bool endpointKnown, bool asioName,
		bool suspiciousName, bool rsAsioLoaded, bool iniLoaded, bool asioEnabled,
		bool matchingInputEnabled) noexcept {
		if (!endpointKnown || (rsAsioLoaded && !iniLoaded))
			return CaptureMode::Unknown;
		if (asioName)
			return rsAsioLoaded && iniLoaded && asioEnabled && matchingInputEnabled
				? CaptureMode::Asio : CaptureMode::Unknown;
		return suspiciousName ? CaptureMode::Unknown : CaptureMode::Wasapi;
	}

	inline constexpr float kMinimumTrimDb = -12.0f;
	inline constexpr float kMaximumTrimDb = 6.0f;

	inline float FixedTrimDb(float acceptedLevelDb) noexcept {
		return std::isfinite(acceptedLevelDb)
			? std::clamp(kTargetDb - acceptedLevelDb, kMinimumTrimDb, kMaximumTrimDb) : 0.0f;
	}

	// A raw sample at or above this counts as a clip.
	inline constexpr float kClipLevelDb = -0.3f;

	// The trim only fine-tunes a clean pass: a clip during the loud steps keeps no trim (a trim after
	// the interface cannot undo clipping), and makeup gain never lifts the loudest raw sample of the
	// pass past the clip level. loudPeak is linear; 0 means unknown.
	inline bool CleanPassTrim(float trimDb, float loudPeak, bool clipped, float& trimOut) noexcept {
		if (clipped || !std::isfinite(trimDb))
			return false;
		float trim = std::clamp(trimDb, kMinimumTrimDb, kMaximumTrimDb);
		if (trim > 0.0f && std::isfinite(loudPeak) && loudPeak > 0.0f)
			trim = (std::min)(trim, (std::max)(0.0f, kClipLevelDb - 20.0f * std::log10(loudPeak)));
		trimOut = trim;
		return true;
	}

	// How much louder the player can hit before a raw sample clips; not finite when unknown.
	inline float HeadroomDb(float peak) noexcept {
		return std::isfinite(peak) && peak > 0.0f ? -20.0f * std::log10(peak)
			: std::numeric_limits<float>::quiet_NaN();
	}

	// "Range X dB | Headroom Y dB", with "--" for an unknown value.
	inline void FormatRangeHeadroom(char* text, std::size_t capacity, float rangeDb, float headroomDb) noexcept {
		char range[16] = "--";
		char headroom[16] = "--";
		if (std::isfinite(rangeDb))
			std::snprintf(range, sizeof(range), "%.1f", rangeDb);
		if (std::isfinite(headroomDb))
			std::snprintf(headroom, sizeof(headroom), "%.1f", headroomDb);
		std::snprintf(text, capacity, "Range %5s dB | Headroom %5s dB", range, headroom);
	}

	// The capture tap multiplies samples by this amplitude.
	inline float TrimGain(float trimDb) noexcept {
		return std::isfinite(trimDb)
			? std::pow(10.0f, std::clamp(trimDb, kMinimumTrimDb, kMaximumTrimDb) / 20.0f) : 1.0f;
	}

	// Every input uses the same 50 ms detector peak hold.
	inline constexpr bool HoldsDetectorPeak(CaptureMode) noexcept {
		return true;
	}

	// Only a known WASAPI endpoint lets the game steer the input gain; RS_ASIO and unknown input are manual.
	inline constexpr bool ManualGain(CaptureMode mode) noexcept {
		return mode != CaptureMode::Wasapi;
	}

	enum class ResultVolume { Interface, GameGain, Unavailable };

	inline constexpr ResultVolume ResultVolumeFor(CaptureMode mode, bool manual) noexcept {
		if (mode == CaptureMode::Asio || manual)
			return ResultVolume::Interface;
		return mode == CaptureMode::Wasapi ? ResultVolume::GameGain : ResultVolume::Unavailable;
	}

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
		bool counting = false;
		float detectorPeakDb = -96.0f;
		float detectorPeakRemainingSeconds = 0.0f;
		bool detectorPeakReady = false;
	};

	inline float AcceptedLevel(float currentDb, const HoldProgress& hold, bool useDetectorPeak) noexcept {
		return useDetectorPeak && hold.detectorPeakReady ? hold.detectorPeakDb : currentDb;
	}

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
		if (clipping)
			return LevelStatus::Clipping;
		if (!freshSignal)
			return LevelStatus::SignalNeeded;
		if (!std::isfinite(levelDb))
			return LevelStatus::SignalNeeded;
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
		if (!std::isfinite(levelDb))
			return {};
		// Time spent clipping does not count: the hold neither grows nor drains, and nothing resets.
		if (clipping) {
			progress.counting = false;
			return progress;
		}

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

		progress.counting = inRange;
		progress.elapsedSeconds = std::clamp(progress.elapsedSeconds
			+ (inRange ? delta : -delta * kOutsideDecayRate), 0.0f, kHoldSeconds);
		progress.accepted = progress.elapsedSeconds >= kHoldSeconds;
		progress.percent = progress.accepted ? 100.0f
			: progress.elapsedSeconds * (100.0f / kHoldSeconds);
		return progress;
	}

	// The game's held meter peak with no input; the play-normally step starts from it.
	inline constexpr float kMeterPeakIdleDb = -96.0f;

	// In the play-normally step the game records a meter sample, the hold's fresh signal, only while the
	// level is above 1.3 times its held peak in dB (UpdateVolumeMeters 0x005ED085). A clip's detector
	// transient raises that peak, so while a clip is latched the peak is kept at its value from before.
	inline float MeterPeakAfterClip(float peakDb, float cleanPeakDb, bool clipLatched) noexcept {
		return clipLatched && std::isfinite(cleanPeakDb) && std::isfinite(peakDb) && peakDb > cleanPeakDb
			? cleanPeakDb : peakDb;
	}

	inline float MapLineLevelToBand(float stockValue, float levelDb, float lower, float upper) noexcept {
		if (!std::isfinite(levelDb) || !std::isfinite(lower) || !std::isfinite(upper) || lower > upper)
			return stockValue;

		const float normalized = std::clamp((levelDb - kWindowLowDb) / (kWindowHighDb - kWindowLowDb), 0.0f, 1.0f);
		return lower + normalized * (upper - lower);
	}

	inline float ClampMeterLineToBand(float value, float lower, float upper) noexcept {
		if (!std::isfinite(value) || !std::isfinite(lower) || !std::isfinite(upper) || lower > upper)
			return value;

		return std::clamp(value, lower, upper);
	}

	// The game boots the input at 0.17 when no calibration is stored.
	inline constexpr float kDefaultStartingGain = 0.17f;

	// A stored gain pinned at either clamp is a failed calibration, not a starting point.
	inline float StartingGain(float storedGain) noexcept {
		if (!std::isfinite(storedGain) || storedGain <= kMinimumGain || storedGain >= kMaximumGain)
			return kDefaultStartingGain;
		return storedGain;
	}

	struct MuteWindow {
		unsigned settleStartTick = 0;
		unsigned fallingStoppedTick = 0;
		unsigned collectionStartTick = 0;
		std::size_t sampleCount = 0;
		float previousLevelDb = 0.0f;
		bool started = false;
		bool hasPreviousLevel = false;
		bool fallingStopped = false;
		bool collecting = false;
		bool ready = false;
	};

	enum class MuteSampleResult {
		Ignored,
		Restarted,
		Settling,
		Collecting,
		Ready,
	};

	inline bool MuteLevelStoppedFalling(float previousDb, float currentDb) noexcept {
		return std::isfinite(previousDb) && std::isfinite(currentDb)
			&& currentDb >= previousDb - kMuteFallToleranceDb;
	}

	inline bool MuteSettleComplete(unsigned settleMilliseconds,
		unsigned fallingStoppedMilliseconds) noexcept {
		return settleMilliseconds >= kMuteSettleMilliseconds
			|| fallingStoppedMilliseconds >= kMuteFallStopMilliseconds;
	}

	inline void RestartMuteWindow(MuteWindow& window, float levelDb, unsigned now) noexcept {
		window = {};
		window.started = true;
		window.hasPreviousLevel = true;
		window.settleStartTick = now;
		window.previousLevelDb = levelDb;
	}

	inline MuteSampleResult AdvanceMuteWindow(MuteWindow& window, float levelDb,
		unsigned now) noexcept {
		if (!std::isfinite(levelDb))
			return MuteSampleResult::Ignored;

		if (levelDb > kMuteCeilingDb) {
			RestartMuteWindow(window, levelDb, now);
			return MuteSampleResult::Restarted;
		}

		if (window.ready)
			return MuteSampleResult::Ready;
		if (!window.started)
			RestartMuteWindow(window, levelDb, now);

		if (window.hasPreviousLevel) {
			if (MuteLevelStoppedFalling(window.previousLevelDb, levelDb)) {
				if (!window.fallingStopped) {
					window.fallingStopped = true;
					window.fallingStoppedTick = now;
				}
			}
			else {
				window.fallingStopped = false;
			}
		}
		window.previousLevelDb = levelDb;
		window.hasPreviousLevel = true;

		const unsigned settledFor = now - window.settleStartTick;
		const unsigned stoppedFor = window.fallingStopped ? now - window.fallingStoppedTick : 0;
		if (!window.collecting && !MuteSettleComplete(settledFor, stoppedFor))
			return MuteSampleResult::Settling;

		if (!window.collecting) {
			window.collecting = true;
			window.collectionStartTick = now;
			window.sampleCount = 0;
		}
		++window.sampleCount;
		if (now - window.collectionStartTick >= kMuteWindowMilliseconds) {
			if (window.sampleCount < kMuteMinimumSamples) {
				RestartMuteWindow(window, levelDb, now);
				return MuteSampleResult::Restarted;
			}
			window.ready = true;
			return MuteSampleResult::Ready;
		}
		return MuteSampleResult::Collecting;
	}

	inline bool MuteStepMayFinish(bool windowReady, unsigned stepMilliseconds) noexcept {
		return windowReady || stepMilliseconds >= kMuteStepTimeoutMilliseconds;
	}

	inline float MuteStepPercent(bool collecting, bool windowReady,
		unsigned windowMilliseconds, unsigned stepMilliseconds) noexcept {
		if (MuteStepMayFinish(windowReady, stepMilliseconds))
			return 100.0f;
		const float settleProgress = static_cast<float>((std::min)(stepMilliseconds,
			kMuteSettleMilliseconds)) / static_cast<float>(kMuteSettleMilliseconds) * 50.0f;
		const float windowProgress = collecting
			? 50.0f + static_cast<float>((std::min)(windowMilliseconds, kMuteWindowMilliseconds))
				/ static_cast<float>(kMuteWindowMilliseconds) * 50.0f
			: 0.0f;
		return std::clamp((std::max)(settleProgress, windowProgress), 0.0f, 99.0f);
	}

	inline void AcceptOffsetNotification(std::atomic<int>& requested, int applied, int incoming) noexcept {
		requested.compare_exchange_strong(applied, incoming, std::memory_order_acq_rel);
	}

	inline constexpr std::uint32_t kFloorApplyPlayerCount = 2;

	inline void MarkFloorApplyPending(std::atomic<std::uint32_t>& pending,
		std::uint32_t player) noexcept {
		if (player < kFloorApplyPlayerCount)
			pending.fetch_or(1u << player, std::memory_order_release);
	}

	inline bool TakeFloorApplyPending(std::atomic<std::uint32_t>& pending,
		std::uint32_t player) noexcept {
		if (player >= kFloorApplyPlayerCount)
			return false;
		const auto bit = 1u << player;
		return (pending.fetch_and(~bit, std::memory_order_acq_rel) & bit) != 0;
	}

	inline int ClampFloorOffset(int offsetDb) noexcept {
		return std::clamp(offsetDb, kMinimumFloorOffsetDb, kMaximumFloorOffsetDb);
	}

	inline float FloorWithOffset(float medianDb, int offsetDb, float jitterDb = 0.0f) noexcept {
		if (!std::isfinite(medianDb))
			return medianDb;
		return (std::max)(medianDb + 3.0f,
			medianDb + jitterDb + static_cast<float>(ClampFloorOffset(offsetDb)));
	}

	// Above this jitter the noise is jumpy and the floor comes from P99, not the median.
	inline constexpr float kJumpyNoiseJitterDb = 3.0f;

	enum class FloorRule {
		Steady,
		JumpyP99,
	};

	inline FloorRule FloorRuleFor(float jitterDb) noexcept {
		return std::isfinite(jitterDb) && jitterDb > kJumpyNoiseJitterDb
			? FloorRule::JumpyP99 : FloorRule::Steady;
	}

	inline const char* FloorRuleName(FloorRule rule) noexcept {
		return rule == FloorRule::JumpyP99 ? "P99, at most P95 + 2 dB (jumpy noise)" : "max(P95, P99) + 1 dB (steady noise)";
	}

	// A jumpy floor never sits more than this above P95: a few spikes must not raise the gate far.
	inline constexpr float kJumpyFloorAboveP95Db = 2.0f;

	// Steady noise gets 1 dB above P95 or P99; jumpy noise keeps its capped P99 rule.
	inline float FloorFromReadings(float medianDb, float jitterDb, float p99Db, int offsetDb,
		FloorRule* rule = nullptr) noexcept {
		const FloorRule chosen = FloorRuleFor(jitterDb);
		if (rule)
			*rule = chosen;
		if (chosen == FloorRule::JumpyP99 && std::isfinite(p99Db) && std::isfinite(medianDb))
			return (std::min)(p99Db, medianDb + jitterDb + kJumpyFloorAboveP95Db)
				+ static_cast<float>(ClampFloorOffset(offsetDb));
		if (!std::isfinite(medianDb) || !std::isfinite(jitterDb))
			return medianDb;
		const float p95Db = medianDb + jitterDb;
		return (std::max)(p95Db, std::isfinite(p99Db) ? p99Db : p95Db) + 1.0f
			+ static_cast<float>(ClampFloorOffset(offsetDb));
	}

	struct FloorMeasurement {
		float medianDb;
		float p95Db;
		float jitterDb;
		float p99Db;
	};

	template <std::size_t Size>
	inline FloorMeasurement MeasureFloor(const std::array<float, Size>& samples,
		std::size_t count) noexcept {
		count = (std::min)(count, Size);
		if (count == 0)
			return { 0.0f, 0.0f, 0.0f, 0.0f };
		auto sorted = samples;
		std::sort(sorted.begin(), sorted.begin() + count);
		const std::size_t middle = count / 2;
		const float median = count % 2 ? sorted[middle]
			: sorted[middle - 1] * 0.5f + sorted[middle] * 0.5f;
		const std::size_t p95 = (count * 95 + 99) / 100 - 1;
		const std::size_t p99 = (count * 99 + 99) / 100 - 1;
		return { median, sorted[p95], (std::max)(0.0f, sorted[p95] - median), sorted[p99] };
	}

	// The meter shows what the hold counts, smoothed: an exponential average in dB.
	inline constexpr float kMeterIntegrationSeconds = 0.35f;
	inline constexpr float kSignalPeakHoldSeconds = 1.5f;
	inline constexpr float kSignalPeakFallDbPerSecond = 10.0f;
	inline constexpr float kNoiseDisplayFallDbPerSecond = 3.0f;
	inline constexpr float kMeterFloorDb = -96.0f;
	inline constexpr float kNoiseSampleSeconds = 0.1f;
	inline constexpr std::size_t kNoiseSampleCount = 64;
	inline constexpr std::size_t kNoiseMinimumSamples = 8;
	// Until a noise estimate exists, anything under this is treated as quiet.
	inline constexpr float kNoiseBootstrapCeilingDb = -45.0f;
	// A reading this far above the noise top is a ringing note.
	inline constexpr float kNoteRiseDb = 8.0f;

	// A non-finite state starts from the input; the average then moves 1 - exp(-dt / window) of the way.
	inline float IntegrateLevel(float integratedDb, float inputDb, float seconds) noexcept {
		if (!std::isfinite(inputDb))
			inputDb = kMeterFloorDb;
		if (!std::isfinite(integratedDb))
			return inputDb;
		const float step = 1.0f - std::exp(-FrameDelta(seconds) / kMeterIntegrationSeconds);
		return integratedDb + (inputDb - integratedDb) * step;
	}

	struct SignalPeak {
		float db = kMeterFloorDb;
		float holdRemainingSeconds = 0.0f;
	};

	// The mark jumps up with the integrated level, holds, then falls at a fixed rate.
	inline SignalPeak AdvanceSignalPeak(SignalPeak peak, float integratedDb, float seconds,
		float fallDbPerSecond = kSignalPeakFallDbPerSecond) noexcept {
		if (!std::isfinite(integratedDb))
			integratedDb = kMeterFloorDb;
		float remaining = FrameDelta(seconds);
		if (integratedDb >= peak.db) {
			peak.db = integratedDb;
			peak.holdRemainingSeconds = kSignalPeakHoldSeconds;
			return peak;
		}
		const float held = (std::min)(remaining, peak.holdRemainingSeconds);
		peak.holdRemainingSeconds -= held;
		remaining -= held;
		peak.db = (std::max)(integratedDb, peak.db - fallDbPerSecond * remaining);
		return peak;
	}

	struct NoisePeak {
		std::array<float, kNoiseSampleCount> samples{};
		std::size_t count = 0;
		std::size_t next = 0;
		float sinceSampleSeconds = 0.0f;
		float topDb = kMeterFloorDb;
		bool ready = false;
	};

	inline bool IsNoteRinging(const NoisePeak& noise, float integratedDb) noexcept {
		if (!std::isfinite(integratedDb))
			return false;
		return noise.ready ? integratedDb > noise.topDb + kNoteRiseDb
			: integratedDb > kNoiseBootstrapCeilingDb;
	}

	// Only quiet readings are sampled; while a note rings the mark is held as it was.
	inline NoisePeak AdvanceNoisePeak(NoisePeak noise, float integratedDb, float seconds) noexcept {
		if (IsNoteRinging(noise, integratedDb) || !std::isfinite(integratedDb))
			return noise;
		noise.sinceSampleSeconds += FrameDelta(seconds);
		if (noise.sinceSampleSeconds < kNoiseSampleSeconds)
			return noise;
		noise.sinceSampleSeconds = 0.0f;
		noise.samples[noise.next] = integratedDb;
		noise.next = (noise.next + 1) % kNoiseSampleCount;
		noise.count = (std::min)(noise.count + 1, kNoiseSampleCount);
		if (noise.count >= kNoiseMinimumSamples) {
			noise.topDb = MeasureFloor(noise.samples, noise.count).p95Db;
			noise.ready = true;
		}
		return noise;
	}

}

namespace InputLabelPolicy {
	inline constexpr std::size_t kInputCount = 10;
	// The input trim tap maps these unique table values to the two guitar players.
	inline constexpr std::uint32_t kPlayerOneMode = 0;
	inline constexpr std::uint32_t kPlayerTwoMode = 2;

	struct RegistryEntry {
		int id = -1;
		std::string_view name;
		bool active = false;
	};

	struct PlayerInput {
		int id = -1;
		std::string_view name;
		bool available = false;
	};

	struct PlayerInputs {
		PlayerInput playerOne;
		PlayerInput playerTwo;
	};

	inline PlayerInput FindPlayerInput(std::uint32_t mode,
		const std::array<std::uint32_t, kInputCount>& modes,
		const std::array<RegistryEntry, kInputCount>& entries) noexcept {
		const int id = CalibrationPolicy::SelectedInputId(mode, modes);
		if (id < 0)
			return {};

		const RegistryEntry* match = nullptr;
		for (const auto& entry : entries) {
			if (!entry.active || entry.id != id)
				continue;

			if (match)
				return {};
			match = &entry;
		}

		if (!match || match->name.empty())
			return {};
		return { match->id, match->name, true };
	}

	inline PlayerInputs SelectPlayerInputs(
		const std::array<std::uint32_t, kInputCount>& modes,
		const std::array<RegistryEntry, kInputCount>& entries) noexcept {
		return {
			FindPlayerInput(kPlayerOneMode, modes, entries),
			FindPlayerInput(kPlayerTwoMode, modes, entries),
		};
	}

	inline std::string Label(const PlayerInput& input, bool rsAsioLoaded,
		std::string_view asioDriverName) {
		if (!input.available || input.name.empty())
			return {};

		if (input.name.starts_with("{ASIO")) {
			if (!rsAsioLoaded)
				return {};
			if (asioDriverName.empty())
				return "ASIO input";
			return std::string(asioDriverName) + "  ASIO";
		}

		return std::string(input.name) + "  WASAPI";
	}
}
