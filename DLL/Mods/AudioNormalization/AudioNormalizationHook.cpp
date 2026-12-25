#include "../../stdafx.h"
#include "AudioNormalizationHook.hpp"
#include "LoudnessMeter.hpp"
#include "../../MemUtil.hpp"
#include "../../Offsets.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mmreg.h>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace {
	constexpr AkUInt32 kAudiokineticCompanyId = 0;
	constexpr AkUInt32 kVorbisCodecId = 4;
	constexpr int kDecoderOutputVtableSlot = 10;
	constexpr uint32_t kPreviewMaxLockBlocks = 500;  // 500 x 20 ms = 10.0 s cap (stored as 500 on disk when locked)
	constexpr uint32_t kPreviewMinLockBlocks = 100;  // 2.0 s floor for very short custom previews
	constexpr uint32_t kPreviewMinSaveBlocks = 25;   // 0.5 s minimum listen before saving initial progress
	constexpr double kPreviewHoldOffSeconds = 0.18;  // Wait 180 ms for the previous preview's fade-out tail to clear

	// Layout of Wwise's Vorbis decoder output block.
	struct DecoderOutput {
		int16_t* samples;
		uint32_t channelMask;
		uint32_t unknown08;
		uint16_t maxFrameCount;
		uint16_t frameCount;
		uint32_t unknown10;
		uint32_t unknown14;
		uint32_t positionStart;
		uint32_t unknown1C;
		uint32_t totalFrames;
		uint32_t sampleRate;
	};
	static_assert(offsetof(DecoderOutput, frameCount) == 0x0E);
	static_assert(offsetof(DecoderOutput, positionStart) == 0x18);
	static_assert(offsetof(DecoderOutput, sampleRate) == 0x24);

	using DecoderOutputFunction = void(__fastcall*)(void* decoder, void* unusedEdx, DecoderOutput* output);
	using OutputCallback = int(__cdecl*)(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData);

	constexpr unsigned char kOutputCallbackPrologue[] = {
		0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15
	};

	constexpr unsigned char kOutputCallbackSignature[] = {
		0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15, 0x00, 0x00, 0x00, 0x00,
		0x8B, 0x86, 0xAC, 0x00, 0x00, 0x00,
		0x80, 0x7C, 0xC6, 0x2C, 0x00, 0x74, 0x00,
		0x8B, 0x44, 0xC6, 0x28, 0x85, 0xC0, 0x74, 0x00,
		0x8B, 0x4D, 0x0C, 0x85, 0xC9, 0x74, 0x00,
		0x0F, 0xB7, 0x96, 0xC6, 0x00, 0x00, 0x00,
		0x0F, 0xAF, 0x15,
	};
	constexpr char kOutputCallbackMask[] = "xxxxxxxxxxxxxx????xxxxxxxxxxxx?xxxxxxx?xxxxxx?xxxxxxxxxx";
	static_assert(sizeof(kOutputCallbackMask) - 1 == sizeof(kOutputCallbackSignature));

	constexpr uintptr_t kRingFormat = 0xBA; // WAVEFORMATEXTENSIBLE inside Wwise's output ring
	constexpr uint16_t kWaveFormatPcm = 1;
	constexpr uint16_t kWaveFormatFloat = 3;
	constexpr uint16_t kWaveFormatExtensible = 0xFFFE;

	enum class OutputSampleFormat {
		Float32,
		Int16,
		Int32
	};

	enum StatusFlag : int {
		kCodecHookInstalled = 1 << 0,
		kFactoryHooked = 1 << 1,
		kFactoryHookFailed = 1 << 2,
		kDecoderHooked = 1 << 3,
		kDecoderHookFailed = 1 << 4,
		kAudioFaulted = 1 << 5,
		kOutputHookInstalled = 1 << 6,
		kOutputHookFailed = 1 << 7,
		kOutputFormatUnsupported = 1 << 8,
		kOutputFaulted = 1 << 9,
		kPostEventHookInstalled = 1 << 10,
		kPostEventHookFailed = 1 << 11,
	};

	tRegisterCodec originalRegisterCodec = nullptr;
	AkCreateFileSourceCallback* originalFileFactory = nullptr;
	DecoderOutputFunction originalDecoderOutput = nullptr;
	OutputCallback originalOutputCallback = nullptr;
	tPostEvent_Char originalPostEventChar = nullptr;

	std::mutex previewCallbackMutex;
	AudioNorm::AudioHook::PreviewEventCallback previewEventCallback;

	std::atomic<bool> factoryHookAttempted = false;
	std::atomic<bool> decoderHookAttempted = false;
	std::atomic<bool> audioFaulted = false;
	std::atomic<bool> outputFaulted = false;
	std::atomic<bool> unsupportedFormatReported = false;
	std::atomic<int> pendingStatus = 0;

	// MainThread -> Audio threads parameters.
	std::atomic<int> activeMode = static_cast<int>(AudioNorm::AudioHook::Mode::Bypass);
	std::atomic<float> songTargetGainDb = 0.0f;
	std::atomic<uint32_t> snapRequestCounter = 0;
	std::atomic<uint32_t> requestedGeneration = 1;

	std::atomic<float> previewTargetLufs = -28.0f;
	std::atomic<float> previewMaxBoostDb = 12.0f;
	std::atomic<float> previewMaxCutDb = 18.0f;

	// Wwise render thread -> MainThread song telemetry.
	std::atomic<uint32_t> publishedDecGeneration = 0;
	std::atomic<uint32_t> publishedBlocks = 0;
	std::atomic<uint32_t> publishedVisitedSlices = 0;
	std::atomic<float> publishedAnchoredLufs = -70.0f;
	std::atomic<float> publishedIntegratedLufs = -70.0f;
	std::atomic<float> publishedClimaxLufs = -70.0f;
	std::atomic<float> publishedShortTermLufs = -70.0f;
	std::atomic<uint32_t> publishedScaledDecBlocks = 0;
	std::atomic<float> publishedScaledDecOneSecLufs = -70.0f;
	std::atomic<float> liveSongAppliedGainDb = 0.0f;
	std::atomic<float> liveSongLimiterGrDb = 0.0f;

	// Device output thread -> MainThread song telemetry.
	std::atomic<uint32_t> publishedOutGeneration = 0;
	std::atomic<uint32_t> publishedOutBlocks = 0;
	std::atomic<float> publishedOutOneSecLufs = -70.0f;

	// Live UI visualizer telemetry (updated at audio callback rate).
	std::atomic<float> liveUiOrigLufs = -60.0f;
	std::atomic<float> liveUiNormLufs = -60.0f;
	std::atomic<float> liveUiGainDb = 0.0f;
	std::atomic<float> liveUiLimiterGrDb = 0.0f;
	std::atomic<bool> liveUiActive = false;

	// Game/MainThread -> Output thread preview plan handoff.
	std::atomic<uint32_t> previewPlanGen = 1;
	std::atomic<uint64_t> lastPreviewStartMs = 0;
	std::atomic<uint64_t> lastPreviewDecodeMs = 0;
	std::atomic<uint32_t> detectedPreviewLockBlocks = kPreviewMaxLockBlocks;
	std::atomic<float> planInitialGainDb = -6.0f;
	std::atomic<bool> planLocked = false;
	std::atomic<bool> planHasPrior = false;
	std::atomic<float> planPriorLufs = -28.0f;
	std::atomic<uint32_t> planPriorBlocks = 0;
	std::atomic<float> lockedPreviewGainDb = 0.0f;

	// Output thread -> MainThread preview progress telemetry.
	std::atomic<uint32_t> publishedPreviewGen = 0;
	std::atomic<uint32_t> publishedPreviewBestBlocks = 0;
	std::atomic<uint32_t> publishedPreviewTargetBlocks = kPreviewMaxLockBlocks;
	std::atomic<uint32_t> publishedPreviewSessionBlocks = 0;
	std::atomic<float> publishedPreviewLufs = -70.0f;
	std::atomic<float> publishedPreviewGainDb = 0.0f;
	std::atomic<bool> publishedPreviewLocked = false;
	std::atomic<bool> publishedPreviewHasProgress = false;

	// Owned exclusively by Wwise's render thread.
	AudioNorm::LoudnessMeter songMeter;
	AudioNorm::RollingOneSecMeter scaledDecMeter;
	uint32_t activeDecGeneration = 0;
	uint32_t lastSnapHandled = 0;
	double songSmoothedGainLinear = 1.0;

	void* decLastPreviewDecoder = nullptr;
	void* decPreviousPlanDecoder = nullptr;
	uint32_t decObservedPlanGen = 0;
	uint64_t decPlanStartedMs = 0;
	bool decDurationCaptured = false;

	// Owned exclusively by the audio device output thread.
	AudioNorm::RollingOneSecMeter outputMeter;
	AudioNorm::FastPreviewMeter previewFastMeter;
	AudioNorm::LiveMomentaryMeter liveOutputMeter;
	uint32_t activeOutGeneration = 0;
	uint32_t activePreviewOutGen = 0;
	bool previewLocked = false;
	bool previewHasPrior = false;
	double previewPriorLufs = -28.0;
	uint32_t previewPriorBlocks = 0;
	double previewHoldOffSec = 0.0;
	double previewGainDb = 0.0;
	double previewSmoothedLinear = 1.0;
	float previewSmoothedLimiterGrDb = 0.0f;

	bool IsStereoMusicBlock(const DecoderOutput* output) {
		return output != nullptr
		&& output->samples != nullptr
		&& output->channelMask == AK_SPEAKER_SETUP_STEREO
		&& output->frameCount > 0
		&& output->frameCount <= output->maxFrameCount
		&& output->sampleRate > 0;
	}

	void ApplyGainToSongBlock(int16_t* samples, uint32_t frameCount, uint32_t sampleRate, double targetLinear, bool snap) {
		if (snap) {
			songSmoothedGainLinear = targetLinear;
		}

		const bool atUnity = std::abs(targetLinear - 1.0) < 0.001 && std::abs(songSmoothedGainLinear - 1.0) < 0.001;
		if (atUnity) {
			songSmoothedGainLinear = 1.0;
			liveSongAppliedGainDb.store(0.0f, std::memory_order_relaxed);
			liveSongLimiterGrDb.store(0.0f, std::memory_order_relaxed);
			return;
		}

		const double alpha = 1.0 - std::exp(-1.0 / (0.06 * static_cast<double>(sampleRate)));
		constexpr double kInvInt16 = 1.0 / 32768.0;
		double minLimitRatio = 1.0;

		for (uint32_t i = 0; i < frameCount; ++i) {
			songSmoothedGainLinear += (targetLinear - songSmoothedGainLinear) * alpha;

			const double preL = static_cast<double>(samples[i * 2]) * kInvInt16 * songSmoothedGainLinear;
			const double preR = static_cast<double>(samples[i * 2 + 1]) * kInvInt16 * songSmoothedGainLinear;
			const double left = AudioNorm::SoftLimitSample(preL);
			const double right = AudioNorm::SoftLimitSample(preR);

			const double absPreL = std::abs(preL);
			const double absPreR = std::abs(preR);
			if (absPreL > 0.89125) minLimitRatio = std::min(minLimitRatio, std::abs(left) / absPreL);
			if (absPreR > 0.89125) minLimitRatio = std::min(minLimitRatio, std::abs(right) / absPreR);

			const int outL = std::clamp(static_cast<int>(std::lround(left * 32767.0)), -32768, 32767);
			const int outR = std::clamp(static_cast<int>(std::lround(right * 32767.0)), -32768, 32767);
			samples[i * 2] = static_cast<int16_t>(outL);
			samples[i * 2 + 1] = static_cast<int16_t>(outR);
		}

		const float appliedDb = (songSmoothedGainLinear > 1e-6)
		? static_cast<float>(20.0 * std::log10(songSmoothedGainLinear))
		: -60.0f;
		const float grDb = (minLimitRatio < 0.999)
		? static_cast<float>(-20.0 * std::log10(std::max(minLimitRatio, 1e-4)))
		: 0.0f;

		liveSongAppliedGainDb.store(appliedDb, std::memory_order_relaxed);
		liveSongLimiterGrDb.store(grDb, std::memory_order_relaxed);
	}

	void ProcessSongBlock(DecoderOutput* output) {
		const uint32_t reqGen = requestedGeneration.load(std::memory_order_acquire);
		if (activeDecGeneration != reqGen) {
			songMeter.Reset(output->sampleRate);
			scaledDecMeter.Reset(output->sampleRate);
			activeDecGeneration = reqGen;
			publishedBlocks.store(0, std::memory_order_relaxed);
			publishedVisitedSlices.store(0, std::memory_order_relaxed);
			publishedAnchoredLufs.store(-70.0f, std::memory_order_relaxed);
			publishedIntegratedLufs.store(-70.0f, std::memory_order_relaxed);
			publishedClimaxLufs.store(-70.0f, std::memory_order_relaxed);
			publishedShortTermLufs.store(-70.0f, std::memory_order_relaxed);
			publishedScaledDecBlocks.store(0, std::memory_order_relaxed);
			publishedScaledDecOneSecLufs.store(-70.0f, std::memory_order_relaxed);
			publishedDecGeneration.store(activeDecGeneration, std::memory_order_release);
		}

		if (songMeter.FeedStereoInt16(output->samples, output->frameCount, output->sampleRate,
			output->positionStart, output->totalFrames)) {
			publishedAnchoredLufs.store(songMeter.AnchoredLufs(), std::memory_order_relaxed);
			publishedIntegratedLufs.store(songMeter.IntegratedLufs(), std::memory_order_relaxed);
			publishedClimaxLufs.store(songMeter.ClimaxLufs(), std::memory_order_relaxed);
			publishedShortTermLufs.store(songMeter.ShortTermLufs(), std::memory_order_relaxed);
			publishedBlocks.store(songMeter.GatedBlockCount(), std::memory_order_relaxed);
			publishedVisitedSlices.store(songMeter.VisitedSliceCount(), std::memory_order_relaxed);
			publishedDecGeneration.store(activeDecGeneration, std::memory_order_release);
		}

		const uint32_t snapCounter = snapRequestCounter.load(std::memory_order_acquire);
		const bool snap = (snapCounter != lastSnapHandled);
		if (snap) {
			lastSnapHandled = snapCounter;
		}

		const double targetLinear = AudioNorm::DbToLinear(static_cast<double>(songTargetGainDb.load(std::memory_order_relaxed)));
		ApplyGainToSongBlock(output->samples, output->frameCount, output->sampleRate, targetLinear, snap);

		constexpr double kInvInt16 = 1.0 / 32768.0;
		bool windowUpdated = false;
		for (uint32_t i = 0; i < output->frameCount; ++i) {
			const double l = static_cast<double>(output->samples[i * 2]) * kInvInt16;
			const double r = static_cast<double>(output->samples[i * 2 + 1]) * kInvInt16;
			if (scaledDecMeter.FeedFrame(l, r, output->sampleRate)) {
				windowUpdated = true;
			}
		}

		if (windowUpdated && scaledDecMeter.Ready()) {
			publishedScaledDecOneSecLufs.store(scaledDecMeter.WindowLufs(), std::memory_order_relaxed);
			publishedScaledDecBlocks.store(scaledDecMeter.TotalBlocks(), std::memory_order_relaxed);
			publishedDecGeneration.store(activeDecGeneration, std::memory_order_release);
		}
	}

	void ProcessDecoderBlock(void* decoder, DecoderOutput* output) {
		if (!IsStereoMusicBlock(output))
			return;

		const auto mode = static_cast<AudioNorm::AudioHook::Mode>(activeMode.load(std::memory_order_acquire));
		if (mode == AudioNorm::AudioHook::Mode::Bypass) {
			songSmoothedGainLinear = 1.0;
			liveSongAppliedGainDb.store(0.0f, std::memory_order_relaxed);
			liveSongLimiterGrDb.store(0.0f, std::memory_order_relaxed);
			return;
		}

		if (mode == AudioNorm::AudioHook::Mode::Song) {
			ProcessSongBlock(output);
			return;
		}

		if (mode == AudioNorm::AudioHook::Mode::Preview) {
			const uint64_t nowMs = GetTickCount64();
			lastPreviewDecodeMs.store(nowMs, std::memory_order_relaxed);

			const uint32_t curPlanGen = previewPlanGen.load(std::memory_order_acquire);
			if (curPlanGen != decObservedPlanGen) {
				decPreviousPlanDecoder = decLastPreviewDecoder;
				decObservedPlanGen = curPlanGen;
				decPlanStartedMs = nowMs;
				decDurationCaptured = false;
			}
			decLastPreviewDecoder = decoder;

			const bool isOldDecoder = (decoder == decPreviousPlanDecoder) && ((nowMs - decPlanStartedMs) < 350);
			if (!decDurationCaptured && !isOldDecoder && output->sampleRate > 0) {
				const uint32_t minValidFrames = output->sampleRate * 2;
				const uint32_t maxValidFrames = output->sampleRate * 120;
				if (output->totalFrames >= minValidFrames && output->totalFrames <= maxValidFrames) {
					const double durationSec = static_cast<double>(output->totalFrames) / static_cast<double>(output->sampleRate);
					const uint32_t computedLock = std::clamp(
						static_cast<uint32_t>(std::lround(durationSec * 0.65 * 50.0)),
						kPreviewMinLockBlocks,
						kPreviewMaxLockBlocks);
					detectedPreviewLockBlocks.store(computedLock, std::memory_order_relaxed);
					decDurationCaptured = true;
				}
			}
		}
	}

	void ProcessDecoderBlockSafely(void* decoder, DecoderOutput* output) {
		__try {
			ProcessDecoderBlock(decoder, output);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			audioFaulted.store(true);
			pendingStatus.fetch_or(kAudioFaulted);
		}
	}

	void __fastcall DecoderOutputHook(void* decoder, void* unusedEdx, DecoderOutput* output) {
		originalDecoderOutput(decoder, unusedEdx, output);

		if (!audioFaulted.load(std::memory_order_relaxed)) {
			ProcessDecoderBlockSafely(decoder, output);
		}
	}

	AkPlayingID __cdecl PostEventCharHook(const char* in_pszEventName, AkGameObjectID in_gameObjectID,
		AkUInt32 in_uFlags, AkCallbackFunc in_pfnCallback, void* in_pCookie,
		AkUInt32 in_cExternals, AkExternalSourceInfo* in_pExternalSources, AkPlayingID in_PlayingID) {
		if (in_pszEventName != nullptr) {
			const std::string_view eventName(in_pszEventName);
			constexpr std::string_view kPrefix = "Play_";
			constexpr std::string_view kSuffix = "_Preview";

			if (eventName.size() > kPrefix.size() + kSuffix.size()
				&& eventName.starts_with(kPrefix)
				&& eventName.ends_with(kSuffix)) {
				const std::string rawKey(
					eventName.substr(kPrefix.size(), eventName.size() - kPrefix.size() - kSuffix.size()));

				AudioNorm::AudioHook::PreviewEventCallback cb;
				{
					std::lock_guard lock(previewCallbackMutex);
					cb = previewEventCallback;
				}

				if (cb) {
					cb(rawKey);
				}
			}
		}

		return originalPostEventChar(in_pszEventName, in_gameObjectID, in_uFlags, in_pfnCallback,
			in_pCookie, in_cExternals, in_pExternalSources, in_PlayingID);
	}
	static_assert(std::is_same_v<decltype(&PostEventCharHook), tPostEvent_Char>);

	std::optional<OutputSampleFormat> ReadSampleFormat(uintptr_t ring, uint16_t& channels, uint32_t& sampleRate) {
		const auto* format = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(ring + kRingFormat);
		channels = format->Format.nChannels;
		sampleRate = format->Format.nSamplesPerSec;

		uint16_t tag = format->Format.wFormatTag;
		if (tag == kWaveFormatExtensible) {
			tag = static_cast<uint16_t>(format->SubFormat.Data1);
		}

		const uint16_t bits = format->Format.wBitsPerSample;
		if (tag == kWaveFormatFloat && bits == 32) return OutputSampleFormat::Float32;
		if (tag == kWaveFormatPcm && bits == 16) return OutputSampleFormat::Int16;
		if (tag == kWaveFormatPcm && bits == 32) return OutputSampleFormat::Int32;
		return std::nullopt;
	}

	template <typename Meter>
	bool FeedOutputSamples(Meter& meter, const void* output, unsigned long frameCount,
		OutputSampleFormat format, uint16_t channels, uint32_t sampleRate) {
		bool updated = false;
		const size_t stride = channels;
		const size_t rightIndex = (channels >= 2) ? 1 : 0;

		if (format == OutputSampleFormat::Float32) {
			const auto* data = static_cast<const float*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				double l = static_cast<double>(data[i * stride]);
				double r = static_cast<double>(data[i * stride + rightIndex]);
				if (!std::isfinite(l)) l = 0.0;
				if (!std::isfinite(r)) r = 0.0;
				if (meter.FeedFrame(l, r, sampleRate)) updated = true;
			}
		}
		else if (format == OutputSampleFormat::Int16) {
			constexpr double kInv16 = 1.0 / 32768.0;
			const auto* data = static_cast<const int16_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				const double l = static_cast<double>(data[i * stride]) * kInv16;
				const double r = static_cast<double>(data[i * stride + rightIndex]) * kInv16;
				if (meter.FeedFrame(l, r, sampleRate)) updated = true;
			}
		}
		else {
			constexpr double kInv32 = 1.0 / 2147483648.0;
			const auto* data = static_cast<const int32_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				const double l = static_cast<double>(data[i * stride]) * kInv32;
				const double r = static_cast<double>(data[i * stride + rightIndex]) * kInv32;
				if (meter.FeedFrame(l, r, sampleRate)) updated = true;
			}
		}

		return updated;
	}

	float FeedLiveMomentary(const void* output, unsigned long frameCount,
		OutputSampleFormat format, uint16_t channels, uint32_t sampleRate) {
		liveOutputMeter.BeginBuffer(sampleRate);
		const size_t stride = channels;
		const size_t rightIndex = (channels >= 2) ? 1 : 0;

		if (format == OutputSampleFormat::Float32) {
			const auto* data = static_cast<const float*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				double l = static_cast<double>(data[i * stride]);
				double r = static_cast<double>(data[i * stride + rightIndex]);
				if (!std::isfinite(l)) l = 0.0;
				if (!std::isfinite(r)) r = 0.0;
				liveOutputMeter.FeedSample(l, r);
			}
		}
		else if (format == OutputSampleFormat::Int16) {
			constexpr double kInv16 = 1.0 / 32768.0;
			const auto* data = static_cast<const int16_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				const double l = static_cast<double>(data[i * stride]) * kInv16;
				const double r = static_cast<double>(data[i * stride + rightIndex]) * kInv16;
				liveOutputMeter.FeedSample(l, r);
			}
		}
		else {
			constexpr double kInv32 = 1.0 / 2147483648.0;
			const auto* data = static_cast<const int32_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				const double l = static_cast<double>(data[i * stride]) * kInv32;
				const double r = static_cast<double>(data[i * stride + rightIndex]) * kInv32;
				liveOutputMeter.FeedSample(l, r);
			}
		}

		return liveOutputMeter.EndBuffer(sampleRate);
	}

	float ApplyPreviewGainToOutput(void* output, unsigned long frameCount,
		OutputSampleFormat format, uint16_t channels, uint32_t sampleRate, double targetLinear) {
		const bool atUnity = std::abs(targetLinear - 1.0) < 0.001 && std::abs(previewSmoothedLinear - 1.0) < 0.001;
		if (atUnity) {
			previewSmoothedLinear = 1.0;
			return 0.0f;
		}

		const double alpha = 1.0 - std::exp(-1.0 / (0.015 * static_cast<double>(sampleRate)));
		const size_t stride = channels;
		double minLimitRatio = 1.0;

		if (format == OutputSampleFormat::Float32) {
			auto* data = static_cast<float*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				previewSmoothedLinear += (targetLinear - previewSmoothedLinear) * alpha;
				for (size_t ch = 0; ch < stride; ++ch) {
					double s = static_cast<double>(data[i * stride + ch]);
					if (!std::isfinite(s)) s = 0.0;
					const double pre = s * previewSmoothedLinear;
					const double post = AudioNorm::SoftLimitSample(pre);
					const double absPre = std::abs(pre);
					if (absPre > 0.89125) minLimitRatio = std::min(minLimitRatio, std::abs(post) / absPre);
					data[i * stride + ch] = static_cast<float>(post);
				}
			}
		}
		else if (format == OutputSampleFormat::Int16) {
			constexpr double kInv16 = 1.0 / 32768.0;
			auto* data = static_cast<int16_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				previewSmoothedLinear += (targetLinear - previewSmoothedLinear) * alpha;
				for (size_t ch = 0; ch < stride; ++ch) {
					const double pre = static_cast<double>(data[i * stride + ch]) * kInv16 * previewSmoothedLinear;
					const double post = AudioNorm::SoftLimitSample(pre);
					const double absPre = std::abs(pre);
					if (absPre > 0.89125) minLimitRatio = std::min(minLimitRatio, std::abs(post) / absPre);
					const int out = std::clamp(static_cast<int>(std::lround(post * 32767.0)), -32768, 32767);
					data[i * stride + ch] = static_cast<int16_t>(out);
				}
			}
		}
		else {
			constexpr double kInv32 = 1.0 / 2147483648.0;
			auto* data = static_cast<int32_t*>(output);
			for (unsigned long i = 0; i < frameCount; ++i) {
				previewSmoothedLinear += (targetLinear - previewSmoothedLinear) * alpha;
				for (size_t ch = 0; ch < stride; ++ch) {
					const double pre = static_cast<double>(data[i * stride + ch]) * kInv32 * previewSmoothedLinear;
					const double post = AudioNorm::SoftLimitSample(pre);
					const double absPre = std::abs(pre);
					if (absPre > 0.89125) minLimitRatio = std::min(minLimitRatio, std::abs(post) / absPre);
					const double clamped = std::clamp(post * 2147483647.0, -2147483648.0, 2147483647.0);
					data[i * stride + ch] = static_cast<int32_t>(std::llround(clamped));
				}
			}
		}

		return (minLimitRatio < 0.999)
		? static_cast<float>(-20.0 * std::log10(std::max(minLimitRatio, 1e-4)))
		: 0.0f;
	}

	void ProcessPreviewOutput(void* output, unsigned long frameCount,
		OutputSampleFormat format, uint16_t channels, uint32_t sampleRate) {
		const uint64_t nowMs = GetTickCount64();
		const uint64_t lastDecode = lastPreviewDecodeMs.load(std::memory_order_relaxed);
		const uint64_t lastStart = lastPreviewStartMs.load(std::memory_order_relaxed);
		const bool streamActive = (lastDecode != 0) && ((nowMs - lastDecode) < 350);
		const bool recentlyStarted = (lastStart != 0) && ((nowMs - lastStart) < 600);

		const uint32_t reqGen = previewPlanGen.load(std::memory_order_acquire);
		if (reqGen != activePreviewOutGen) {
			activePreviewOutGen = reqGen;
			previewFastMeter.Reset(sampleRate);
			previewLocked = planLocked.load(std::memory_order_relaxed);
			previewHasPrior = planHasPrior.load(std::memory_order_relaxed);
			previewPriorLufs = static_cast<double>(planPriorLufs.load(std::memory_order_relaxed));
			previewPriorBlocks = planPriorBlocks.load(std::memory_order_relaxed);
			previewGainDb = static_cast<double>(planInitialGainDb.load(std::memory_order_relaxed));
			previewHoldOffSec = kPreviewHoldOffSeconds;

			const uint32_t targetLock = detectedPreviewLockBlocks.load(std::memory_order_relaxed);
			publishedPreviewSessionBlocks.store(0, std::memory_order_relaxed);
			publishedPreviewBestBlocks.store(previewPriorBlocks, std::memory_order_relaxed);
			publishedPreviewTargetBlocks.store(targetLock, std::memory_order_relaxed);
			publishedPreviewLufs.store(static_cast<float>(previewPriorLufs), std::memory_order_relaxed);
			publishedPreviewGainDb.store(static_cast<float>(previewGainDb), std::memory_order_relaxed);
			publishedPreviewLocked.store(previewLocked, std::memory_order_relaxed);
			publishedPreviewHasProgress.store(false, std::memory_order_relaxed);
			publishedPreviewGen.store(activePreviewOutGen, std::memory_order_release);
		}

		const double blockSec = static_cast<double>(frameCount) / static_cast<double>(sampleRate);
		const float origMomentary = FeedLiveMomentary(output, frameCount, format, channels, sampleRate);

		if (!streamActive && !recentlyStarted) {
			const double step = 30.0 * blockSec;
			previewGainDb += std::clamp(0.0 - previewGainDb, -step, step);
			ApplyPreviewGainToOutput(output, frameCount, format, channels, sampleRate, AudioNorm::DbToLinear(previewGainDb));
			previewSmoothedLimiterGrDb *= 0.85f;

			liveUiOrigLufs.store(-60.0f, std::memory_order_relaxed);
			liveUiNormLufs.store(-60.0f, std::memory_order_relaxed);
			liveUiGainDb.store(0.0f, std::memory_order_relaxed);
			liveUiLimiterGrDb.store(0.0f, std::memory_order_relaxed);
			liveUiActive.store(false, std::memory_order_relaxed);
			return;
		}

		const double target = static_cast<double>(previewTargetLufs.load(std::memory_order_relaxed));
		const double baseBoost = static_cast<double>(previewMaxBoostDb.load(std::memory_order_relaxed));
		const double maxBoost = (baseBoost > 0.0) ? std::min(baseBoost + 8.0, 20.0) : 0.0;
		const double baseCut = static_cast<double>(previewMaxCutDb.load(std::memory_order_relaxed));
		const double maxCut = (baseCut > 0.0) ? std::min(baseCut + 8.0, 30.0) : 0.0;
		const uint32_t targetLockBlocks = detectedPreviewLockBlocks.load(std::memory_order_relaxed);

		if (previewLocked) {
			const double targetGainDb = static_cast<double>(lockedPreviewGainDb.load(std::memory_order_relaxed));
			const double step = 36.0 * blockSec;
			previewGainDb += std::clamp(targetGainDb - previewGainDb, -step, step);
			publishedPreviewGainDb.store(static_cast<float>(previewGainDb), std::memory_order_relaxed);
			publishedPreviewTargetBlocks.store(targetLockBlocks, std::memory_order_relaxed);
		}
		else if (streamActive) {
			if (previewHoldOffSec > 0.0) {
				previewHoldOffSec = std::max(0.0, previewHoldOffSec - blockSec);
				if (previewHasPrior) {
					const double desiredDb = std::clamp(target - previewPriorLufs, -maxCut, maxBoost);
					const double maxStep = 24.0 * blockSec;
					previewGainDb += std::clamp(desiredDb - previewGainDb, -maxStep, maxStep);
				}
			}
			else {
				FeedOutputSamples(previewFastMeter, output, frameCount, format, channels, sampleRate);

				if (previewFastMeter.Ready()) {
					const uint32_t sessionBlocks = previewFastMeter.ActiveBlocks();
					const double sessionLufs = static_cast<double>(previewFastMeter.Lufs());
					const bool reachedLock = (sessionBlocks >= targetLockBlocks);
					const bool surpassedPrior = (!previewHasPrior) || (sessionBlocks > previewPriorBlocks) || reachedLock;

					const double activeLufs = surpassedPrior ? sessionLufs : previewPriorLufs;
					const double desiredDb = std::clamp(target - activeLufs, -maxCut, maxBoost);

					double slewDown = 36.0;
					double slewUp = 20.0;
					if (previewHasPrior && !surpassedPrior) {
						slewDown = 24.0;
						slewUp = 24.0;
					}
					else if (previewHasPrior) {
						slewDown = 8.0;
						slewUp = 5.0;
					}

					const double maxStep = (desiredDb < previewGainDb ? slewDown : slewUp) * blockSec;
					previewGainDb += std::clamp(desiredDb - previewGainDb, -maxStep, maxStep);

					if (reachedLock) {
						previewLocked = true;
						lockedPreviewGainDb.store(static_cast<float>(desiredDb), std::memory_order_relaxed);
					}

					const uint32_t bestBlocks = reachedLock
					? kPreviewMaxLockBlocks
					: std::max(previewPriorBlocks, sessionBlocks);
					const bool hasNewProgress = reachedLock
					|| (surpassedPrior && sessionBlocks >= kPreviewMinSaveBlocks);

					publishedPreviewSessionBlocks.store(sessionBlocks, std::memory_order_relaxed);
					publishedPreviewBestBlocks.store(bestBlocks, std::memory_order_relaxed);
					publishedPreviewTargetBlocks.store(targetLockBlocks, std::memory_order_relaxed);
					publishedPreviewLufs.store(static_cast<float>(activeLufs), std::memory_order_relaxed);
					publishedPreviewGainDb.store(static_cast<float>(previewGainDb), std::memory_order_relaxed);
					publishedPreviewLocked.store(previewLocked, std::memory_order_relaxed);
					publishedPreviewHasProgress.store(hasNewProgress, std::memory_order_relaxed);
					publishedPreviewGen.store(activePreviewOutGen, std::memory_order_release);
				}
				else if (previewHasPrior) {
					const double desiredDb = std::clamp(target - previewPriorLufs, -maxCut, maxBoost);
					const double maxStep = 24.0 * blockSec;
					previewGainDb += std::clamp(desiredDb - previewGainDb, -maxStep, maxStep);
					publishedPreviewTargetBlocks.store(targetLockBlocks, std::memory_order_relaxed);
					publishedPreviewGainDb.store(static_cast<float>(previewGainDb), std::memory_order_relaxed);
				}
			}
		}

		const float grDb = ApplyPreviewGainToOutput(
			output, frameCount, format, channels, sampleRate, AudioNorm::DbToLinear(previewGainDb));
		previewSmoothedLimiterGrDb = (grDb > previewSmoothedLimiterGrDb) ? grDb : (previewSmoothedLimiterGrDb * 0.90f);

		const float appliedDb = (previewSmoothedLinear > 1e-6)
		? static_cast<float>(20.0 * std::log10(previewSmoothedLinear))
		: -60.0f;
		const float normMomentary = (origMomentary > -58.0f)
		? std::clamp(origMomentary + appliedDb - grDb, -60.0f, 0.0f)
		: -60.0f;

		liveUiOrigLufs.store(std::clamp(origMomentary, -60.0f, 0.0f), std::memory_order_relaxed);
		liveUiNormLufs.store(normMomentary, std::memory_order_relaxed);
		liveUiGainDb.store(appliedDb, std::memory_order_relaxed);
		liveUiLimiterGrDb.store(previewSmoothedLimiterGrDb, std::memory_order_relaxed);
		liveUiActive.store(true, std::memory_order_relaxed);
	}

	void ProcessOutputBuffer(uintptr_t ring, void* output, unsigned long frameCount) {
		const auto mode = static_cast<AudioNorm::AudioHook::Mode>(activeMode.load(std::memory_order_acquire));
		if (mode == AudioNorm::AudioHook::Mode::Bypass || output == nullptr || frameCount == 0 || ring == 0) {
			previewGainDb = 0.0;
			previewSmoothedLinear = 1.0;
			liveUiOrigLufs.store(-60.0f, std::memory_order_relaxed);
			liveUiNormLufs.store(-60.0f, std::memory_order_relaxed);
			liveUiGainDb.store(0.0f, std::memory_order_relaxed);
			liveUiLimiterGrDb.store(0.0f, std::memory_order_relaxed);
			liveUiActive.store(false, std::memory_order_relaxed);
			return;
		}

		uint16_t channels = 0;
		uint32_t sampleRate = 0;
		const auto format = ReadSampleFormat(ring, channels, sampleRate);
		if (!format || channels == 0 || sampleRate == 0) {
			if (!unsupportedFormatReported.exchange(true)) {
				pendingStatus.fetch_or(kOutputFormatUnsupported);
			}
			return;
		}

		if (mode == AudioNorm::AudioHook::Mode::Song) {
			previewGainDb = 0.0;
			previewSmoothedLinear = 1.0;

			const uint32_t reqGen = requestedGeneration.load(std::memory_order_acquire);
			if (activeOutGeneration != reqGen) {
				outputMeter.Reset(sampleRate);
				liveOutputMeter.Reset(sampleRate);
				activeOutGeneration = reqGen;
				publishedOutBlocks.store(0, std::memory_order_relaxed);
				publishedOutOneSecLufs.store(-70.0f, std::memory_order_relaxed);
				publishedOutGeneration.store(activeOutGeneration, std::memory_order_release);
			}

			if (FeedOutputSamples(outputMeter, output, frameCount, *format, channels, sampleRate) && outputMeter.Ready()) {
				publishedOutOneSecLufs.store(outputMeter.WindowLufs(), std::memory_order_relaxed);
				publishedOutBlocks.store(outputMeter.TotalBlocks(), std::memory_order_relaxed);
				publishedOutGeneration.store(activeOutGeneration, std::memory_order_release);
			}

			const float normMomentary = FeedLiveMomentary(output, frameCount, *format, channels, sampleRate);
			const float appliedDb = liveSongAppliedGainDb.load(std::memory_order_relaxed);
			const float songGrDb = liveSongLimiterGrDb.load(std::memory_order_relaxed);
			const float origMomentary = (normMomentary > -58.0f)
			? std::clamp(normMomentary - appliedDb + songGrDb, -60.0f, 0.0f)
			: -60.0f;

			liveUiOrigLufs.store(origMomentary, std::memory_order_relaxed);
			liveUiNormLufs.store(std::clamp(normMomentary, -60.0f, 0.0f), std::memory_order_relaxed);
			liveUiGainDb.store(appliedDb, std::memory_order_relaxed);
			liveUiLimiterGrDb.store(songGrDb, std::memory_order_relaxed);
			liveUiActive.store(true, std::memory_order_relaxed);
			return;
		}

		if (mode == AudioNorm::AudioHook::Mode::Preview) {
			ProcessPreviewOutput(output, frameCount, *format, channels, sampleRate);
		}
	}

	void ProcessOutputBufferSafely(uintptr_t ring, void* output, unsigned long frameCount) {
		__try {
			ProcessOutputBuffer(ring, output, frameCount);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			outputFaulted.store(true);
			pendingStatus.fetch_or(kOutputFaulted);
		}
	}

	int __cdecl OutputCallbackHook(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData) {
		const int result = originalOutputCallback(input, output, frameCount, timeInfo, statusFlags, userData);

		if (!outputFaulted.load(std::memory_order_relaxed)) {
			ProcessOutputBufferSafely(reinterpret_cast<uintptr_t>(userData), output, frameCount);
		}

		return result;
	}

	uintptr_t FindOutputCallback() {
		const uintptr_t known = Offsets::func_wwiseOutputCallback.Get();
		if (known != 0 && MemUtil::MatchesBytes(known, kOutputCallbackPrologue))
			return known;

		return MemUtil::FindPattern<uintptr_t>(MemUtil::GetTextSectionAddress(), MemUtil::GetTextSectionLength(),
			const_cast<PBYTE>(kOutputCallbackSignature), kOutputCallbackMask);
	}

	void HookOutputCallback() {
		const uintptr_t target = FindOutputCallback();
		if (target == 0) {
			pendingStatus.fetch_or(kOutputHookFailed);
			return;
		}

		originalOutputCallback = reinterpret_cast<OutputCallback>(DetourFunction(
			reinterpret_cast<PBYTE>(target), reinterpret_cast<PBYTE>(OutputCallbackHook)));
		pendingStatus.fetch_or(originalOutputCallback != nullptr ? kOutputHookInstalled : kOutputHookFailed);
	}

	void HookPostEventChar() {
		const uintptr_t target = Wwise::Exports::func_Wwise_Sound_PostEvent_Char.Get();
		if (target == 0 || MemUtil::IsBadReadPtr(reinterpret_cast<void*>(target))) {
			pendingStatus.fetch_or(kPostEventHookFailed);
			return;
		}

		originalPostEventChar = reinterpret_cast<tPostEvent_Char>(DetourFunction(
			reinterpret_cast<PBYTE>(target), reinterpret_cast<PBYTE>(PostEventCharHook)));
		pendingStatus.fetch_or(originalPostEventChar != nullptr ? kPostEventHookInstalled : kPostEventHookFailed);
	}

	void HookDecoderOutput(IAkSoftwareCodec* decoder) {
		if (decoder == nullptr || decoderHookAttempted.exchange(true))
			return;

		auto* vtable = *reinterpret_cast<uintptr_t**>(decoder);
		if (vtable == nullptr || MemUtil::IsBadReadPtr(vtable)) {
			pendingStatus.fetch_or(kDecoderHookFailed);
			return;
		}

		originalDecoderOutput = reinterpret_cast<DecoderOutputFunction>(DetourFunction(
			reinterpret_cast<PBYTE>(vtable[kDecoderOutputVtableSlot]), reinterpret_cast<PBYTE>(DecoderOutputHook)));
		pendingStatus.fetch_or(originalDecoderOutput != nullptr ? kDecoderHooked : kDecoderHookFailed);
	}

	IAkSoftwareCodec* __cdecl FileFactoryHook(void* context) {
		IAkSoftwareCodec* decoder = originalFileFactory(context);
		HookDecoderOutput(decoder);
		return decoder;
	}

	void HookFileFactory(AkCreateFileSourceCallback* fileFactory, AkCreateBankSourceCallback* bankFactory) {
		if (factoryHookAttempted.exchange(true))
			return;

		if (fileFactory == nullptr || fileFactory == bankFactory) {
			pendingStatus.fetch_or(kFactoryHookFailed);
			return;
		}

		originalFileFactory = reinterpret_cast<AkCreateFileSourceCallback*>(DetourFunction(
			reinterpret_cast<PBYTE>(fileFactory), reinterpret_cast<PBYTE>(FileFactoryHook)));
		pendingStatus.fetch_or(originalFileFactory != nullptr ? kFactoryHooked : kFactoryHookFailed);
	}

	AKRESULT __cdecl RegisterCodecHook(AkUInt32 companyId, AkUInt32 codecId,
		AkCreateFileSourceCallback fileFactory, AkCreateBankSourceCallback bankFactory) {
		if (companyId == kAudiokineticCompanyId && codecId == kVorbisCodecId) {
			HookFileFactory(fileFactory, bankFactory);
		}

		return originalRegisterCodec(companyId, codecId, fileFactory, bankFactory);
	}
}

