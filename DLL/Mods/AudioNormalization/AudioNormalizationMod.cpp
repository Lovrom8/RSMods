#include "../../stdafx.h"
#include "AudioNormalizationMod.hpp"
#include "AudioNormalizationHook.hpp"
#include "../../SongTimer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>
#include <vector>

using Framework::Availability;
using Framework::KeyEdge;
using Framework::KeyEvent;
using Framework::ModContext;
using Framework::Numeric;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::Toggle;

namespace {
	constexpr char kEnabled[] = "AudioNormalizationEnabled";
	constexpr char kTargetLufs[] = "AudioNormalizationTargetLufs";
	constexpr char kMaxBoostDb[] = "AudioNormalizationMaxBoostDb";
	constexpr char kMaxCutDb[] = "AudioNormalizationMaxCutDb";
	constexpr char kNormalizePreviews[] = "AudioNormalizationPreviews";
	constexpr char kPreviewOffsetDb[] = "AudioNormalizationPreviewOffsetDb";
	constexpr char kShowHud[] = "AudioNormalizationShowHud";
	constexpr char kShowLiveMeter[] = "AudioNormalizationLiveMeter";
	constexpr char kTrimUpKey[] = "AudioNormalizationTrimUpKey";
	constexpr char kTrimDownKey[] = "AudioNormalizationTrimDownKey";
	constexpr char kResetKey[] = "AudioNormalizationResetKey";
	constexpr char kHudId[] = "audio-normalization-status";
	constexpr char kPopupOverlayId[] = "audio-normalization-reset-popup";
	constexpr char kLiveMeterOverlayId[] = "audio-normalization-live-meter";
	constexpr char kMenuSectionId[] = "audio-normalization-menu";
	constexpr char kCacheHeaderV2[] = "# AudioNormalization cache v2";
	constexpr char kCacheHeaderV3[] = "# AudioNormalization cache v3";
	constexpr char kCacheHeaderV4[] = "# AudioNormalization cache v4";

	// Full song whole-track timeline tracking (1 block = 100 ms of non-silent audio; 1 slice = 1% of song).
	constexpr uint32_t kMinBlocksToGuide = 12;          // 1.2 s before live auto-adjust begins
	constexpr uint32_t kMinBlocksToSavePartial = 80;    // 8.0 s minimum active music before saving partial progress
	constexpr uint32_t kSongLockCoveragePct = 90;       // Lock at 100% once 90% of the song's timeline has been played
	constexpr uint32_t kSongSaveStridePct = 10;         // Persist partial progress every additional 10% heard
	constexpr uint32_t kSongFullBoostThresholdPct = 50; // Cap live boosts cautiously until half the song is heard
	constexpr float kCautiousBoostCapDb = 5.0f;         // Prevents quiet intros from surging before drums enter
	constexpr uint32_t kRatioSampleStride = 5;          // Sample post-mixer gain every 0.5 s
	constexpr size_t kMinWwiseSamplesToTrust = 4;
	constexpr size_t kMaxWwiseGainSamples = 40;

	// Preview high-water mark caching (1 block = 20 ms of active preview audio).
	constexpr uint32_t kPreviewSaveStrideBlocks = 30;  // Save every additional 0.6 s of new audio heard
	constexpr uint32_t kPreviewLockBlocks = 500;       // 500 on disk = locked (10.0 s cap, or 65% of shorter previews)

	constexpr float kCutSlewDbPerSec = 5.0f;        // Fast cut so loud songs drop quickly
	constexpr float kBoostSlewDbPerSec = 1.5f;      // Gentle boost so quiet intros never surge
	constexpr auto kStatusDuration = std::chrono::seconds(4);

	SettingDef AudioKey(std::string_view key, std::string_view label, std::string_view defaultKey) {
		return Framework::KeyBind(key, label, defaultKey)
		.Ini("Audio Keybindings", key)
		.Category("Audio Keybindings");
	}

	std::string NormalizeSongKey(std::string_view raw) {
		std::string out;
		out.reserve(raw.size());

		for (char ch : raw) {
			const auto byte = static_cast<unsigned char>(ch);
			if (std::isspace(byte) != 0)
				continue;

			out.push_back(static_cast<char>(std::tolower(byte)));
		}

		return out;
	}

	std::filesystem::path ResolveCachePath() {
		std::wstring buffer(MAX_PATH, L'\0');

		for (;;) {
			const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (length == 0)
				return {};

			if (length < buffer.size()) {
				buffer.resize(length);
				return std::filesystem::path(buffer).parent_path() / L"AudioNormalization_Cache.txt";
			}

			if (buffer.size() >= 32768)
				return {};

			buffer.resize(buffer.size() * 2);
		}
	}

	std::string FormatDb(float db) {
		std::ostringstream out;
		out.imbue(std::locale::classic());
		out << std::fixed << std::setprecision(1);
		if (db > 0.05f) {
			out << '+';
		}
		out << db << " dB";
		return out.str();
	}

	std::string DisplayKeyName(std::string raw, const char* fallback) {
		if (raw.empty())
			return fallback;

		if (raw.rfind("VK_", 0) == 0 && raw.size() > 3)
			return raw.substr(3);

		return raw;
	}

	std::string CurrentMenuName() {
		if (!GameState::currentMenu.empty())
			return GameState::currentMenu;

		return GameState::GetCurrentMenu();
	}

	bool IsPreviewMenu(const std::string& menu) {
		if (menu.empty())
			return false;

		if (menu == "MainMenu" || menu == "TitleScreen")
			return false;

		const bool excluded = (menu.find("Tuner") != std::string::npos)
		|| (menu.find("Calibration") != std::string::npos)
		|| (menu.find("Pause") != std::string::npos)
		|| (menu.find("ToneDesigner") != std::string::npos)
		|| (menu.find("Shop") != std::string::npos)
		|| (menu.find("Lesson") != std::string::npos)
		|| (menu.find("GuidedExperience") != std::string::npos);
		if (excluded)
			return false;

		return (menu.find("SelectionList") != std::string::npos)
		|| (menu.find("SongList") != std::string::npos)
		|| (menu.find("SongHub") != std::string::npos)
		|| (menu.find("SongSelection") != std::string::npos)
		|| (menu.find("NonStopPlay") != std::string::npos)
		|| (menu.find("ScoreAttack") != std::string::npos)
		|| (menu.find("LearnASong") != std::string::npos)
		|| (menu.find("Duet") != std::string::npos)
		|| (menu.find("H2H") != std::string::npos);
	}

	bool IsSongPausedInGame() {
		if (GameState::Menus::IsInLearnASongPauseModes())
			return true;

		return CurrentMenuName().find("Pause") != std::string::npos;
	}

	float EffectivePreviewTargetLufs(const ModContext& c) {
		const int offset = std::clamp(c.Int(kPreviewOffsetDb), -24, 0);
		return static_cast<float>(c.Int(kTargetLufs) + offset);
	}

	float DbToFraction(float db, float minDb, float maxDb) {
		return std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
	}
}

SettingDefs AudioNormalizationMod::Settings() const {
	return {
		Toggle(kEnabled, "Audio Normalization")
		.Default("on")
		.Hint("Automatically evens out the volume across all songs so quiet and loud tracks play at the same comfortable level, and remembers each song for next time.")
		.Heading(Framework::SettingHeading::Audio),
		Numeric(kTargetLufs, "Target Volume")
		.Hint("How loud songs should be after normalization. Higher numbers (closer to 0) are louder; -16 matches typical YouTube volume, while -20 matches official Rocksmith songs.")
		.Default("-16")
		.Range(-30, -8)
		.WithVisibleWhen(kEnabled),
		Numeric(kMaxBoostDb, "Max Boost (dB)")
		.Hint("The maximum amount quiet songs can be turned up. Built-in limiting keeps boosted songs from distorting.")
		.Default("12")
		.Range(0, 18)
		.WithVisibleWhen(kEnabled),
		Numeric(kMaxCutDb, "Max Cut (dB)")
		.Hint("The maximum amount overly loud songs can be turned down.")
		.Default("18")
		.Range(0, 24)
		.WithVisibleWhen(kEnabled),
		Toggle(kNormalizePreviews, "Normalize Song Previews")
		.Default("on")
		.Hint("Evens out song preview volume while browsing song lists, and remembers each preview's volume so it starts at the right level next time.")
		.WithVisibleWhen(kEnabled),
		Numeric(kPreviewOffsetDb, "Preview Volume Offset (dB)")
		.Hint("Makes song previews quieter than full songs. 0 matches full song volume; around -12 matches Rocksmith's default preview volume.")
		.Default("-12")
		.Range(-24, 0)
		.WithVisibleWhen(kEnabled),
		Toggle(kShowHud, "Show Status On Screen")
		.Default("on")
		.Hint("Briefly shows the volume adjustment in the bottom-right corner when a song starts, changes, or saves.")
		.WithVisibleWhen(kEnabled),
		Toggle(kShowLiveMeter, "Always Show Live Volume Graph")
		.Default("off")
		.Hint("Keeps a compact live graph in the bottom-right corner comparing the song's original volume against the normalized output even when the F9 menu is closed.")
		.WithVisibleWhen(kEnabled),
		AudioKey(kTrimUpKey, "Audio Normalization: Louder (+1 dB) / Confirm Reset", "K"),
		AudioKey(kTrimDownKey, "Audio Normalization: Quieter (-1 dB) / Cancel Reset", "J"),
		AudioKey(kResetKey, "Audio Normalization: Reset & Recalibrate Song", "H"),
	};
}

