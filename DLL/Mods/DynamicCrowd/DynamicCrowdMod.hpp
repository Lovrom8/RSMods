#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "CrowdAudio.hpp"
#include "CrowdEngine.hpp"
#include "Framework/Framework.hpp"

class DynamicCrowdMod : public Framework::IMod {
public:
MOD_ID(DynamicCrowdMod)

Framework::SettingDefs Settings() const override;
bool IsEnabled(const Framework::ModContext& c) const override;

void OnInitialize(Framework::ModContext& c) override;
void OnShutdown(Framework::ModContext& c) override;
void OnEnabled(Framework::ModContext& c) override;
void OnDisabled(Framework::ModContext& c) override;
void OnSettingsChanged(Framework::ModContext& c) override;
void OnTick(Framework::ModContext& c) override;
void OnSongEnter(Framework::ModContext& c) override;
void OnSongTick(Framework::ModContext& c) override;
void OnSongExit(Framework::ModContext& c) override;

private:
void LoadPrefs();
void SavePrefs() const;
void RefreshPacks(const std::string& preferredPack);
void SelectPack(const std::string& packName, bool persist);
void ApplyMainSettings(const Framework::ModContext& c);
void ApplyPanelAudioSettings();
void PublishUiState();

void DrawPanels();
void DrawAudioPanel();
void DrawMeterPanel();
void DrawLiveHud();
void DrawGuitarHeroMeter(float posX, float posY, float winW, float winH, float s,
float animSec, DynamicCrowd::CrowdZone zone, bool highEnergy, const std::string& label);
void DrawRockBandMeter(float posX, float posY, float winW, float winH, float s,
float animSec, DynamicCrowd::CrowdZone zone, bool highEnergy, const std::string& label);

std::filesystem::path packsRoot;
std::filesystem::path prefsPath;
std::vector<std::string> availablePacks;
std::string activePackName;
std::string savedPackName = "GH_Arena";

DynamicCrowd::CrowdEngine engine;
DynamicCrowd::EngineConfig engineConfig{};

float masterVolGain = 0.70f;
bool inSong = false;
bool wasPausedRecently = false;
bool songEndHeckleFired = false;
float cachedSongLength = 0.0f;
float lastSongClock = -1.0f;
uint8_t lastGuitarNote = 0;
int32_t prevHitsForPluck = 0;
std::chrono::steady_clock::time_point lastGuitarPluckTime{};
std::chrono::steady_clock::time_point lastHitTime{};
std::chrono::steady_clock::time_point lastClockAdvance{};
std::chrono::steady_clock::time_point lastTickTime{};

mutable std::mutex uiMutex;
std::vector<std::string> uiPackNames;
std::string uiActivePack;
int uiBedCount = 0;
int uiStingerCount = 0;
std::string uiLastReaction;

std::string pendingPackSwitch;
bool pendingReloadPacks = false;
int pendingTestPool = -1;

// Two floating panels only: Audio & Behavior, and Crowd Meter.
std::atomic<bool> audioPanelOpen{ false };
std::atomic<bool> meterPanelOpen{ false };

// Main-settings state (kept under F9 -> Mod Settings -> Audio).
std::atomic<bool> uiShowHud{ false };
std::atomic<int> uiHudPosition{ 1 }; // 1=Highway Left, 2=Highway Right, 3=Bottom-Left, 4=Bottom-Right

// Panel-managed settings (persisted to RSMods\DynamicCrowd.ini).
std::atomic<int> uiBedVolPct{ 55 };
std::atomic<int> uiReactionVolPct{ 100 };
std::atomic<int> uiAggression{ 2 }; // 1=Chill, 2=Standard, 3=Brutal
std::atomic<bool> uiHeckles{ true };
std::atomic<int> uiHudStyle{ 0 };   // 0=Guitar Hero (Arched), 1=Rock Band (Vertical)
std::atomic<int> uiHudScalePct{ 100 };
std::atomic<int> uiHudOffsetX{ 0 };
std::atomic<int> uiHudOffsetY{ 0 };
std::atomic<bool> prefsDirty{ false };

// Live telemetry for panels & HUD.
std::atomic<bool> uiInSong{ false };
std::atomic<bool> uiSongActive{ false };
std::atomic<bool> uiHooked{ false };
std::atomic<float> uiEnergy{ 55.0f };
std::atomic<int> uiZone{ static_cast<int>(DynamicCrowd::CrowdZone::Neutral) };
std::atomic<bool> uiHighEnergy{ false };
std::atomic<int> uiStreak{ 0 };
std::atomic<int> uiWrongNotes{ 0 };
std::atomic<int> uiMissedNotes{ 0 };
std::atomic<float> uiReactionAge{ 999.0f };
std::atomic<float> uiSongTime{ 0.0f };
std::atomic<float> uiSongLength{ 0.0f };
std::atomic<float> uiOutroLeadSec{ 8.5f };

// Render-thread-only smoothing & menu preview state.
bool uiPreviewMeter = false;
float uiPreviewEnergy = 55.0f;
float hudDisplayEnergy = 55.0f;
uint64_t hudLastFrameMs = 0;
};