void AudioNorm::AudioHook::Install() {
	if (originalRegisterCodec != nullptr)
		return;

	const uintptr_t registerCodec = Wwise::Exports::func_Wwise_Sound_RegisterCodec.Get();
	if (registerCodec == 0 || MemUtil::IsBadReadPtr(reinterpret_cast<void*>(registerCodec))) {
		LOG_ERROR("(AudioNormalization) Couldn't find Wwise RegisterCodec; automatic normalization unavailable" << std::endl);
		return;
	}

	originalRegisterCodec = reinterpret_cast<tRegisterCodec>(DetourFunction(
		reinterpret_cast<PBYTE>(registerCodec), reinterpret_cast<PBYTE>(RegisterCodecHook)));
	if (originalRegisterCodec == nullptr) {
		LOG_ERROR("(AudioNormalization) Couldn't hook Wwise RegisterCodec; automatic normalization unavailable" << std::endl);
		return;
	}

	pendingStatus.fetch_or(kCodecHookInstalled);
	HookOutputCallback();
	HookPostEventChar();
}

void AudioNorm::AudioHook::SetPreviewEventCallback(PreviewEventCallback callback) {
	std::lock_guard lock(previewCallbackMutex);
	previewEventCallback = std::move(callback);
}

void AudioNorm::AudioHook::SetMode(Mode mode) {
	activeMode.store(static_cast<int>(mode), std::memory_order_release);
}

