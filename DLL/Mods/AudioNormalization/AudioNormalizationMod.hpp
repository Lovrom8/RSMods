#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "AudioNormalizationHook.hpp"
#include "../../Framework/Framework.hpp"

class AudioNormalizationMod : public Framework::IMod {
public:
	MOD_ID(AudioNormalizationMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnInitialize(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;
	void OnSongEnter(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;

private:
	struct SongEntry {
		float measuredLufs = -16.0f;
		float manualTrimDb = 0.0f;
		uint32_t songCoveragePct = 0; // 0 = none, 1..99 = partial unique song %, 100 = locked

		float previewLufs = -28.0f;
		uint32_t previewBlocks = 0;   // High-water mark (20 ms blocks); 500 = locked
	};

	enum class MenuAction : int {
		None = 0,
		NudgeUp = 1,
		NudgeDown = 2,
		ResetRestart = 3,
		ResetPreview = 4
	};

	using CacheMap = std::unordered_map<std::string, SongEntry>;

	void LoadCacheFromDisk();
	void QueueCacheSave();
	void StartSaveWorker();
	void StopSaveWorker();
	void SaveWorkerLoop();

	void RefreshKeyLabels(const Framework::ModContext& c);
	void PublishTelemetry();
	void SyncPreviewLookupState(const Framework::ModContext& c, bool previewActive);
	void SyncSinglePreviewLookup(const std::string& key, const SongEntry& entry);
	void RemoveSinglePreviewLookup(const std::string& key);

	AudioNorm::AudioHook::PreviewPlan BuildPreviewPlanLocked(const std::string& key) const;
	void HandlePreviewEventFromGameThread(const std::string& rawKey);
	void UpdatePreviewCaching(const Framework::ModContext& c);
	void CommitPreviewProgress(const std::string& key, const AudioNorm::AudioHook::PreviewSnapshot& snap, bool forceSave);

	void StartSong(const Framework::ModContext& c, std::string rawKey, std::string cacheKey);
	void UpdateAutoMeasurement(const Framework::ModContext& c);
	float EstimateWwiseGainDb() const;
	float ComputeGainDb(const Framework::ModContext& c, float measuredLufs, float manualTrimDb, bool cautiousBoost = false) const;
	float ComputePreviewGainDb(float previewLufs, float targetLufs, float maxBoostDb, float maxCutDb) const;
	void ApplyManualNudge(const Framework::ModContext& c, float deltaDb);

	void OpenResetPopup();
	void CloseResetPopup(bool resumeAudio);
	void HandleMenuAction(const Framework::ModContext& c);
	void RestartAndRemeasureSong(const Framework::ModContext& c);
	void ResetCurrentPreviewCache(const Framework::ModContext& c);
	void DrawResetPopup();
	void DrawMenuSection();
	void DrawLiveMeterOverlay();
	void UpdateVisualizerHistory(const AudioNorm::AudioHook::LiveMeterSnapshot& live);
	void DrawVisualizerGraphic(float width, float graphHeight, bool compact);

	void ShowStatus(const Framework::ModContext& c, std::string message);
	void SyncHud(Framework::ModContext& c);

	// Owned exclusively by MainThread.
	CacheMap cache;
	std::filesystem::path cachePath;
	std::string currentRawSongKey;
	std::string currentSongKey;
	std::string lastLoggedMenu;
	bool lastPreviewActive = false;
	bool inSong = false;
	bool songLocked = false;
	bool pausedForPopup = false;
	float liveGainDb = 0.0f;
	float currentMeasuredLufs = -16.0f;
	float currentManualTrimDb = 0.0f;
	uint32_t priorSongCoveragePct = 0;
	float priorSongLufs = -16.0f;
	uint32_t currentSongCoveragePct = 0;
	uint32_t lastSavedSongCoveragePct = 0;
	uint32_t lastGatedBlocks = 0;
	uint32_t lastVisitedSlices = 0;
	uint32_t lastRatioSampleBlocks = 0;
	std::vector<float> wwiseGainSamples;
	std::chrono::steady_clock::time_point lastUpdateTick{};

	// MainThread preview session tracking.
	std::string activePreviewKey;
	uint32_t activePreviewGen = 0;
	uint32_t lastSavedPreviewBlocks = 0;
	bool activePreviewLockedLogged = false;
	AudioNorm::AudioHook::PreviewSnapshot lastPreviewSnap{};

	std::string statusText;
	std::chrono::steady_clock::time_point statusUntil{};

	// Shared between MainThread and game thread (PostEventCharHook) for zero-delay preview lookup.
	mutable std::mutex previewLookupMutex;
	CacheMap previewLookupCache;
	bool previewLookupEnabled = false;
	float previewLookupTargetLufs = -28.0f;
	float previewLookupMaxBoostDb = 12.0f;
	float previewLookupMaxCutDb = 18.0f;
	bool hasPendingPreviewEvent = false;
	std::string pendingPreviewEventKey;
	uint32_t pendingPreviewEventGen = 0;

	// Shared between MainThread and render thread for the popup, F9 status window, and live meter.
	std::atomic<bool> popupOpen{ false };
	std::atomic<int> menuAction{ static_cast<int>(MenuAction::None) };
	std::atomic<bool> uiInSong{ false };
	std::atomic<bool> uiSongLocked{ false };
	std::atomic<uint32_t> uiSongCoveragePct{ 0 };
	std::atomic<float> uiGainDb{ 0.0f };
	std::atomic<float> uiMeasuredLufs{ -16.0f };
	std::atomic<bool> uiInPreview{ false };
	std::atomic<bool> uiPreviewLocked{ false };
	std::atomic<uint32_t> uiPreviewBlocks{ 0 };
	std::atomic<uint32_t> uiPreviewTargetBlocks{ 500 };
	std::atomic<float> uiPreviewLufs{ -28.0f };
	std::atomic<float> uiPreviewGainDb{ 0.0f };
	std::atomic<float> uiActiveTargetLufs{ -16.0f };
	std::atomic<bool> uiShowLiveMeterOverlay{ false };
	std::atomic<uint64_t> lastF9WindowDrawMs{ 0 };

	// Render-thread-only scrolling visualizer history (~5.3 seconds at 30 Hz).
	static constexpr size_t kHistorySize = 160;
	std::array<float, kHistorySize> historyOrigDb{};
	std::array<float, kHistorySize> historyNormDb{};
	size_t historyHead = 0;
	bool historyInitialized = false;
	uint64_t lastHistorySampleMs = 0;
	float peakHoldOrigDb = -60.0f;
	float peakHoldNormDb = -60.0f;
	uint64_t peakHoldOrigUntilMs = 0;
	uint64_t peakHoldNormUntilMs = 0;

	std::mutex uiLabelMutex;
	std::string confirmKeyLabel = "K";
	std::string cancelKeyLabel = "J";
	std::string resetKeyLabel = "H";

	// Background disk writer so MainThread never blocks on file I/O.
	std::mutex saveMutex;
	std::condition_variable saveSignal;
	std::thread saveWorker;
	CacheMap pendingSave;
	bool hasPendingSave = false;
	bool stopWorker = false;
};