bool AudioNormalizationMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void AudioNormalizationMod::OnInitialize(ModContext& c) {
	AudioNorm::AudioHook::Install();

	cachePath = ResolveCachePath();
	LoadCacheFromDisk();
	RefreshKeyLabels(c);
	StartSaveWorker();
	SyncPreviewLookupState(c, false);
	uiActiveTargetLufs.store(static_cast<float>(c.Int(kTargetLufs)), std::memory_order_relaxed);
	uiShowLiveMeterOverlay.store(c.IsOn(kShowLiveMeter), std::memory_order_relaxed);

	AudioNorm::AudioHook::SetPreviewEventCallback([this](const std::string& rawKey) {
		HandlePreviewEventFromGameThread(rawKey);
	});

	c.Menu().RegisterOverlay(kPopupOverlayId, 30, [this] { DrawResetPopup(); });
	c.Menu().RegisterOverlay(kLiveMeterOverlayId, 28, [this] { DrawLiveMeterOverlay(); });
	c.Menu().Register(kMenuSectionId, "Audio Normalization Status", 999, [this] { DrawMenuSection(); }, Availability::Active, true, true);

	auto commands = c.Commands();

	const auto canUseKey = [this](const ModContext&, const KeyEvent&) {
		if (popupOpen.load(std::memory_order_acquire))
			return true;

		return inSong && !currentSongKey.empty() && !IsSongPausedInGame();
	};

	commands.BindSetting(kTrimUpKey, KeyEdge::Down, Availability::Active,
		[this](ModContext& context, const KeyEvent&) {
		if (popupOpen.load(std::memory_order_acquire)) {
			RestartAndRemeasureSong(context);
			return;
		}

		ApplyManualNudge(context, 1.0f);
	},
		canUseKey, "Audio Normalization louder / confirm reset");

	commands.BindSetting(kTrimDownKey, KeyEdge::Down, Availability::Active,
		[this](ModContext& context, const KeyEvent&) {
		if (popupOpen.load(std::memory_order_acquire)) {
			CloseResetPopup(true);
			ShowStatus(context, "Audio Norm: kept current trim");
			return;
		}

		ApplyManualNudge(context, -1.0f);
	},
		canUseKey, "Audio Normalization quieter / cancel reset");

	commands.BindSetting(kResetKey, KeyEdge::Up, Availability::Active,
		[this](ModContext& context, const KeyEvent&) {
		if (popupOpen.load(std::memory_order_acquire)) {
			CloseResetPopup(true);
			ShowStatus(context, "Audio Norm: kept current trim");
			return;
		}

		OpenResetPopup();
	},
		canUseKey, "Audio Normalization reset prompt");
}

void AudioNormalizationMod::OnShutdown(ModContext&) {
	AudioNorm::AudioHook::SetPreviewEventCallback(nullptr);
	CloseResetPopup(true);
	AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Bypass);
	StopSaveWorker();
}

void AudioNormalizationMod::OnSettingsChanged(ModContext& c) {
	RefreshKeyLabels(c);
	uiShowLiveMeterOverlay.store(c.IsOn(kShowLiveMeter), std::memory_order_relaxed);

	const float previewTarget = EffectivePreviewTargetLufs(c);
	const float maxBoost = static_cast<float>(c.Int(kMaxBoostDb));
	const float maxCut = static_cast<float>(c.Int(kMaxCutDb));

	AudioNorm::AudioHook::SetPreviewSettings(previewTarget, maxBoost, maxCut);
	SyncPreviewLookupState(c, lastPreviewActive && c.IsOn(kNormalizePreviews));

	if (inSong) {
		uiActiveTargetLufs.store(static_cast<float>(c.Int(kTargetLufs)), std::memory_order_relaxed);
		if (songLocked || currentSongCoveragePct > 0) {
			const bool cautious = !songLocked && (currentSongCoveragePct < kSongFullBoostThresholdPct);
			liveGainDb = ComputeGainDb(c, currentMeasuredLufs, currentManualTrimDb, cautious);
			AudioNorm::AudioHook::SetSongGainDb(liveGainDb, false);
			PublishTelemetry();
		}
	}
	else if (lastPreviewActive) {
		uiActiveTargetLufs.store(previewTarget, std::memory_order_relaxed);
		if (!activePreviewKey.empty()) {
			const auto found = cache.find(activePreviewKey);
			if (found != cache.end() && found->second.previewBlocks >= kPreviewLockBlocks) {
				const float newGain = ComputePreviewGainDb(found->second.previewLufs, previewTarget, maxBoost, maxCut);
				AudioNorm::AudioHook::UpdateLockedPreviewGain(newGain);
				uiPreviewGainDb.store(newGain, std::memory_order_relaxed);
			}
		}
	}
}

void AudioNormalizationMod::OnDisabled(ModContext& c) {
	CloseResetPopup(true);
	inSong = false;
	songLocked = false;
	lastPreviewActive = false;
	currentRawSongKey.clear();
	currentSongKey.clear();
	activePreviewKey.clear();
	activePreviewGen = 0;
	statusText.clear();
	wwiseGainSamples.clear();
	priorSongCoveragePct = 0;
	currentSongCoveragePct = 0;
	lastSavedSongCoveragePct = 0;
	SyncPreviewLookupState(c, false);
	PublishTelemetry();
	uiShowLiveMeterOverlay.store(false, std::memory_order_relaxed);
	AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Bypass);
	AudioNorm::AudioHook::SetSongGainDb(0.0f, true);
	c.Hud().Set(kHudId, { Framework::HudAnchor::BottomRight, 20 }, {});
}

void AudioNormalizationMod::OnTick(ModContext& c) {
	AudioNorm::AudioHook::LogStatus();
	uiShowLiveMeterOverlay.store(c.IsOn(kShowLiveMeter), std::memory_order_relaxed);
}

void AudioNormalizationMod::OnMenuTick(ModContext& c) {
	if (popupOpen.load(std::memory_order_acquire)) {
		CloseResetPopup(false);
	}

	HandleMenuAction(c);

	const std::string menu = CurrentMenuName();
	const bool wantPreview = c.IsOn(kNormalizePreviews) && IsPreviewMenu(menu);

	if (menu != lastLoggedMenu || wantPreview != lastPreviewActive) {
		if (lastPreviewActive && !wantPreview && !activePreviewKey.empty()) {
			CommitPreviewProgress(activePreviewKey, lastPreviewSnap, true);
			activePreviewKey.clear();
			activePreviewGen = 0;
		}

		lastLoggedMenu = menu;
		lastPreviewActive = wantPreview;
		SyncPreviewLookupState(c, wantPreview);

		LOG_INFO("(AudioNormalization) Menu=" << (menu.empty() ? "<empty>" : menu)
			<< " -> preview=" << (wantPreview ? "ON" : "OFF") << std::endl);
	}

	if (wantPreview) {
		c.RequestFastTick();
		const float previewTarget = EffectivePreviewTargetLufs(c);
		uiActiveTargetLufs.store(previewTarget, std::memory_order_relaxed);
		AudioNorm::AudioHook::SetPreviewSettings(
			previewTarget,
			static_cast<float>(c.Int(kMaxBoostDb)),
			static_cast<float>(c.Int(kMaxCutDb)));
		AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Preview);
		UpdatePreviewCaching(c);
	}
	else {
		AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Bypass);
		uiInPreview.store(false, std::memory_order_relaxed);
	}

	SyncHud(c);
}

void AudioNormalizationMod::OnSongEnter(ModContext& c) {
	CloseResetPopup(false);

	if (!activePreviewKey.empty()) {
		CommitPreviewProgress(activePreviewKey, lastPreviewSnap, true);
		activePreviewKey.clear();
		activePreviewGen = 0;
	}

	inSong = true;
	songLocked = false;
	lastPreviewActive = false;
	SyncPreviewLookupState(c, false);
	currentRawSongKey.clear();
	currentSongKey.clear();
	liveGainDb = 0.0f;
	currentMeasuredLufs = static_cast<float>(c.Int(kTargetLufs));
	currentManualTrimDb = 0.0f;
	priorSongCoveragePct = 0;
	priorSongLufs = currentMeasuredLufs;
	currentSongCoveragePct = 0;
	lastSavedSongCoveragePct = 0;
	lastGatedBlocks = 0;
	lastVisitedSlices = 0;
	lastRatioSampleBlocks = 0;
	wwiseGainSamples.clear();
	lastUpdateTick = std::chrono::steady_clock::now();
	uiActiveTargetLufs.store(static_cast<float>(c.Int(kTargetLufs)), std::memory_order_relaxed);
	PublishTelemetry();

	AudioNorm::AudioHook::SetSongGainDb(0.0f, true);
	AudioNorm::AudioHook::ResetSongMeter();
	AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Song);
}

void AudioNormalizationMod::OnSongTick(ModContext& c) {
	if (!inSong) {
		OnSongEnter(c);
	}

	HandleMenuAction(c);

	if (popupOpen.load(std::memory_order_acquire)) {
		c.RequestFastTick();
		SyncHud(c);
		return;
	}

	const std::string rawKey = GameState::GetSongKey();
	const std::string cacheKey = NormalizeSongKey(rawKey);
	if (!cacheKey.empty() && cacheKey != currentSongKey) {
		StartSong(c, rawKey, cacheKey);
	}

	if (!currentSongKey.empty() && !songLocked && !IsSongPausedInGame()) {
		UpdateAutoMeasurement(c);
	}

	SyncHud(c);
}