void AudioNorm::AudioHook::SetSongGainDb(float gainDb, bool snapImmediately) {
	songTargetGainDb.store(gainDb, std::memory_order_relaxed);
	if (snapImmediately) {
		snapRequestCounter.fetch_add(1, std::memory_order_release);
	}
}

void AudioNorm::AudioHook::SetPreviewSettings(float targetLufs, float maxBoostDb, float maxCutDb) {
	previewTargetLufs.store(targetLufs, std::memory_order_relaxed);
	previewMaxBoostDb.store(maxBoostDb, std::memory_order_relaxed);
	previewMaxCutDb.store(maxCutDb, std::memory_order_relaxed);
}

uint32_t AudioNorm::AudioHook::BeginPreviewSong(const PreviewPlan& plan) {
	detectedPreviewLockBlocks.store(kPreviewMaxLockBlocks, std::memory_order_relaxed);
	planInitialGainDb.store(plan.initialGainDb, std::memory_order_relaxed);
	planLocked.store(plan.locked, std::memory_order_relaxed);
	planHasPrior.store(plan.hasPrior, std::memory_order_relaxed);
	planPriorLufs.store(plan.priorLufs, std::memory_order_relaxed);
	planPriorBlocks.store(plan.priorBlocks, std::memory_order_relaxed);
	lockedPreviewGainDb.store(plan.initialGainDb, std::memory_order_relaxed);
	lastPreviewStartMs.store(GetTickCount64(), std::memory_order_relaxed);
	return previewPlanGen.fetch_add(1, std::memory_order_acq_rel) + 1;
}

