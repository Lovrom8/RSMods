#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace AudioNorm::AudioHook {
	enum class Mode : int {
		Bypass = 0,
		Song = 1,
		Preview = 2
	};

	struct MeterSnapshot {
		uint32_t gatedBlocks = 0;       // Active 100 ms blocks heard in this playthrough
		uint32_t visitedSlices = 0;     // Unique 1% slices of the song's timeline visited (0..100)
		float anchoredLufs = -70.0f;    // Climax-safe anchored raw Vorbis LUFS (pre-.bnk)
		float integratedLufs = -70.0f;  // Pure BS.1770-4 integrated LUFS across visited slices
		float climaxLufs = -70.0f;      // 92nd-percentile slice LUFS
		float shortTermLufs = -70.0f;

		// Rolling 1-second comparison values used to isolate Wwise's .bnk + mixer gain.
		uint32_t scaledDecBlocks = 0;
		float scaledDecOneSecLufs = -70.0f;
		uint32_t outputBlocks = 0;
		float outputOneSecLufs = -70.0f;
	};

	struct PreviewPlan {
		float initialGainDb = -6.0f;    // Starting gain applied immediately before beat 1
		bool locked = false;            // True = fully cached, no live adjustments
		bool hasPrior = false;          // True = hold saved gain until this hover passes priorBlocks
		float priorLufs = -28.0f;
		uint32_t priorBlocks = 0;       // High-water mark (20 ms blocks) from deepest previous listen
	};

	struct PreviewSnapshot {
		uint32_t generation = 0;
		uint32_t bestBlocks = 0;        // High-water mark across hovers (500 = locked)
		uint32_t targetLockBlocks = 500;// Adaptive lock threshold (65% of preview length, capped at 10.0 s)
		uint32_t sessionBlocks = 0;     // Active blocks measured during this single hover
		float measuredLufs = -70.0f;    // Loudness from deepest pass (0:00 -> bestBlocks)
		float appliedGainDb = 0.0f;
		bool locked = false;
		bool hasNewProgress = false;    // True only when this hover passed priorBlocks or locked
	};

	struct LiveMeterSnapshot {
		float originalLufs = -60.0f;    // Live momentary loudness of the default (un-normalized) signal
		float normalizedLufs = -60.0f;  // Live momentary loudness of the normalized output signal
		float appliedGainDb = 0.0f;     // Current gain being applied right now (negative = cut, positive = boost)
		float limiterGrDb = 0.0f;       // Positive dB of peak reduction when the soft limiter catches peaks
		bool active = false;
	};

	using PreviewEventCallback = std::function<void(const std::string& rawSongKey)>;

	// Call once from OnInitialize before Wwise finishes registering its Vorbis codec.
	void Install();

	// MainThread: callback fired on the game thread right when Wwise posts Play_<key>_Preview.
	void SetPreviewEventCallback(PreviewEventCallback callback);

	// MainThread controls. All lock-free atomic handoffs to the audio threads.
	void SetMode(Mode mode);
	void SetSongGainDb(float gainDb, bool snapImmediately = false);
	void SetPreviewSettings(float targetLufs, float maxBoostDb, float maxCutDb);

	// Starts a preview song plan immediately and returns its generation ID.
	uint32_t BeginPreviewSong(const PreviewPlan& plan);
	// Updates the target gain for a locked preview live when sliders move in F9.
	void UpdateLockedPreviewGain(float gainDb);

	void ResetSongMeter();

	// MainThread & render-thread lock-free readbacks.
	MeterSnapshot ReadSongMeter();
	PreviewSnapshot ReadPreviewMeter();
	LiveMeterSnapshot ReadLiveMeter();

	// MainThread diagnostic logger (audio threads never log directly).
	void LogStatus();
}