void AudioNormalizationMod::OnSongExit(ModContext& c) {
	CloseResetPopup(true);

	if (inSong && !songLocked && !currentSongKey.empty()) {
		const auto meter = AudioNorm::AudioHook::ReadSongMeter();
		const bool hasEnoughAudio = (meter.gatedBlocks >= kMinBlocksToSavePartial)
		&& (wwiseGainSamples.size() >= kMinWwiseSamplesToTrust || meter.outputBlocks == 0);
		if (hasEnoughAudio) {
			const uint32_t sessionPct = (meter.visitedSlices >= kSongLockCoveragePct)
			? 100u
			: std::clamp<uint32_t>(meter.visitedSlices, 1u, 99u);

			if (sessionPct > priorSongCoveragePct) {
				const float wwiseGainDb = EstimateWwiseGainDb();
				const float effectiveLufs = std::clamp(meter.anchoredLufs + wwiseGainDb, -50.0f, 0.0f);

				SongEntry& entry = cache[currentSongKey];
				entry.measuredLufs = effectiveLufs;
				entry.manualTrimDb = 0.0f;
				entry.songCoveragePct = sessionPct;
				SyncSinglePreviewLookup(currentSongKey, entry);
				QueueCacheSave();

				LOG_INFO("(AudioNormalization) Saved " << sessionPct << "% measurement on exit for "
					<< currentSongKey << " (integrated=" << meter.integratedLufs
					<< ", climax92=" << meter.climaxLufs << ", mixer=" << FormatDb(wwiseGainDb)
					<< " -> effective=" << effectiveLufs << " LUFS)" << std::endl);
			}
		}
	}

	inSong = false;
	songLocked = false;
	currentRawSongKey.clear();
	currentSongKey.clear();
	statusText.clear();
	wwiseGainSamples.clear();
	priorSongCoveragePct = 0;
	currentSongCoveragePct = 0;
	lastSavedSongCoveragePct = 0;
	PublishTelemetry();
	AudioNorm::AudioHook::SetMode(AudioNorm::AudioHook::Mode::Bypass);
	AudioNorm::AudioHook::SetSongGainDb(0.0f, true);
	c.Hud().Set(kHudId, { Framework::HudAnchor::BottomRight, 20 }, {});
}

void AudioNormalizationMod::RefreshKeyLabels(const ModContext& c) {
	std::lock_guard lock(uiLabelMutex);
	confirmKeyLabel = DisplayKeyName(c.Value(kTrimUpKey), "K");
	cancelKeyLabel = DisplayKeyName(c.Value(kTrimDownKey), "J");
	resetKeyLabel = DisplayKeyName(c.Value(kResetKey), "H");
}

void AudioNormalizationMod::PublishTelemetry() {
	uiInSong.store(inSong && !currentSongKey.empty(), std::memory_order_relaxed);
	uiSongLocked.store(songLocked, std::memory_order_relaxed);
	uiSongCoveragePct.store(songLocked ? 100u : std::min<uint32_t>(99u, currentSongCoveragePct), std::memory_order_relaxed);
	uiGainDb.store(liveGainDb, std::memory_order_relaxed);
	uiMeasuredLufs.store(currentMeasuredLufs, std::memory_order_relaxed);
	if (inSong) {
		uiInPreview.store(false, std::memory_order_relaxed);
	}
}

void AudioNormalizationMod::SyncPreviewLookupState(const ModContext& c, bool previewActive) {
	std::lock_guard lock(previewLookupMutex);
	previewLookupEnabled = previewActive;
	previewLookupTargetLufs = EffectivePreviewTargetLufs(c);
	previewLookupMaxBoostDb = static_cast<float>(std::max(0, c.Int(kMaxBoostDb)));
	previewLookupMaxCutDb = static_cast<float>(std::max(0, c.Int(kMaxCutDb)));
	previewLookupCache = cache;
	if (!previewActive) {
		hasPendingPreviewEvent = false;
	}
}

void AudioNormalizationMod::SyncSinglePreviewLookup(const std::string& key, const SongEntry& entry) {
	std::lock_guard lock(previewLookupMutex);
	previewLookupCache[key] = entry;
}

void AudioNormalizationMod::RemoveSinglePreviewLookup(const std::string& key) {
	std::lock_guard lock(previewLookupMutex);
	previewLookupCache.erase(key);
}

float AudioNormalizationMod::ComputePreviewGainDb(float previewLufs, float targetLufs, float maxBoostDb, float maxCutDb) const {
	const float effectiveMaxBoost = (maxBoostDb > 0.0f) ? std::min(maxBoostDb + 8.0f, 20.0f) : 0.0f;
	const float effectiveMaxCut = (maxCutDb > 0.0f) ? std::min(maxCutDb + 8.0f, 30.0f) : 0.0f;
	return std::clamp(targetLufs - previewLufs, -effectiveMaxCut, effectiveMaxBoost);
}

AudioNorm::AudioHook::PreviewPlan AudioNormalizationMod::BuildPreviewPlanLocked(const std::string& key) const {
	AudioNorm::AudioHook::PreviewPlan plan;
	const auto found = previewLookupCache.find(key);

	if (found != previewLookupCache.end() && found->second.previewBlocks > 0) {
		const SongEntry& entry = found->second;
		plan.initialGainDb = ComputePreviewGainDb(
			entry.previewLufs, previewLookupTargetLufs, previewLookupMaxBoostDb, previewLookupMaxCutDb);
		plan.priorLufs = entry.previewLufs;
		plan.priorBlocks = std::min(entry.previewBlocks, kPreviewLockBlocks);
		plan.hasPrior = true;
		plan.locked = (entry.previewBlocks >= kPreviewLockBlocks);
		return plan;
	}

	if (found != previewLookupCache.end() && found->second.songCoveragePct > 0) {
		const float roughPreviewLufs = found->second.measuredLufs - 8.0f;
		const float roughGain = previewLookupTargetLufs - roughPreviewLufs;
		plan.initialGainDb = std::clamp(roughGain, -previewLookupMaxCutDb, -4.0f);
		return plan;
	}

	plan.initialGainDb = -6.0f;
	return plan;
}

void AudioNormalizationMod::HandlePreviewEventFromGameThread(const std::string& rawKey) {
	const std::string key = NormalizeSongKey(rawKey);
	if (key.empty())
		return;

	std::lock_guard lock(previewLookupMutex);
	if (!previewLookupEnabled)
		return;

	const AudioNorm::AudioHook::PreviewPlan plan = BuildPreviewPlanLocked(key);
	const uint32_t gen = AudioNorm::AudioHook::BeginPreviewSong(plan);
	pendingPreviewEventKey = key;
	pendingPreviewEventGen = gen;
	hasPendingPreviewEvent = true;
}

void AudioNormalizationMod::CommitPreviewProgress(const std::string& key,
	const AudioNorm::AudioHook::PreviewSnapshot& snap, bool forceSave) {
	if (key.empty() || !snap.hasNewProgress)
		return;

	if (!std::isfinite(snap.measuredLufs) || snap.measuredLufs <= -60.0f)
		return;

	SongEntry& entry = cache[key];
	const uint32_t newBlocks = snap.locked
	? kPreviewLockBlocks
	: std::min(snap.bestBlocks, kPreviewLockBlocks);
	const bool justLocked = (entry.previewBlocks < kPreviewLockBlocks) && (newBlocks >= kPreviewLockBlocks);

	if (newBlocks <= entry.previewBlocks && !justLocked)
		return;

	entry.previewLufs = std::clamp(snap.measuredLufs, -55.0f, 0.0f);
	entry.previewBlocks = newBlocks;
	SyncSinglePreviewLookup(key, entry);

	const bool strideReached = (newBlocks >= lastSavedPreviewBlocks + kPreviewSaveStrideBlocks);
	if (justLocked || forceSave || strideReached) {
		lastSavedPreviewBlocks = newBlocks;
		QueueCacheSave();
	}

	if (justLocked && !activePreviewLockedLogged) {
		activePreviewLockedLogged = true;
		const float secHeard = static_cast<float>(snap.sessionBlocks) * 0.02f;
		LOG_INFO("(AudioNormalization) Preview locked for " << key
			<< " after " << std::fixed << std::setprecision(1) << secHeard << "s: "
			<< entry.previewLufs << " LUFS -> " << FormatDb(snap.appliedGainDb) << " (saved)" << std::endl);
	}
}