void AudioNorm::AudioHook::UpdateLockedPreviewGain(float gainDb) {
	lockedPreviewGainDb.store(gainDb, std::memory_order_relaxed);
}

void AudioNorm::AudioHook::ResetSongMeter() {
	requestedGeneration.fetch_add(1, std::memory_order_release);
}

AudioNorm::AudioHook::MeterSnapshot AudioNorm::AudioHook::ReadSongMeter() {
	const uint32_t expected = requestedGeneration.load(std::memory_order_acquire);
	MeterSnapshot snap;

	if (publishedDecGeneration.load(std::memory_order_acquire) == expected) {
		snap.gatedBlocks = publishedBlocks.load(std::memory_order_relaxed);
		snap.visitedSlices = publishedVisitedSlices.load(std::memory_order_relaxed);
		snap.anchoredLufs = publishedAnchoredLufs.load(std::memory_order_relaxed);
		snap.integratedLufs = publishedIntegratedLufs.load(std::memory_order_relaxed);
		snap.climaxLufs = publishedClimaxLufs.load(std::memory_order_relaxed);
		snap.shortTermLufs = publishedShortTermLufs.load(std::memory_order_relaxed);
		snap.scaledDecBlocks = publishedScaledDecBlocks.load(std::memory_order_relaxed);
		snap.scaledDecOneSecLufs = publishedScaledDecOneSecLufs.load(std::memory_order_relaxed);
	}

	if (publishedOutGeneration.load(std::memory_order_acquire) == expected) {
		snap.outputBlocks = publishedOutBlocks.load(std::memory_order_relaxed);
		snap.outputOneSecLufs = publishedOutOneSecLufs.load(std::memory_order_relaxed);
	}

	return snap;
}