void AudioNormalizationMod::UpdatePreviewCaching(const ModContext& c) {
	bool gotEvent = false;
	std::string nextKey;
	uint32_t nextGen = 0;
	{
		std::lock_guard lock(previewLookupMutex);
		if (hasPendingPreviewEvent) {
			gotEvent = true;
			nextKey = std::move(pendingPreviewEventKey);
			nextGen = pendingPreviewEventGen;
			hasPendingPreviewEvent = false;
		}
	}

	if (!gotEvent) {
		const std::string polledKey = NormalizeSongKey(GameState::GetSongKey());
		if (!polledKey.empty() && polledKey != activePreviewKey) {
			if (!activePreviewKey.empty()) {
				CommitPreviewProgress(activePreviewKey, lastPreviewSnap, true);
			}

			AudioNorm::AudioHook::PreviewPlan plan;
			{
				std::lock_guard lock(previewLookupMutex);
				plan = BuildPreviewPlanLocked(polledKey);
			}

			nextGen = AudioNorm::AudioHook::BeginPreviewSong(plan);
			nextKey = polledKey;
			gotEvent = true;
		}
	}
	else if (!activePreviewKey.empty()) {
		CommitPreviewProgress(activePreviewKey, lastPreviewSnap, true);
	}

	if (gotEvent) {
		activePreviewKey = nextKey;
		activePreviewGen = nextGen;
		lastPreviewSnap = {};
		activePreviewLockedLogged = false;

		const auto found = cache.find(activePreviewKey);
		lastSavedPreviewBlocks = (found != cache.end()) ? found->second.previewBlocks : 0;

		if (found != cache.end() && found->second.previewBlocks >= kPreviewLockBlocks) {
			const float gain = ComputePreviewGainDb(
				found->second.previewLufs,
				EffectivePreviewTargetLufs(c),
				static_cast<float>(std::max(0, c.Int(kMaxBoostDb))),
				static_cast<float>(std::max(0, c.Int(kMaxCutDb))));
			activePreviewLockedLogged = true;
			LOG_INFO("(AudioNormalization) Preview cached (locked) for " << activePreviewKey
				<< ": " << found->second.previewLufs << " LUFS -> " << FormatDb(gain) << std::endl);
		}
		else if (found != cache.end() && found->second.previewBlocks > 0) {
			const float bestSec = static_cast<float>(found->second.previewBlocks) * 0.02f;
			LOG_INFO("(AudioNormalization) Preview holding prior " << std::fixed << std::setprecision(1)
				<< bestSec << "s mark for " << activePreviewKey << ": " << found->second.previewLufs << " LUFS" << std::endl);
		}
	}

	if (activePreviewKey.empty() || activePreviewGen == 0) {
		uiInPreview.store(false, std::memory_order_relaxed);
		return;
	}

	const auto snap = AudioNorm::AudioHook::ReadPreviewMeter();
	if (snap.generation == activePreviewGen) {
		lastPreviewSnap = snap;
		CommitPreviewProgress(activePreviewKey, snap, false);

		uiInPreview.store(true, std::memory_order_relaxed);
		uiPreviewLocked.store(snap.locked, std::memory_order_relaxed);
		uiPreviewBlocks.store(std::min(snap.bestBlocks, kPreviewLockBlocks), std::memory_order_relaxed);
		uiPreviewTargetBlocks.store(std::max<uint32_t>(1, snap.targetLockBlocks), std::memory_order_relaxed);
		uiPreviewLufs.store(snap.measuredLufs, std::memory_order_relaxed);
		uiPreviewGainDb.store(snap.appliedGainDb, std::memory_order_relaxed);
	}
}

void AudioNormalizationMod::StartSong(const ModContext& c, std::string rawKey, std::string cacheKey) {
	currentRawSongKey = std::move(rawKey);
	currentSongKey = std::move(cacheKey);
	lastGatedBlocks = 0;
	lastVisitedSlices = 0;
	lastRatioSampleBlocks = 0;
	wwiseGainSamples.clear();
	lastUpdateTick = std::chrono::steady_clock::now();

	const auto found = cache.find(currentSongKey);
	if (found != cache.end() && found->second.songCoveragePct >= 100) {
		songLocked = true;
		priorSongCoveragePct = 100;
		currentSongCoveragePct = 100;
		lastSavedSongCoveragePct = 100;
		currentMeasuredLufs = found->second.measuredLufs;
		priorSongLufs = currentMeasuredLufs;
		currentManualTrimDb = found->second.manualTrimDb;
		liveGainDb = ComputeGainDb(c, currentMeasuredLufs, currentManualTrimDb, false);
		PublishTelemetry();

		AudioNorm::AudioHook::SetSongGainDb(liveGainDb, true);
		ShowStatus(c, "Audio Norm: " + FormatDb(liveGainDb));
		LOG_INFO("(AudioNormalization) Applied cached " << FormatDb(liveGainDb)
			<< " for " << currentSongKey << " (100% locked, effective " << currentMeasuredLufs << " LUFS)" << std::endl);
		return;
	}

	if (found != cache.end() && found->second.songCoveragePct > 0) {
		songLocked = false;
		priorSongCoveragePct = found->second.songCoveragePct;
		currentSongCoveragePct = priorSongCoveragePct;
		lastSavedSongCoveragePct = priorSongCoveragePct;
		priorSongLufs = found->second.measuredLufs;
		currentMeasuredLufs = priorSongLufs;
		currentManualTrimDb = 0.0f;

		const bool cautious = (priorSongCoveragePct < kSongFullBoostThresholdPct);
		liveGainDb = ComputeGainDb(c, priorSongLufs, 0.0f, cautious);
		PublishTelemetry();

		AudioNorm::AudioHook::SetSongGainDb(liveGainDb, true);
		AudioNorm::AudioHook::ResetSongMeter();
		ShowStatus(c, "Audio Norm: " + FormatDb(liveGainDb) + " (" + std::to_string(priorSongCoveragePct) + "%)");
		LOG_INFO("(AudioNormalization) Holding prior " << priorSongCoveragePct << "% mark for "
			<< currentSongKey << " (" << priorSongLufs << " LUFS -> " << FormatDb(liveGainDb) << ")" << std::endl);
		return;
	}

	// Never played yet: if we already measured a loud preview, start pre-cut so beat 1 never blasts.
	float headStartGainDb = 0.0f;
	if (found != cache.end() && found->second.previewBlocks >= 25 && found->second.previewLufs > -22.0f) {
		const float target = static_cast<float>(c.Int(kTargetLufs));
		const float maxCut = static_cast<float>(std::max(0, c.Int(kMaxCutDb)));
		headStartGainDb = std::clamp(target - (found->second.previewLufs + 5.0f), -maxCut, 0.0f);
	}

	songLocked = false;
	priorSongCoveragePct = 0;
	currentSongCoveragePct = 0;
	lastSavedSongCoveragePct = 0;
	liveGainDb = headStartGainDb;
	currentMeasuredLufs = static_cast<float>(c.Int(kTargetLufs));
	priorSongLufs = currentMeasuredLufs;
	currentManualTrimDb = 0.0f;
	PublishTelemetry();

	AudioNorm::AudioHook::SetSongGainDb(headStartGainDb, true);
	AudioNorm::AudioHook::ResetSongMeter();
	ShowStatus(c, "Audio Norm: measuring...");
}

float AudioNormalizationMod::EstimateWwiseGainDb() const {
	if (wwiseGainSamples.empty())
		return 0.0f;

	std::vector<float> sorted = wwiseGainSamples;
	std::sort(sorted.begin(), sorted.end());

	const size_t index = (sorted.size() >= 3) ? (sorted.size() / 5) : 0;
	return sorted[index];
}

void AudioNormalizationMod::UpdateAutoMeasurement(const ModContext& c) {
	const auto now = std::chrono::steady_clock::now();
	const float dt = std::clamp(std::chrono::duration<float>(now - lastUpdateTick).count(), 0.01f, 0.5f);
	lastUpdateTick = now;

	const auto meter = AudioNorm::AudioHook::ReadSongMeter();
	const bool advancing = (meter.gatedBlocks > lastGatedBlocks) || (meter.visitedSlices > lastVisitedSlices);
	lastGatedBlocks = meter.gatedBlocks;
	lastVisitedSlices = meter.visitedSlices;

	if (!advancing || meter.gatedBlocks < kMinBlocksToGuide)
		return;

	const bool enoughStride = (meter.scaledDecBlocks >= lastRatioSampleBlocks + kRatioSampleStride);
	const bool bothMetersActive = (meter.outputBlocks > 0)
	&& (meter.scaledDecOneSecLufs > -45.0f)
	&& (meter.outputOneSecLufs > -45.0f);

	if (enoughStride && bothMetersActive && wwiseGainSamples.size() < kMaxWwiseGainSamples) {
		const float sampleGainDb = meter.outputOneSecLufs - meter.scaledDecOneSecLufs;
		if (sampleGainDb >= -30.0f && sampleGainDb <= 20.0f) {
			wwiseGainSamples.push_back(sampleGainDb);
			lastRatioSampleBlocks = meter.scaledDecBlocks;
		}
	}

	const bool wwiseOffsetReady = (wwiseGainSamples.size() >= kMinWwiseSamplesToTrust)
	|| (meter.outputBlocks == 0 && meter.gatedBlocks >= 20);
	const bool wwiseHasInitial = !wwiseGainSamples.empty() || (meter.outputBlocks == 0);

	const float wwiseGainDb = EstimateWwiseGainDb();
	const float sessionEffectiveLufs = std::clamp(meter.anchoredLufs + wwiseGainDb, -50.0f, 0.0f);
	const bool reachedLock = (meter.visitedSlices >= kSongLockCoveragePct) && wwiseOffsetReady;
	const bool surpassedPrior = (priorSongCoveragePct == 0)
	? wwiseHasInitial
	: (wwiseOffsetReady && (meter.visitedSlices > priorSongCoveragePct || reachedLock));

	if (surpassedPrior) {
		currentMeasuredLufs = sessionEffectiveLufs;
		currentSongCoveragePct = reachedLock
		? 100u
		: std::max(priorSongCoveragePct, std::min<uint32_t>(99u, meter.visitedSlices));
	}
	else if (priorSongCoveragePct > 0) {
		// Hold the saved level steady while replaying already-heard sections, with downward ear-protection if jumping to a louder part.
		if (wwiseOffsetReady && sessionEffectiveLufs > priorSongLufs + 2.5f) {
			currentMeasuredLufs = sessionEffectiveLufs;
		}
		else {
			currentMeasuredLufs = priorSongLufs;
		}
		currentSongCoveragePct = priorSongCoveragePct;
	}
	else {
		// Brand-new song still waiting on its very first post-mixer sample.
		PublishTelemetry();
		return;
	}

	const bool cautiousBoost = !reachedLock && (currentSongCoveragePct < kSongFullBoostThresholdPct);
	const float desiredGainDb = ComputeGainDb(c, currentMeasuredLufs, 0.0f, cautiousBoost);
	const float slewRate = (desiredGainDb < liveGainDb) ? kCutSlewDbPerSec : kBoostSlewDbPerSec;
	const float maxStep = slewRate * dt;
	liveGainDb += std::clamp(desiredGainDb - liveGainDb, -maxStep, maxStep);
	AudioNorm::AudioHook::SetSongGainDb(liveGainDb, false);

	if (reachedLock) {
		songLocked = true;
		currentSongCoveragePct = 100;
		liveGainDb = ComputeGainDb(c, currentMeasuredLufs, 0.0f, false);
		AudioNorm::AudioHook::SetSongGainDb(liveGainDb, false);

		SongEntry& entry = cache[currentSongKey];
		entry.measuredLufs = currentMeasuredLufs;
		entry.manualTrimDb = 0.0f;
		entry.songCoveragePct = 100;
		lastSavedSongCoveragePct = 100;
		SyncSinglePreviewLookup(currentSongKey, entry);
		QueueCacheSave();

		ShowStatus(c, "Audio Norm: " + FormatDb(liveGainDb) + " (saved)");
		LOG_INFO("(AudioNormalization) Locked " << currentSongKey
			<< " (100%): integrated=" << meter.integratedLufs << " LUFS, climax92=" << meter.climaxLufs
			<< " LUFS, mixer=" << FormatDb(wwiseGainDb) << " (" << wwiseGainSamples.size()
			<< " samples) -> effective=" << currentMeasuredLufs << " LUFS -> gain=" << FormatDb(liveGainDb) << std::endl);
	}
	else if (surpassedPrior && wwiseOffsetReady && meter.gatedBlocks >= kMinBlocksToSavePartial
		&& currentSongCoveragePct >= lastSavedSongCoveragePct + kSongSaveStridePct) {
		SongEntry& entry = cache[currentSongKey];
		entry.measuredLufs = currentMeasuredLufs;
		entry.manualTrimDb = 0.0f;
		entry.songCoveragePct = currentSongCoveragePct;
		lastSavedSongCoveragePct = currentSongCoveragePct;
		SyncSinglePreviewLookup(currentSongKey, entry);
		QueueCacheSave();
	}

	PublishTelemetry();
}

float AudioNormalizationMod::ComputeGainDb(const ModContext& c, float measuredLufs, float manualTrimDb, bool cautiousBoost) const {
	const float target = static_cast<float>(c.Int(kTargetLufs));
	const float rawMaxBoost = static_cast<float>(std::max(0, c.Int(kMaxBoostDb)));
	const float maxBoost = cautiousBoost ? std::min(rawMaxBoost, kCautiousBoostCapDb) : rawMaxBoost;
	const float maxCut = static_cast<float>(std::max(0, c.Int(kMaxCutDb)));
	return std::clamp((target - measuredLufs) + manualTrimDb, -maxCut, maxBoost);
}

void AudioNormalizationMod::ApplyManualNudge(const ModContext& c, float deltaDb) {
	if (!songLocked) {
		const auto meter = AudioNorm::AudioHook::ReadSongMeter();
		if (meter.gatedBlocks >= kMinBlocksToGuide && (!wwiseGainSamples.empty() || meter.outputBlocks == 0)) {
			currentMeasuredLufs = std::clamp(meter.anchoredLufs + EstimateWwiseGainDb(), -50.0f, 0.0f);
		}
		else if (priorSongCoveragePct > 0) {
			currentMeasuredLufs = priorSongLufs;
		}
		else {
			currentMeasuredLufs = static_cast<float>(c.Int(kTargetLufs));
		}
		songLocked = true;
		currentSongCoveragePct = 100;
	}

	const float target = static_cast<float>(c.Int(kTargetLufs));
	const float maxBoost = static_cast<float>(std::max(0, c.Int(kMaxBoostDb)));
	const float maxCut = static_cast<float>(std::max(0, c.Int(kMaxCutDb)));
	const float baseGainDb = target - currentMeasuredLufs;

	const float nextGainDb = std::clamp(liveGainDb + deltaDb, -maxCut, maxBoost);
	const bool hitLimit = (std::abs(nextGainDb - liveGainDb) < 0.01f);

	liveGainDb = nextGainDb;
	currentManualTrimDb = std::clamp(liveGainDb - baseGainDb, -36.0f, 36.0f);
	AudioNorm::AudioHook::SetSongGainDb(liveGainDb, false);
	PublishTelemetry();

	SongEntry& entry = cache[currentSongKey];
	entry.measuredLufs = currentMeasuredLufs;
	entry.manualTrimDb = currentManualTrimDb;
	entry.songCoveragePct = 100;
	lastSavedSongCoveragePct = 100;
	SyncSinglePreviewLookup(currentSongKey, entry);
	QueueCacheSave();

	const std::string tag = hitLimit ? " (limit)" : " (manual)";
	ShowStatus(c, "Audio Norm: " + FormatDb(liveGainDb) + tag);
	LOG_INFO("(AudioNormalization) Manual trim for " << currentSongKey
		<< " -> " << FormatDb(liveGainDb) << tag << std::endl);
}

void AudioNormalizationMod::OpenResetPopup() {
	if (currentRawSongKey.empty())
		return;

	const std::string eventName = "Play_" + currentRawSongKey;
	Wwise::SoundEngine::ExecuteActionOnEvent(eventName.c_str(), AkActionOnEventType_Pause, 0x1234);
	pausedForPopup = true;

	popupOpen.store(true, std::memory_order_release);
}

void AudioNormalizationMod::CloseResetPopup(bool resumeAudio) {
	popupOpen.store(false, std::memory_order_release);

	if (pausedForPopup) {
		if (resumeAudio && !currentRawSongKey.empty()) {
			const std::string eventName = "Play_" + currentRawSongKey;
			Wwise::SoundEngine::ExecuteActionOnEvent(eventName.c_str(), AkActionOnEventType_Resume, 0x1234);
		}
		pausedForPopup = false;
	}
}

void AudioNormalizationMod::HandleMenuAction(const ModContext& c) {
	const auto action = static_cast<MenuAction>(menuAction.exchange(
		static_cast<int>(MenuAction::None), std::memory_order_acq_rel));

	if (action == MenuAction::None)
		return;

	if (action == MenuAction::ResetPreview) {
		ResetCurrentPreviewCache(c);
		return;
	}

	if (!inSong || currentSongKey.empty())
		return;

	if (action == MenuAction::NudgeUp) {
		ApplyManualNudge(c, 1.0f);
		return;
	}

	if (action == MenuAction::NudgeDown) {
		ApplyManualNudge(c, -1.0f);
		return;
	}

	if (action == MenuAction::ResetRestart) {
		RestartAndRemeasureSong(c);
	}
}

void AudioNormalizationMod::RestartAndRemeasureSong(const ModContext& c) {
	CloseResetPopup(true);

	auto found = cache.find(currentSongKey);
	if (found != cache.end()) {
		found->second.songCoveragePct = 0;
		found->second.manualTrimDb = 0.0f;
		found->second.measuredLufs = static_cast<float>(c.Int(kTargetLufs));
		if (found->second.previewBlocks == 0) {
			cache.erase(found);
			RemoveSinglePreviewLookup(currentSongKey);
		}
		else {
			SyncSinglePreviewLookup(currentSongKey, found->second);
		}
		QueueCacheSave();
	}

	songLocked = false;
	priorSongCoveragePct = 0;
	currentSongCoveragePct = 0;
	lastSavedSongCoveragePct = 0;
	liveGainDb = 0.0f;
	currentMeasuredLufs = static_cast<float>(c.Int(kTargetLufs));
	priorSongLufs = currentMeasuredLufs;
	currentManualTrimDb = 0.0f;
	lastGatedBlocks = 0;
	lastVisitedSlices = 0;
	lastRatioSampleBlocks = 0;
	wwiseGainSamples.clear();
	lastUpdateTick = std::chrono::steady_clock::now();
	PublishTelemetry();

	AudioNorm::AudioHook::SetSongGainDb(0.0f, true);
	AudioNorm::AudioHook::ResetSongMeter();

	if (!currentRawSongKey.empty()) {
		const std::string eventName = "Play_" + currentRawSongKey;
		Wwise::SoundEngine::SeekOnEvent(eventName.c_str(), 0x1234, static_cast<AkTimeMs>(0), false);
		SongTimer::SetGreyNoteTimer(0.0f);
	}

	ShowStatus(c, "Audio Norm: restarting & measuring...");
	LOG_INFO("(AudioNormalization) Reset and restarted " << currentSongKey << " for recalibration" << std::endl);
}