AudioNorm::AudioHook::PreviewSnapshot AudioNorm::AudioHook::ReadPreviewMeter() {
	PreviewSnapshot snap;
	snap.generation = publishedPreviewGen.load(std::memory_order_acquire);
	snap.bestBlocks = publishedPreviewBestBlocks.load(std::memory_order_relaxed);
	snap.targetLockBlocks = publishedPreviewTargetBlocks.load(std::memory_order_relaxed);
	snap.sessionBlocks = publishedPreviewSessionBlocks.load(std::memory_order_relaxed);
	snap.measuredLufs = publishedPreviewLufs.load(std::memory_order_relaxed);
	snap.appliedGainDb = publishedPreviewGainDb.load(std::memory_order_relaxed);
	snap.locked = publishedPreviewLocked.load(std::memory_order_relaxed);
	snap.hasNewProgress = publishedPreviewHasProgress.load(std::memory_order_relaxed);
	return snap;
}

AudioNorm::AudioHook::LiveMeterSnapshot AudioNorm::AudioHook::ReadLiveMeter() {
	LiveMeterSnapshot snap;
	snap.originalLufs = liveUiOrigLufs.load(std::memory_order_relaxed);
	snap.normalizedLufs = liveUiNormLufs.load(std::memory_order_relaxed);
	snap.appliedGainDb = liveUiGainDb.load(std::memory_order_relaxed);
	snap.limiterGrDb = liveUiLimiterGrDb.load(std::memory_order_relaxed);
	snap.active = liveUiActive.load(std::memory_order_relaxed);
	return snap;
}