void AudioNormalizationMod::ResetCurrentPreviewCache(const ModContext& c) {
	if (inSong || activePreviewKey.empty())
		return;

	auto found = cache.find(activePreviewKey);
	if (found != cache.end()) {
		found->second.previewBlocks = 0;
		found->second.previewLufs = -28.0f;
		if (found->second.songCoveragePct == 0) {
			cache.erase(found);
			RemoveSinglePreviewLookup(activePreviewKey);
		}
		else {
			SyncSinglePreviewLookup(activePreviewKey, found->second);
		}
		QueueCacheSave();
	}

	AudioNorm::AudioHook::PreviewPlan plan;
	{
		std::lock_guard lock(previewLookupMutex);
		plan = BuildPreviewPlanLocked(activePreviewKey);
	}

	activePreviewGen = AudioNorm::AudioHook::BeginPreviewSong(plan);
	lastPreviewSnap = {};
	lastSavedPreviewBlocks = 0;
	activePreviewLockedLogged = false;
	ShowStatus(c, "Audio Norm: re-measuring preview...");
	LOG_INFO("(AudioNormalization) Reset preview cache for " << activePreviewKey << std::endl);
}

void AudioNormalizationMod::UpdateVisualizerHistory(const AudioNorm::AudioHook::LiveMeterSnapshot& live) {
	if (!historyInitialized) {
		historyOrigDb.fill(-60.0f);
		historyNormDb.fill(-60.0f);
		historyInitialized = true;
	}

	const uint64_t nowMs = GetTickCount64();
	const float orig = live.active ? live.originalLufs : -60.0f;
	const float norm = live.active ? live.normalizedLufs : -60.0f;

	if (orig >= peakHoldOrigDb) {
		peakHoldOrigDb = orig;
		peakHoldOrigUntilMs = nowMs + 900;
	}
	else if (nowMs > peakHoldOrigUntilMs) {
		peakHoldOrigDb = std::max(orig, peakHoldOrigDb - 0.35f);
	}

	if (norm >= peakHoldNormDb) {
		peakHoldNormDb = norm;
		peakHoldNormUntilMs = nowMs + 900;
	}
	else if (nowMs > peakHoldNormUntilMs) {
		peakHoldNormDb = std::max(norm, peakHoldNormDb - 0.35f);
	}

	if (lastHistorySampleMs == 0 || (nowMs - lastHistorySampleMs) >= 33) {
		lastHistorySampleMs = nowMs;
		historyOrigDb[historyHead] = orig;
		historyNormDb[historyHead] = norm;
		historyHead = (historyHead + 1) % kHistorySize;
	}
}

void AudioNormalizationMod::DrawVisualizerGraphic(float width, float graphHeight, bool compact) {
	const auto live = AudioNorm::AudioHook::ReadLiveMeter();
	UpdateVisualizerHistory(live);

	constexpr float kMinDb = -48.0f;
	constexpr float kMaxDb = 0.0f;
	const float targetDb = uiActiveTargetLufs.load(std::memory_order_relaxed);
	const float gainDb = live.active ? live.appliedGainDb : 0.0f;
	const bool cutting = gainDb < -0.15f;
	const bool boosting = gainDb > 0.15f;

	ImDrawList* draw = ImGui::GetWindowDrawList();

	const ImVec2 graphMin = ImGui::GetCursorScreenPos();
	const ImVec2 graphMax(graphMin.x + width, graphMin.y + graphHeight);
	ImGui::Dummy(ImVec2(width, graphHeight));

	draw->AddRectFilled(graphMin, graphMax, IM_COL32(16, 19, 24, 235), 4.0f);
	draw->AddRect(graphMin, graphMax, IM_COL32(65, 72, 85, 220), 4.0f);

	for (float refDb : { -36.0f, -24.0f, -12.0f }) {
		const float y = graphMax.y - DbToFraction(refDb, kMinDb, kMaxDb) * graphHeight;
		draw->AddLine(ImVec2(graphMin.x + 1.0f, y), ImVec2(graphMax.x - 1.0f, y), IM_COL32(255, 255, 255, 22), 1.0f);
	}

	draw->AddLine(ImVec2(graphMin.x + 1.0f, graphMin.y + 2.0f), ImVec2(graphMax.x - 1.0f, graphMin.y + 2.0f),
		IM_COL32(235, 70, 70, 120), 1.0f);

	const float targetY = graphMax.y - DbToFraction(targetDb, kMinDb, kMaxDb) * graphHeight;
	for (float x = graphMin.x + 2.0f; x < graphMax.x - 4.0f; x += 10.0f) {
		draw->AddLine(ImVec2(x, targetY), ImVec2(std::min(x + 5.0f, graphMax.x - 2.0f), targetY),
			IM_COL32(245, 200, 70, 195), 1.5f);
	}

	const float stepX = (width - 4.0f) / static_cast<float>(kHistorySize - 1);
	auto yForDb = [&](float db) {
		return graphMax.y - 2.0f - DbToFraction(db, kMinDb, kMaxDb) * (graphHeight - 4.0f);
	};

	const ImU32 colCutFill = IM_COL32(235, 75, 70, 62);
	const ImU32 colBoostFill = IM_COL32(65, 190, 245, 62);
	const ImU32 colOrigCut = IM_COL32(245, 110, 95, 220);
	const ImU32 colOrigBoost = IM_COL32(150, 165, 185, 185);
	const ImU32 colNorm = IM_COL32(75, 235, 155, 245);

	for (size_t i = 1; i < kHistorySize; ++i) {
		const size_t idx0 = (historyHead + i - 1) % kHistorySize;
		const size_t idx1 = (historyHead + i) % kHistorySize;

		const float o0 = historyOrigDb[idx0];
		const float o1 = historyOrigDb[idx1];
		const float n0 = historyNormDb[idx0];
		const float n1 = historyNormDb[idx1];

		if (o0 <= -58.0f && o1 <= -58.0f && n0 <= -58.0f && n1 <= -58.0f)
			continue;

		const float x0 = graphMin.x + 2.0f + stepX * static_cast<float>(i - 1);
		const float x1 = graphMin.x + 2.0f + stepX * static_cast<float>(i);
		const float yo0 = yForDb(o0);
		const float yo1 = yForDb(o1);
		const float yn0 = yForDb(n0);
		const float yn1 = yForDb(n1);

		const float diff0 = n0 - o0;
		const float diff1 = n1 - o1;
		if (diff0 * diff1 >= 0.0f && (std::abs(diff0) > 0.25f || std::abs(diff1) > 0.25f)) {
			const ImU32 fillCol = (diff0 + diff1 < 0.0f) ? colCutFill : colBoostFill;
			draw->AddQuadFilled(ImVec2(x0, yo0), ImVec2(x1, yo1), ImVec2(x1, yn1), ImVec2(x0, yn0), fillCol);
		}

		const ImU32 origCol = ((o0 + o1) * 0.5f > targetDb + 1.0f) ? colOrigCut : colOrigBoost;
		draw->AddLine(ImVec2(x0, yo0), ImVec2(x1, yo1), origCol, 1.5f);
		draw->AddLine(ImVec2(x0, yn0), ImVec2(x1, yn1), colNorm, 2.0f);
	}

	char targetBuf[32];
	std::snprintf(targetBuf, sizeof(targetBuf), "Target %.0f", targetDb);
	const float labelY = std::clamp(targetY - 14.0f, graphMin.y + 3.0f, graphMax.y - 16.0f);
	draw->AddText(ImVec2(graphMin.x + 5.0f, labelY), IM_COL32(245, 205, 80, 230), targetBuf);

	if (!compact) {
		draw->AddText(ImVec2(graphMax.x - 132.0f, graphMin.y + 4.0f), IM_COL32(235, 130, 120, 220), "Orig");
		draw->AddText(ImVec2(graphMax.x - 95.0f, graphMin.y + 4.0f), IM_COL32(75, 235, 155, 235), "Normalized");
	}

	ImGui::Spacing();

	const float labelWidth = compact ? 52.0f : 68.0f;
	const float barWidth = std::max(60.0f, width - labelWidth - 6.0f);
	const float barHeight = compact ? 9.0f : 11.0f;
	const float targetFrac = DbToFraction(targetDb, kMinDb, kMaxDb);

	auto drawLevelRow = [&](const char* label, float db, float peakDb, ImU32 fillCol) {
		const ImVec2 rowStart = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(width, barHeight + 3.0f));

		draw->AddText(ImVec2(rowStart.x, rowStart.y - 1.0f), IM_COL32(205, 212, 224, 230), label);

		const ImVec2 bMin(rowStart.x + labelWidth, rowStart.y + 1.0f);
		const ImVec2 bMax(bMin.x + barWidth, bMin.y + barHeight);
		draw->AddRectFilled(bMin, bMax, IM_COL32(24, 28, 35, 235), 2.5f);

		const float frac = DbToFraction(db, kMinDb, kMaxDb);
		if (frac > 0.005f) {
			draw->AddRectFilled(bMin, ImVec2(bMin.x + barWidth * frac, bMax.y), fillCol, 2.5f);
		}

		const float peakFrac = DbToFraction(peakDb, kMinDb, kMaxDb);
		if (peakFrac > 0.01f) {
			const float px = bMin.x + barWidth * peakFrac;
			draw->AddLine(ImVec2(px, bMin.y), ImVec2(px, bMax.y), IM_COL32(255, 255, 255, 220), 1.5f);
		}

		const float tx = bMin.x + barWidth * targetFrac;
		draw->AddLine(ImVec2(tx, bMin.y - 1.0f), ImVec2(tx, bMax.y + 1.0f), IM_COL32(245, 200, 70, 235), 1.5f);
	};

	const float curOrig = live.active ? live.originalLufs : -60.0f;
	const float curNorm = live.active ? live.normalizedLufs : -60.0f;
	const ImU32 origBarCol = (curOrig > targetDb + 1.5f)
	? IM_COL32(235, 85, 75, 235)
	: IM_COL32(125, 145, 170, 220);

	drawLevelRow(compact ? "Orig" : "Original", curOrig, peakHoldOrigDb, origBarCol);
	drawLevelRow(compact ? "Out" : "Current", curNorm, peakHoldNormDb, IM_COL32(70, 225, 150, 235));

	const ImVec2 gRow = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, barHeight + 4.0f));

	const char* actionLabel = cutting ? "Cut" : (boosting ? "Boost" : "Flat");
	const ImU32 actionTextCol = cutting
	? IM_COL32(245, 115, 100, 240)
	: (boosting ? IM_COL32(85, 205, 250, 240) : IM_COL32(180, 190, 205, 220));
	draw->AddText(ImVec2(gRow.x, gRow.y - 1.0f), actionTextCol, actionLabel);

	const ImVec2 gMin(gRow.x + labelWidth, gRow.y + 1.0f);
	const ImVec2 gMax(gMin.x + barWidth, gMin.y + barHeight);
	const float midX = gMin.x + barWidth * 0.5f;
	draw->AddRectFilled(gMin, gMax, IM_COL32(24, 28, 35, 235), 2.5f);

	const float normGain = std::clamp(gainDb / 24.0f, -1.0f, 1.0f);
	if (normGain < -0.005f) {
		const float xLeft = midX + normGain * (barWidth * 0.5f);
		draw->AddRectFilled(ImVec2(xLeft, gMin.y), ImVec2(midX, gMax.y), IM_COL32(235, 85, 75, 235), 2.0f);
	}
	else if (normGain > 0.005f) {
		const float xRight = midX + normGain * (barWidth * 0.5f);
		draw->AddRectFilled(ImVec2(midX, gMin.y), ImVec2(xRight, gMax.y), IM_COL32(65, 195, 245, 235), 2.0f);
	}

	draw->AddLine(ImVec2(midX, gMin.y - 1.0f), ImVec2(midX, gMax.y + 1.0f), IM_COL32(230, 235, 245, 220), 1.5f);

	char gainBuf[48];
	std::snprintf(gainBuf, sizeof(gainBuf), "%+.1f dB", gainDb);
	ImGui::TextColored(
		cutting ? ImVec4(0.96f, 0.45f, 0.40f, 1.0f)
		: (boosting ? ImVec4(0.35f, 0.82f, 0.98f, 1.0f) : ImVec4(0.75f, 0.80f, 0.86f, 1.0f)),
		"Gain: %s", gainBuf);

	if (live.limiterGrDb > 0.1f) {
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), "  [LIMIT -%.1f dB]", live.limiterGrDb);
	}
}

void AudioNormalizationMod::DrawResetPopup() {
	if (!popupOpen.load(std::memory_order_acquire))
		return;

	std::string yesKey;
	std::string noKey;
	std::string resetKey;
	{
		std::lock_guard lock(uiLabelMutex);
		yesKey = confirmKeyLabel;
		noKey = cancelKeyLabel;
		resetKey = resetKeyLabel;
	}

	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
	ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(450.0f, 0.0f), ImGuiCond_Always);

	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize
	| ImGuiWindowFlags_NoCollapse
	| ImGuiWindowFlags_NoMove
	| ImGuiWindowFlags_NoSavedSettings
	| ImGuiWindowFlags_NoInputs;

	if (ImGui::Begin("Reset Audio Normalization?", nullptr, flags)) {
		ImGui::TextWrapped(
			"Reset Audio Normalization for this song, restart from the beginning, and measure its volume automatically again?");
		ImGui::Spacing();
		ImGui::TextWrapped("Other songs in your library will not be affected.");
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::Spacing();

		ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.45f, 1.0f), "[%s]  Yes - Reset & Restart Song", yesKey.c_str());
		ImGui::Spacing();
		ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "[%s] or [%s]  No - Keep Current & Resume",
			resetKey.c_str(), noKey.c_str());
	}

	ImGui::End();
}

void AudioNormalizationMod::DrawLiveMeterOverlay() {
	if (!uiShowLiveMeterOverlay.load(std::memory_order_relaxed))
		return;

	if ((GetTickCount64() - lastF9WindowDrawMs.load(std::memory_order_relaxed)) < 150)
		return;

	const bool activeSong = uiInSong.load(std::memory_order_relaxed);
	const bool activePreview = uiInPreview.load(std::memory_order_relaxed);
	if (!activeSong && !activePreview)
		return;

	const ImGuiIO& io = ImGui::GetIO();
	constexpr float kWidth = 280.0f;
	ImGui::SetNextWindowPos(
		ImVec2(std::max(16.0f, io.DisplaySize.x - kWidth - 20.0f), std::max(16.0f, io.DisplaySize.y - 178.0f)),
		ImGuiCond_Always);
	ImGui::SetNextWindowBgAlpha(0.78f);

	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar
	| ImGuiWindowFlags_NoResize
	| ImGuiWindowFlags_NoMove
	| ImGuiWindowFlags_NoSavedSettings
	| ImGuiWindowFlags_NoInputs
	| ImGuiWindowFlags_AlwaysAutoResize;

	if (ImGui::Begin("##AudioNormLiveMeter", nullptr, flags)) {
		if (activeSong) {
			const bool locked = uiSongLocked.load(std::memory_order_relaxed);
			const uint32_t pct = uiSongCoveragePct.load(std::memory_order_relaxed);
			if (locked) {
				ImGui::TextDisabled("Audio Norm (Song - Saved)");
			}
			else {
				ImGui::TextDisabled("Audio Norm (Song - %u%%)", pct);
			}
		}
		else {
			const bool locked = uiPreviewLocked.load(std::memory_order_relaxed);
			const uint32_t blocks = uiPreviewBlocks.load(std::memory_order_relaxed);
			const uint32_t targetBlocks = std::max<uint32_t>(1, uiPreviewTargetBlocks.load(std::memory_order_relaxed));
			const int pct = locked ? 100 : static_cast<int>(std::min<uint32_t>(99, (blocks * 100) / targetBlocks));
			if (locked) {
				ImGui::TextDisabled("Audio Norm (Preview - Saved)");
			}
			else {
				ImGui::TextDisabled("Audio Norm (Preview - %d%%)", pct);
			}
		}

		DrawVisualizerGraphic(kWidth - 16.0f, 64.0f, true);
	}

	ImGui::End();
}

void AudioNormalizationMod::DrawMenuSection() {
	lastF9WindowDrawMs.store(GetTickCount64(), std::memory_order_relaxed);

	static bool placedWindow = false;
	if (!placedWindow) {
		const ImGuiIO& io = ImGui::GetIO();
		const float width = 400.0f;
		const float height = 315.0f;
		ImGui::SetWindowSize(ImVec2(width, height), ImGuiCond_Always);
		ImGui::SetWindowPos(ImVec2(
			std::max(20.0f, io.DisplaySize.x - width - 24.0f),
			std::max(20.0f, io.DisplaySize.y - height - 24.0f)), ImGuiCond_Always);
		placedWindow = true;
	}

	const float availWidth = std::max(240.0f, ImGui::GetContentRegionAvail().x);
	const bool keepOnScreen = uiShowLiveMeterOverlay.load(std::memory_order_relaxed);
	ImGui::TextDisabled("Overlay when F9 closed: %s", keepOnScreen ? "ON" : "OFF");

	if (uiInSong.load(std::memory_order_relaxed)) {
		const float lufs = uiMeasuredLufs.load(std::memory_order_relaxed);
		const float gain = uiGainDb.load(std::memory_order_relaxed);
		const bool locked = uiSongLocked.load(std::memory_order_relaxed);
		const uint32_t pct = uiSongCoveragePct.load(std::memory_order_relaxed);

		if (locked) {
			ImGui::Text("Song: Saved (100%%)  |  Avg: %.1f  |  Set: %+.1f dB", lufs, gain);
		}
		else {
			ImGui::Text("Song: %u%% learned  |  Avg: %.1f  |  Set: %+.1f dB", pct, lufs, gain);
		}
		ImGui::Spacing();
		DrawVisualizerGraphic(availWidth, 90.0f, false);
		ImGui::Spacing();

		if (ImGui::Button("-1 dB")) {
			menuAction.store(static_cast<int>(MenuAction::NudgeDown), std::memory_order_release);
		}
		ImGui::SameLine();
		if (ImGui::Button("+1 dB")) {
			menuAction.store(static_cast<int>(MenuAction::NudgeUp), std::memory_order_release);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset & Restart Song")) {
			menuAction.store(static_cast<int>(MenuAction::ResetRestart), std::memory_order_release);
		}
		return;
	}

	if (uiInPreview.load(std::memory_order_relaxed)) {
		const bool locked = uiPreviewLocked.load(std::memory_order_relaxed);
		const uint32_t blocks = uiPreviewBlocks.load(std::memory_order_relaxed);
		const uint32_t targetBlocks = std::max<uint32_t>(1, uiPreviewTargetBlocks.load(std::memory_order_relaxed));
		const int pct = locked ? 100 : static_cast<int>(std::min<uint32_t>(99, (blocks * 100) / targetBlocks));
		const float heardSec = static_cast<float>(blocks) * 0.02f;
		const float targetSec = static_cast<float>(targetBlocks) * 0.02f;
		const float lufs = uiPreviewLufs.load(std::memory_order_relaxed);

		if (locked) {
			ImGui::Text("Preview State: Saved (locked)  |  Avg: %.1f", lufs);
		}
		else {
			ImGui::Text("Preview: %d%% (%.1fs / %.1fs)  |  Avg: %.1f", pct, heardSec, targetSec, lufs);
		}

		ImGui::Spacing();
		DrawVisualizerGraphic(availWidth, 90.0f, false);
		ImGui::Spacing();

		if (ImGui::Button("Re-measure This Preview")) {
			menuAction.store(static_cast<int>(MenuAction::ResetPreview), std::memory_order_release);
		}
		return;
	}

	ImGui::TextDisabled("Load a song or browse the song list to see the live volume graph.");
}