void AudioNorm::AudioHook::LogStatus() {
	const int status = pendingStatus.exchange(0);
	if (status & kCodecHookInstalled) LOG_INFO("(AudioNormalization) Waiting for Wwise to register its Vorbis codec" << std::endl);
	if (status & kFactoryHooked) LOG_INFO("(AudioNormalization) Hooked Wwise Vorbis file-source factory" << std::endl);
	if (status & kFactoryHookFailed) LOG_ERROR("(AudioNormalization) Couldn't hook Wwise Vorbis file-source factory" << std::endl);
	if (status & kDecoderHooked) LOG_INFO("(AudioNormalization) Hooked Wwise Vorbis decoder output" << std::endl);
	if (status & kDecoderHookFailed) LOG_ERROR("(AudioNormalization) Couldn't hook Wwise Vorbis decoder output" << std::endl);
	if (status & kAudioFaulted) LOG_ERROR("(AudioNormalization) Vorbis hook faulted and switched to bypass" << std::endl);
	if (status & kOutputHookInstalled) LOG_INFO("(AudioNormalization) Hooked Wwise output callback for post-mixer loudness" << std::endl);
	if (status & kOutputHookFailed) LOG_WARNING("(AudioNormalization) Couldn't hook Wwise output callback; falling back to pre-mixer loudness" << std::endl);
	if (status & kOutputFormatUnsupported) LOG_WARNING("(AudioNormalization) Unsupported output format for post-mixer meter" << std::endl);
	if (status & kOutputFaulted) LOG_ERROR("(AudioNormalization) Output meter faulted; falling back to pre-mixer loudness" << std::endl);
	if (status & kPostEventHookInstalled) LOG_INFO("(AudioNormalization) Hooked Wwise PostEvent for instant preview cache lookup" << std::endl);
	if (status & kPostEventHookFailed) LOG_WARNING("(AudioNormalization) Couldn't hook Wwise PostEvent; using menu polling for preview cache" << std::endl);
}