void AudioNormalizationMod::ShowStatus(const ModContext& c, std::string message) {
	if (!c.IsOn(kShowHud))
		return;

	statusText = std::move(message);
	statusUntil = std::chrono::steady_clock::now() + kStatusDuration;
}

void AudioNormalizationMod::SyncHud(ModContext& c) {
	const bool visible = c.IsOn(kShowHud) && !statusText.empty() && std::chrono::steady_clock::now() < statusUntil;
	if (!visible) {
		statusText.clear();
	}

	Framework::HudText snapshot;
	snapshot.visible = visible;
	snapshot.text = statusText;
	c.Hud().Set(kHudId, { Framework::HudAnchor::BottomRight, 20 }, std::move(snapshot));
}

void AudioNormalizationMod::LoadCacheFromDisk() {
	cache.clear();
	if (cachePath.empty())
		return;

	std::ifstream in(cachePath);
	if (!in)
		return;

	std::string firstLine;
	if (!std::getline(in, firstLine))
		return;

	const bool isV4 = (firstLine.rfind(kCacheHeaderV4, 0) == 0);
	const bool isV3 = (firstLine.rfind(kCacheHeaderV3, 0) == 0);
	const bool isV2 = (firstLine.rfind(kCacheHeaderV2, 0) == 0);
	if (!isV4 && !isV3 && !isV2) {
		LOG_INFO("(AudioNormalization) Ignoring legacy v1 cache; songs will re-measure automatically" << std::endl);
		return;
	}

	std::string line;
	while (std::getline(in, line)) {
		if (line.empty() || line[0] == '#')
			continue;

		std::istringstream stream(line);
		stream.imbue(std::locale::classic());

		if (isV4) {
			std::string rawKey;
			uint32_t songCoveragePct = 0;
			float measuredLufs = -16.0f;
			float manualTrimDb = 0.0f;
			uint32_t previewBlocks = 0;
			float previewLufs = -28.0f;

			if (!(stream >> rawKey >> songCoveragePct >> measuredLufs >> manualTrimDb >> previewBlocks >> previewLufs))
				continue;

			const std::string key = NormalizeSongKey(rawKey);
			if (key.empty() || !std::isfinite(measuredLufs) || !std::isfinite(manualTrimDb) || !std::isfinite(previewLufs))
				continue;

			SongEntry entry;
			entry.songCoveragePct = std::min<uint32_t>(songCoveragePct, 100u);
			entry.measuredLufs = std::clamp(measuredLufs, -50.0f, 0.0f);
			entry.manualTrimDb = std::clamp(manualTrimDb, -36.0f, 36.0f);
			entry.previewBlocks = std::min(previewBlocks, kPreviewLockBlocks);
			entry.previewLufs = std::clamp(previewLufs, -55.0f, 0.0f);
			if (entry.songCoveragePct > 0 || entry.previewBlocks > 0) {
				cache[key] = entry;
			}
		}
		else if (isV3) {
			std::string rawKey;
			int hasSongInt = 0;
			float measuredLufs = -16.0f;
			float manualTrimDb = 0.0f;
			uint32_t previewBlocks = 0;
			float previewLufs = -28.0f;

			if (!(stream >> rawKey >> hasSongInt >> measuredLufs >> manualTrimDb >> previewBlocks >> previewLufs))
				continue;

			const std::string key = NormalizeSongKey(rawKey);
			if (key.empty() || !std::isfinite(measuredLufs) || !std::isfinite(manualTrimDb) || !std::isfinite(previewLufs))
				continue;

			SongEntry entry;
			if (hasSongInt != 0) {
				// Preserve manual trims as locked; mark older 25 s auto measurements as 20% so full playthroughs refine them.
				entry.songCoveragePct = (std::abs(manualTrimDb) > 0.01f) ? 100u : 20u;
			}
			entry.measuredLufs = std::clamp(measuredLufs, -50.0f, 0.0f);
			entry.manualTrimDb = std::clamp(manualTrimDb, -36.0f, 36.0f);
			entry.previewBlocks = std::min(previewBlocks, kPreviewLockBlocks);
			entry.previewLufs = std::clamp(previewLufs, -55.0f, 0.0f);
			if (entry.songCoveragePct > 0 || entry.previewBlocks > 0) {
				cache[key] = entry;
			}
		}
		else {
			std::string rawKey;
			float measuredLufs = 0.0f;
			float manualTrimDb = 0.0f;
			if (!(stream >> rawKey >> measuredLufs))
				continue;

			if (!(stream >> manualTrimDb)) {
				manualTrimDb = 0.0f;
			}

			const std::string key = NormalizeSongKey(rawKey);
			if (key.empty() || !std::isfinite(measuredLufs) || !std::isfinite(manualTrimDb))
				continue;

			SongEntry entry;
			entry.songCoveragePct = (std::abs(manualTrimDb) > 0.01f) ? 100u : 20u;
			entry.measuredLufs = std::clamp(measuredLufs, -50.0f, 0.0f);
			entry.manualTrimDb = std::clamp(manualTrimDb, -36.0f, 36.0f);
			cache[key] = entry;
		}
	}

	if (!isV4 && !cache.empty()) {
		LOG_INFO("(AudioNormalization) Migrated " << cache.size() << " songs to v4 whole-song cache" << std::endl);
		QueueCacheSave();
	}
	else {
		LOG_INFO("(AudioNormalization) Loaded " << cache.size() << " cached songs (v4)" << std::endl);
	}
}

void AudioNormalizationMod::QueueCacheSave() {
	{
		std::lock_guard lock(saveMutex);
		pendingSave = cache;
		hasPendingSave = true;
	}

	saveSignal.notify_one();
}

void AudioNormalizationMod::StartSaveWorker() {
	if (saveWorker.joinable())
		return;

	stopWorker = false;
	saveWorker = std::thread([this] { SaveWorkerLoop(); });
}

void AudioNormalizationMod::StopSaveWorker() {
	if (!saveWorker.joinable())
		return;

	{
		std::lock_guard lock(saveMutex);
		stopWorker = true;
	}

	saveSignal.notify_one();
	saveWorker.join();
}

void AudioNormalizationMod::SaveWorkerLoop() {
	for (;;) {
		CacheMap snapshot;

		{
			std::unique_lock lock(saveMutex);
			saveSignal.wait(lock, [this] { return stopWorker || hasPendingSave; });

			if (!hasPendingSave)
				break;

			snapshot = std::move(pendingSave);
			hasPendingSave = false;
		}

		if (cachePath.empty())
			continue;

		std::vector<std::pair<std::string, SongEntry>> sorted(snapshot.begin(), snapshot.end());
		std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
			return a.first < b.first;
		});

		std::filesystem::path tempPath = cachePath;
		tempPath += L".tmp";

		{
			std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
			if (!out)
				continue;

			out.imbue(std::locale::classic());
			out << std::fixed << std::setprecision(2);
			out << kCacheHeaderV4 << " (format: songKey songCoveragePct songLufs manualTrimDb previewBlocks previewLufs)\n";
			for (const auto& [key, entry] : sorted) {
				out << key << '\t'
				<< entry.songCoveragePct << '\t'
				<< entry.measuredLufs << '\t'
				<< entry.manualTrimDb << '\t'
				<< entry.previewBlocks << '\t'
				<< entry.previewLufs << '\n';
			}
		}

		std::error_code ec;
		std::filesystem::rename(tempPath, cachePath, ec);
		if (ec) {
			std::filesystem::remove(cachePath, ec);
			std::filesystem::rename(tempPath, cachePath, ec);
		}
	}
}

static Framework::ModRegistrar<AudioNormalizationMod> _audioNormalizationModReg;
