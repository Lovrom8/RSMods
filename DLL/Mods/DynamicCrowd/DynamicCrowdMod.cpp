#include "DynamicCrowdMod.hpp"
#include "GameState.hpp"
#include "MemUtil.hpp"
#include "Menu.hpp"
#include "Mods/GuitarSpeak.hpp"
#include "NoteData.h"
#include "SettingsMenu.hpp"
#include "SongSession.hpp"

#include <Windows.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

using Framework::ModContext;
using Framework::Numeric;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::Toggle;

namespace {

// Main settings visible under F9 -> Mod Settings -> Audio.
constexpr char kEnabled[]     = "DynamicCrowdEnabled";
constexpr char kMasterVol[]   = "DynamicCrowdVolume";
constexpr char kShowHud[]     = "DynamicCrowdShowHud";
constexpr char kHudPosition[] = "DynamicCrowdHudPosition";

constexpr char kPanelOverlayId[] = "dynamic-crowd-panels";
constexpr char kHudOverlayId[]   = "dynamic-crowd-hud";

constexpr float kPi = 3.14159265359f;
constexpr float kGaugeStartRad = 190.0f * (kPi / 180.0f);
constexpr float kGaugeEndRad   = -10.0f * (kPi / 180.0f);

float GaugeAngle(float t) {
return kGaugeStartRad + t * (kGaugeEndRad - kGaugeStartRad);
}

ImVec2 PolarPoint(ImVec2 center, float radius, float angleRad) {
return ImVec2(center.x + std::cos(angleRad) * radius, center.y - std::sin(angleRad) * radius);
}

void DrawArcBand(ImDrawList* dl, ImVec2 center, float rInner, float rOuter, float t0, float t1, int segments, ImU32 color) {
if (segments < 1 || t1 <= t0) return;
for (int i = 0; i < segments; ++i) {
const float a0 = GaugeAngle(t0 + (t1 - t0) * (static_cast<float>(i) / static_cast<float>(segments)));
const float a1 = GaugeAngle(t0 + (t1 - t0) * (static_cast<float>(i + 1) / static_cast<float>(segments)));
dl->AddQuadFilled(
PolarPoint(center, rInner, a0),
PolarPoint(center, rOuter, a0),
PolarPoint(center, rOuter, a1),
PolarPoint(center, rInner, a1),
color);
}
}

void DrawSectorFan(ImDrawList* dl, ImVec2 center, float radius, float t0, float t1, int segments, ImU32 color) {
if (segments < 1 || t1 <= t0) return;
for (int i = 0; i < segments; ++i) {
const float a0 = GaugeAngle(t0 + (t1 - t0) * (static_cast<float>(i) / static_cast<float>(segments)));
const float a1 = GaugeAngle(t0 + (t1 - t0) * (static_cast<float>(i + 1) / static_cast<float>(segments)));
dl->AddTriangleFilled(center, PolarPoint(center, radius, a0), PolarPoint(center, radius, a1), color);
}
}

void DrawStatusBulb(ImDrawList* dl, ImVec2 pos, float radius, bool lit, int r, int g, int b) {
dl->AddCircleFilled(pos, radius + 2.2f, IM_COL32(25, 28, 34, 235), 18);
if (lit) {
dl->AddCircleFilled(pos, radius * 2.15f, IM_COL32(r, g, b, 58), 20);
dl->AddCircleFilled(pos, radius * 1.48f, IM_COL32(r, g, b, 115), 20);
dl->AddCircleFilled(pos, radius, IM_COL32(r, g, b, 255), 18);
dl->AddCircleFilled(ImVec2(pos.x - radius * 0.28f, pos.y - radius * 0.28f), radius * 0.34f, IM_COL32(255, 255, 255, 215), 10);
} else {
dl->AddCircleFilled(pos, radius, IM_COL32(r / 4, g / 4, b / 4, 220), 18);
dl->AddCircleFilled(ImVec2(pos.x - radius * 0.25f, pos.y - radius * 0.25f), radius * 0.22f, IM_COL32(255, 255, 255, 45), 8);
}
dl->AddCircle(pos, radius + 1.0f, IM_COL32(150, 158, 170, 180), 18, 1.2f);
}

void DrawCenteredScaledText(ImDrawList* dl, float centerX, float pillTop, float pillH, float fontSize, float s,
const std::string& label, ImU32 color) {
ImFont* font = ImGui::GetFont();
const ImVec2 textSz = font ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label.c_str()) : ImGui::CalcTextSize(label.c_str());
const ImVec2 textPos(centerX - textSz.x * 0.5f, pillTop + (pillH - textSz.y) * 0.5f);
if (font) {
dl->AddText(font, fontSize, ImVec2(textPos.x + 1.4f * s, textPos.y + 1.4f * s), IM_COL32(0, 0, 0, 215), label.c_str());
dl->AddText(font, fontSize, textPos, color, label.c_str());
} else {
dl->AddText(ImVec2(textPos.x + 1.0f, textPos.y + 1.0f), IM_COL32(0, 0, 0, 215), label.c_str());
dl->AddText(textPos, color, label.c_str());
}
}

const char* HudPositionLabel(int pos) {
switch (pos) {
case 1: return "Highway Left";
case 2: return "Highway Right";
case 3: return "Bottom-Left";
case 4: return "Bottom-Right";
default: return "Highway Left";
}
}

bool DirectoryHasCrowdPacks(const std::filesystem::path& root) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec))
                return false;
        for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
                if (entry.is_directory(ec))
                        return true;
        }
        return false;
}

std::filesystem::path ResolveCrowdPacksDir(const std::filesystem::path& rsDir) {
        const auto primary = rsDir / L"CrowdPacks";
        if (DirectoryHasCrowdPacks(primary))
                return primary;

        wchar_t modBuf[MAX_PATH]{};
        HMODULE hSelf = nullptr;
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&ResolveCrowdPacksDir), &hSelf) && hSelf) {
                if (GetModuleFileNameW(hSelf, modBuf, MAX_PATH) > 0) {
                        std::filesystem::path dir = std::filesystem::path(modBuf).parent_path();
                        for (int depth = 0; depth < 5 && !dir.empty(); ++depth) {
                                const std::filesystem::path candidates[] = {
                                        dir / L"RSMods" / L"CrowdPacks",
                                        dir / L"CrowdPacks",
                                        dir / L"ExternalMods" / L"DynamicCrowd" / L"CrowdPacks",
                                        dir / L"DLL" / L"ExternalMods" / L"DynamicCrowd" / L"CrowdPacks",
                                };
                                for (const auto& candidate : candidates) {
                                        if (DirectoryHasCrowdPacks(candidate))
                                                return candidate;
                                }
                                dir = dir.parent_path();
                        }
                }
        }
        return primary;
}
std::filesystem::path ResolveRsModsDir() {
std::wstring buf(MAX_PATH, L'\0');
const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
if (len == 0) return {};
buf.resize(len);
return std::filesystem::path(buf).parent_path() / L"RSMods";
}

bool IsPausedOrPracticeMenu(const std::string& menu) {
if (GameState::Menus::IsInLearnASongPauseModes()) return true;
if (GameState::Menus::IsInPreSongTuner()) return true;
if (menu.find("Pause") != std::string::npos) return true;
if (menu.find("RiffRepeater") != std::string::npos) return true;
if (menu == "MixerMenu" || menu == "HelpList") return true;
return false;
}

bool IsResultsOrSummaryMenu(const std::string& menu) {
if (GameState::Menus::IsInScoreMenus()) return true;
if (menu.find("Summary") != std::string::npos || menu.find("Score") != std::string::npos || menu.find("Review") != std::string::npos)
return true;
return false;
}

bool TryReadSongLength(float& outLength) {
constexpr uintptr_t kSongLengthOffset = 0x148;
uintptr_t chart = SongSession::GetChart(0);
if (!chart) {
const uintptr_t game = SongSession::GetActiveGamePointer();
if (game && SongSession::IsSongPlayer(SongSession::ReadPointer(game, 0))) {
chart = SongSession::ReadPointer(game, 0x78);
}
}
if (!chart || chart > UINTPTR_MAX - kSongLengthOffset) return false;

float seconds = 0.0f;
if (!MemUtil::TryRead(chart + kSongLengthOffset, seconds)) return false;
if (!std::isfinite(seconds) || seconds <= 5.0f || seconds > 7200.0f) return false;
outLength = seconds;
return true;
}

bool TryReadNoteTotals(int32_t& outHits, int32_t& outMisses) {
const uintptr_t player = SongSession::GetCurrentPlayerPointer();
if (!player) return false;
const bool scoreAttack = SongSession::IsScoreAttackPlayer(player);
const uintptr_t data = SongSession::GetNoteDataForPlayer(player, scoreAttack);
if (!data) return false;

__try {
if (scoreAttack) {
const auto* n = reinterpret_cast<const ScoreAttackNoteData*>(data);
outHits = n->getTotalHits();
outMisses = n->getTotalMisses();
} else {
const auto* n = reinterpret_cast<const LearnASongNoteData*>(data);
outHits = n->getTotalHits();
outMisses = n->getTotalMisses();
}
return outHits >= 0 && outMisses >= 0 && outHits < 100000 && outMisses < 100000;
} __except (EXCEPTION_EXECUTE_HANDLER) {
return false;
}
}

bool IsValidGuitarNote(uint8_t note) {
return note != GuitarSpeak::noNote && note != GuitarSpeak::endOfNote && note < 96;
}

DynamicCrowd::CrowdZone ZoneForEnergy(float e) {
if (e < 28.0f) return DynamicCrowd::CrowdZone::Danger;
if (e < 45.0f) return DynamicCrowd::CrowdZone::Poor;
if (e < 68.0f) return DynamicCrowd::CrowdZone::Neutral;
return DynamicCrowd::CrowdZone::Good;
}

const char* ZoneLabel(DynamicCrowd::CrowdZone z) {
switch (z) {
case DynamicCrowd::CrowdZone::Danger:  return "DANGER!";
case DynamicCrowd::CrowdZone::Poor:    return "RESTLESS";
case DynamicCrowd::CrowdZone::Neutral: return "NEUTRAL";
case DynamicCrowd::CrowdZone::Good:    return "YOU ROCK!";
}
return "NEUTRAL";
}

ImVec4 ZoneColor(DynamicCrowd::CrowdZone z) {
switch (z) {
case DynamicCrowd::CrowdZone::Danger:  return ImVec4(0.98f, 0.24f, 0.20f, 1.0f);
case DynamicCrowd::CrowdZone::Poor:    return ImVec4(0.98f, 0.72f, 0.18f, 1.0f);
case DynamicCrowd::CrowdZone::Neutral: return ImVec4(0.95f, 0.84f, 0.28f, 1.0f);
case DynamicCrowd::CrowdZone::Good:    return ImVec4(0.24f, 0.94f, 0.40f, 1.0f);
}
return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
}

void TriggerReaction(DynamicCrowd::CrowdPool pool) {
using DynamicCrowd::CrowdPool;
if (pool == CrowdPool::BooBurst || pool == CrowdPool::CheerBurst || pool == CrowdPool::SoloScream) {
DynamicCrowd::Audio::TriggerLayered(pool, 2, 1.0f);
} else {
DynamicCrowd::Audio::TriggerPool(pool, 1.0f);
}
}

float ComputeOutroStinksLeadSec() {
float dur = DynamicCrowd::Audio::GetPoolMaxDurationSec(DynamicCrowd::CrowdPool::OutroStinks);
if (dur <= 0.0f) dur = DynamicCrowd::Audio::GetPoolMaxDurationSec(DynamicCrowd::CrowdPool::Heckle);
if (dur <= 0.0f) dur = 7.0f;
return dur + 1.5f;
}

std::string TrimStr(std::string s) {
auto isWs = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
while (!s.empty() && isWs(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
while (!s.empty() && isWs(static_cast<unsigned char>(s.back()))) s.pop_back();
return s;
}

} // namespace

// Clean main settings: Master Volume, optional Crowd Meter (off by default), and Meter Position.
// Two dedicated panels handle Audio & Behavior and Crowd Meter setup.
SettingDefs DynamicCrowdMod::Settings() const {
return {
Toggle(kEnabled, "Dynamic Crowd")
.Default("on")
.Hint("Adds a Guitar Hero-style reactive concert crowd. Open Audio & Behavior for mix, toughness, packs, and reaction auditioning.")
.Heading(Framework::SettingHeading::Audio),
Numeric(kMasterVol, "Crowd Master Volume (%)")
.Hint("Overall loudness of the dynamic crowd mix.")
.Default("70")
.Range(0, 150)
.WithVisibleWhen(kEnabled),
Toggle(kShowHud, "Show Crowd Meter")
.Default("off")
.Hint("Shows an optional Guitar Hero or Rock Band crowd meter while playing (off by default). Open Crowd Meter to switch styles and adjust size or offsets.")
.WithVisibleWhen(kEnabled),
Numeric(kHudPosition, "Crowd Meter Position (1=Highway Left, 2=Highway Right, 3=BL, 4=BR)")
.Hint("Where the Crowd Meter sits: 1 = Highway Left (above fretboard, left of track), 2 = Highway Right, 3 = Bottom-Left, 4 = Bottom-Right.")
.Default("1")
.Range(1, 4)
.WithVisibleWhen(kShowHud),
};
}

bool DynamicCrowdMod::IsEnabled(const ModContext& c) const {
return c.IsOn(kEnabled);
}

void DynamicCrowdMod::OnInitialize(ModContext& c) {
const auto rsDir = ResolveRsModsDir();
packsRoot = ResolveCrowdPacksDir(rsDir);
prefsPath = rsDir / L"DynamicCrowd.ini";
lastTickTime = std::chrono::steady_clock::now();
LoadPrefs();

SettingsMenu::RegisterSettingButton(kEnabled, "Audio & Behavior", [this]() {
audioPanelOpen.store(!audioPanelOpen.load(std::memory_order_relaxed), std::memory_order_relaxed);
}, true);

SettingsMenu::RegisterSettingButton(kShowHud, "Crowd Meter", [this]() {
meterPanelOpen.store(!meterPanelOpen.load(std::memory_order_relaxed), std::memory_order_relaxed);
}, true);

c.Menu().RegisterOverlay(kPanelOverlayId, 995, [this]() { DrawPanels(); });
c.Menu().RegisterOverlay(kHudOverlayId, 26, [this]() { DrawLiveHud(); });
}

void DynamicCrowdMod::OnShutdown(ModContext&) {
if (prefsDirty.exchange(false, std::memory_order_acq_rel)) {
SavePrefs();
}
DynamicCrowd::Audio::UnloadPack();
}

void DynamicCrowdMod::OnEnabled(ModContext& c) {
DynamicCrowd::Audio::InstallHook();
LoadPrefs();
ApplyMainSettings(c);
ApplyPanelAudioSettings();
DynamicCrowd::Audio::SetMasterEnabled(true);
DynamicCrowd::Audio::SetBedsActive(false);

RefreshPacks(savedPackName);
PublishUiState();
}

void DynamicCrowdMod::OnDisabled(ModContext&) {
inSong = false;
DynamicCrowd::Audio::SetBedsActive(false);
DynamicCrowd::Audio::StopAllOneShots();
DynamicCrowd::Audio::SetMasterEnabled(false);
uiInSong.store(false, std::memory_order_relaxed);
uiSongActive.store(false, std::memory_order_relaxed);
}

void DynamicCrowdMod::OnSettingsChanged(ModContext& c) {
ApplyMainSettings(c);
ApplyPanelAudioSettings();
}

void DynamicCrowdMod::LoadPrefs() {
std::ifstream in(prefsPath);
if (!in.is_open()) return;

std::string line;
while (std::getline(in, line)) {
const size_t eq = line.find('=');
if (eq == std::string::npos) continue;
const std::string k = TrimStr(line.substr(0, eq));
const std::string v = TrimStr(line.substr(eq + 1));
if (k.empty() || k[0] == '#') continue;

try {
if (k == "BedVolume")           uiBedVolPct.store(std::clamp(std::stoi(v), 0, 150), std::memory_order_relaxed);
else if (k == "ReactionVolume") uiReactionVolPct.store(std::clamp(std::stoi(v), 0, 150), std::memory_order_relaxed);
else if (k == "Aggression")     uiAggression.store(std::clamp(std::stoi(v), 1, 3), std::memory_order_relaxed);
else if (k == "Heckles")        uiHeckles.store(v == "1" || v == "true" || v == "on", std::memory_order_relaxed);
else if (k == "HudStyle")       uiHudStyle.store(std::clamp(std::stoi(v), 0, 1), std::memory_order_relaxed);
else if (k == "HudScale")       uiHudScalePct.store(std::clamp(std::stoi(v), 60, 200), std::memory_order_relaxed);
else if (k == "HudOffsetX")     uiHudOffsetX.store(std::clamp(std::stoi(v), -30, 30), std::memory_order_relaxed);
else if (k == "HudOffsetY")     uiHudOffsetY.store(std::clamp(std::stoi(v), -30, 30), std::memory_order_relaxed);
else if (k == "Pack" && !v.empty()) savedPackName = v;
} catch (...) {
}
}
}

void DynamicCrowdMod::SavePrefs() const {
if (prefsPath.empty()) return;
std::error_code ec;
std::filesystem::create_directories(prefsPath.parent_path(), ec);
std::ofstream out(prefsPath, std::ios::trunc);
if (!out.is_open()) return;

out << "# Dynamic Crowd panel settings\n"
<< "Pack=" << (activePackName.empty() ? savedPackName : activePackName) << "\n"
<< "BedVolume=" << uiBedVolPct.load(std::memory_order_relaxed) << "\n"
<< "ReactionVolume=" << uiReactionVolPct.load(std::memory_order_relaxed) << "\n"
<< "Aggression=" << uiAggression.load(std::memory_order_relaxed) << "\n"
<< "Heckles=" << (uiHeckles.load(std::memory_order_relaxed) ? 1 : 0) << "\n"
<< "HudStyle=" << uiHudStyle.load(std::memory_order_relaxed) << "\n"
<< "HudScale=" << uiHudScalePct.load(std::memory_order_relaxed) << "\n"
<< "HudOffsetX=" << uiHudOffsetX.load(std::memory_order_relaxed) << "\n"
<< "HudOffsetY=" << uiHudOffsetY.load(std::memory_order_relaxed) << "\n";
}

void DynamicCrowdMod::ApplyMainSettings(const ModContext& c) {
masterVolGain = static_cast<float>(std::clamp(c.Int(kMasterVol), 0, 150)) / 100.0f;
uiShowHud.store(c.IsOn(kShowHud), std::memory_order_relaxed);
uiHudPosition.store(std::clamp(c.Int(kHudPosition), 1, 4), std::memory_order_relaxed);
}

void DynamicCrowdMod::ApplyPanelAudioSettings() {
const float beds  = static_cast<float>(std::clamp(uiBedVolPct.load(std::memory_order_relaxed), 0, 150)) / 100.0f;
const float react = static_cast<float>(std::clamp(uiReactionVolPct.load(std::memory_order_relaxed), 0, 150)) / 100.0f;
DynamicCrowd::Audio::SetGains(masterVolGain, beds, react);

engineConfig.aggression = std::clamp(uiAggression.load(std::memory_order_relaxed), 1, 3);
engineConfig.hecklesEnabled = uiHeckles.load(std::memory_order_relaxed);
}

void DynamicCrowdMod::RefreshPacks(const std::string& preferredPack) {
availablePacks = DynamicCrowd::Audio::DiscoverPacks(packsRoot);
if (availablePacks.empty()) {
LOG_WARNING("(DynamicCrowd) No crowd packs found in " << packsRoot.string() << std::endl);
PublishUiState();
return;
}

std::string target = preferredPack;
auto it = std::find(availablePacks.begin(), availablePacks.end(), target);
if (it == availablePacks.end()) {
auto arenaIt = std::find(availablePacks.begin(), availablePacks.end(), std::string("GH_Arena"));
target = (arenaIt != availablePacks.end()) ? *arenaIt : availablePacks.front();
}
SelectPack(target, false);
}

void DynamicCrowdMod::SelectPack(const std::string& packName, bool persist) {
if (packName.empty()) return;
const auto dir = packsRoot / packName;
std::error_code ec;
if (!std::filesystem::exists(dir, ec)) return;

const auto summary = DynamicCrowd::Audio::LoadPack(dir);
if (summary.loaded) {
activePackName = summary.name;
savedPackName = summary.name;
if (persist) SavePrefs();
}
PublishUiState();
}

void DynamicCrowdMod::OnTick(ModContext&) {
DynamicCrowd::Audio::LogStatus();
uiHooked.store(DynamicCrowd::Audio::IsHooked(), std::memory_order_relaxed);

if (prefsDirty.exchange(false, std::memory_order_acq_rel)) {
ApplyPanelAudioSettings();
SavePrefs();
}

if (!inSong && IsResultsOrSummaryMenu(GameState::GetCurrentMenu())) {
DynamicCrowd::Audio::StopAllOneShots();
}

std::string packToSwitch;
bool reload = false;
int testPool = -1;
{
std::lock_guard lock(uiMutex);
if (!pendingPackSwitch.empty()) {
packToSwitch = std::move(pendingPackSwitch);
pendingPackSwitch.clear();
}
reload = pendingReloadPacks;
pendingReloadPacks = false;
testPool = pendingTestPool;
pendingTestPool = -1;
}

if (reload) {
RefreshPacks(activePackName.empty() ? savedPackName : activePackName);
} else if (!packToSwitch.empty() && packToSwitch != activePackName) {
SelectPack(packToSwitch, true);
}

if (testPool >= 0 && testPool < static_cast<int>(DynamicCrowd::CrowdPool::Count)) {
TriggerReaction(static_cast<DynamicCrowd::CrowdPool>(testPool));
}
}

void DynamicCrowdMod::OnSongEnter(ModContext&) {
inSong = true;
wasPausedRecently = false;
songEndHeckleFired = false;
cachedSongLength = 0.0f;
lastSongClock = -1.0f;
lastGuitarNote = GuitarSpeak::noNote;
prevHitsForPluck = 0;
lastClockAdvance = std::chrono::steady_clock::now();
lastTickTime = lastClockAdvance;
lastGuitarPluckTime = {};
lastHitTime = {};
engine.ResetForSong();
DynamicCrowd::Audio::StopAllOneShots();
DynamicCrowd::Audio::SetBedWeights(engine.ComputeBedWeights());
DynamicCrowd::Audio::SetBedsActive(false);
uiInSong.store(true, std::memory_order_relaxed);
uiSongActive.store(false, std::memory_order_relaxed);
PublishUiState();
}

void DynamicCrowdMod::OnSongTick(ModContext&) {
const auto now = std::chrono::steady_clock::now();
const float dt = std::chrono::duration<float>(now - lastTickTime).count();
lastTickTime = now;

const std::string menu = GameState::GetCurrentMenu();
const bool menuPaused = IsPausedOrPracticeMenu(menu);
if (menuPaused) wasPausedRecently = true;

float songTime = 0.0f;
const bool hasTime = !menuPaused
&& !GameState::Menus::IsInSongModeWithoutSong()
&& SongSession::TryGetSongTime(songTime);

bool clockAdvancing = false;
if (hasTime) {
if (lastSongClock < 0.0f || std::abs(songTime - lastSongClock) > 0.001f) {
lastSongClock = songTime;
lastClockAdvance = now;
clockAdvancing = true;
wasPausedRecently = false;
} else {
const float stalledSec = std::chrono::duration<float>(now - lastClockAdvance).count();
clockAdvancing = (stalledSec < 0.40f);
}
}

int32_t hits = 0, misses = 0;
const bool haveNotes = clockAdvancing && TryReadNoteTotals(hits, misses);
const bool playing = clockAdvancing && haveNotes && songTime > 0.01f;

DynamicCrowd::Audio::SetBedsActive(playing);
uiSongActive.store(playing, std::memory_order_relaxed);

if (playing) {
if (songTime < 2.5f && songEndHeckleFired) {
songEndHeckleFired = false;
}
if (cachedSongLength <= 0.0f) {
TryReadSongLength(cachedSongLength);
}

const uint8_t curNote = GuitarSpeak::GetCurrentNote();
if (IsValidGuitarNote(curNote) && curNote != lastGuitarNote) {
lastGuitarPluckTime = now;
}
lastGuitarNote = curNote;

if (hits > prevHitsForPluck) {
lastHitTime = now;
}
prevHitsForPluck = hits;

const float sincePluck = (lastGuitarPluckTime.time_since_epoch().count() > 0)
? std::chrono::duration<float>(now - lastGuitarPluckTime).count() : 99.0f;
const float sinceHit = (lastHitTime.time_since_epoch().count() > 0)
? std::chrono::duration<float>(now - lastHitTime).count() : 99.0f;
const bool holdingWrongPitch = IsValidGuitarNote(curNote) && (sinceHit > 0.28f);
const bool wrongNoteDetected = ((sincePluck <= 0.40f) && (lastGuitarPluckTime >= lastHitTime)) || holdingWrongPitch;

const auto triggers = engine.Update(dt, songTime, hits, misses, true, wrongNoteDetected, engineConfig);
DynamicCrowd::Audio::SetBedWeights(engine.ComputeBedWeights());

const float leadSec = ComputeOutroStinksLeadSec();
if (!songEndHeckleFired && !wasPausedRecently && engineConfig.hecklesEnabled
&& cachedSongLength > 0.0f && songTime > 5.0f && engine.HasEnoughNotesForOutro()) {
const float remaining = cachedSongLength - songTime;
if (remaining <= leadSec && remaining > 0.25f && engine.Energy() <= 2.0f) {
songEndHeckleFired = true;
DynamicCrowd::Audio::StopAllOneShots();
if (!DynamicCrowd::Audio::TriggerPool(DynamicCrowd::CrowdPool::OutroStinks, 1.08f)) {
DynamicCrowd::Audio::TriggerPool(DynamicCrowd::CrowdPool::Heckle, 1.08f);
}
LOG_INFO("(DynamicCrowd) Fired 0% song-end heckler with " << remaining
<< "s remaining (lead=" << leadSec << "s, songLen=" << cachedSongLength << "s)" << std::endl);
}
}

for (const auto pool : triggers) {
if (songEndHeckleFired && (pool == DynamicCrowd::CrowdPool::BooBurst
|| pool == DynamicCrowd::CrowdPool::Heckle
|| pool == DynamicCrowd::CrowdPool::ToBad)) {
continue;
}
TriggerReaction(pool);
}
}

PublishUiState();
}

void DynamicCrowdMod::OnSongExit(ModContext&) {
inSong = false;
DynamicCrowd::Audio::SetBedsActive(false);
uiInSong.store(false, std::memory_order_relaxed);
uiSongActive.store(false, std::memory_order_relaxed);

const std::string menu = GameState::GetCurrentMenu();
if (IsResultsOrSummaryMenu(menu)) {
DynamicCrowd::Audio::StopAllOneShots();
PublishUiState();
return;
}

if (songEndHeckleFired) {
PublishUiState();
return;
}

const auto outro = engine.EvaluateSongEnd(wasPausedRecently, engineConfig.hecklesEnabled);
if (outro != DynamicCrowd::CrowdPool::Count && outro != DynamicCrowd::CrowdPool::OutroStinks) {
DynamicCrowd::Audio::TriggerPool(outro, 1.05f);
} else {
DynamicCrowd::Audio::StopAllOneShots();
}
PublishUiState();
}

void DynamicCrowdMod::PublishUiState() {
const auto snap = engine.Snapshot();
const auto pack = DynamicCrowd::Audio::CurrentPackSummary();

uiEnergy.store(snap.energy, std::memory_order_relaxed);
uiZone.store(static_cast<int>(snap.zone), std::memory_order_relaxed);
uiHighEnergy.store(snap.inSolo, std::memory_order_relaxed);
uiStreak.store(snap.currentStreak, std::memory_order_relaxed);
uiWrongNotes.store(snap.wrongNotes, std::memory_order_relaxed);
uiMissedNotes.store(snap.missedNotes, std::memory_order_relaxed);
uiReactionAge.store(snap.lastReactionAgeSec, std::memory_order_relaxed);
uiSongTime.store(std::max(0.0f, lastSongClock), std::memory_order_relaxed);
uiSongLength.store(cachedSongLength, std::memory_order_relaxed);
uiOutroLeadSec.store(ComputeOutroStinksLeadSec(), std::memory_order_relaxed);

std::lock_guard lock(uiMutex);
uiPackNames = availablePacks;
uiActivePack = activePackName;
uiBedCount = pack.bedCount;
uiStingerCount = pack.stingerCount;
uiLastReaction = snap.lastReaction;
}

void DynamicCrowdMod::DrawPanels() {
if (!Menu::menuEnabled) return;
if (audioPanelOpen.load(std::memory_order_relaxed)) DrawAudioPanel();
if (meterPanelOpen.load(std::memory_order_relaxed)) DrawMeterPanel();
}

void DynamicCrowdMod::DrawAudioPanel() {
bool open = true;
ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f), ImGuiCond_FirstUseEver);
if (ImGui::Begin("Dynamic Crowd: Audio & Behavior", &open)) {
const bool hooked = uiHooked.load(std::memory_order_relaxed);
ImGui::Text("Audio Hook:");
ImGui::SameLine();
ImGui::TextColored(hooked ? ImVec4(0.30f, 0.90f, 0.40f, 1.0f) : ImVec4(0.95f, 0.35f, 0.30f, 1.0f),
hooked ? "Connected (Wwise Post-Mix)" : "Not Hooked");

std::vector<std::string> packs;
std::string currentPack, reaction;
int beds = 0, stingers = 0;
{
std::lock_guard lock(uiMutex);
packs = uiPackNames;
currentPack = uiActivePack;
beds = uiBedCount;
stingers = uiStingerCount;
reaction = uiLastReaction;
}

ImGui::Text("Active Pack: %s (%d beds, %d stingers)",
currentPack.empty() ? "None" : currentPack.c_str(), beds, stingers);

ImGui::Separator();
bool changed = false;
ImGui::PushItemWidth(190.0f);
int bedVol = uiBedVolPct.load(std::memory_order_relaxed);
if (ImGui::SliderInt("Ambient Crowd Beds (%)", &bedVol, 0, 150)) {
uiBedVolPct.store(bedVol, std::memory_order_relaxed);
changed = true;
}
int reactVol = uiReactionVolPct.load(std::memory_order_relaxed);
if (ImGui::SliderInt("Reactions & Stingers (%)", &reactVol, 0, 150)) {
uiReactionVolPct.store(reactVol, std::memory_order_relaxed);
changed = true;
}
ImGui::PopItemWidth();

ImGui::Spacing();
ImGui::TextUnformatted("Crowd Toughness:");
int aggr = uiAggression.load(std::memory_order_relaxed);
if (ImGui::RadioButton("Chill", &aggr, 1))    { uiAggression.store(1, std::memory_order_relaxed); changed = true; }
ImGui::SameLine();
if (ImGui::RadioButton("Standard", &aggr, 2)) { uiAggression.store(2, std::memory_order_relaxed); changed = true; }
ImGui::SameLine();
if (ImGui::RadioButton("Brutal", &aggr, 3))   { uiAggression.store(3, std::memory_order_relaxed); changed = true; }

bool heckles = uiHeckles.load(std::memory_order_relaxed);
if (ImGui::Checkbox("Enable Rare Heckles (0% & Song End)", &heckles)) {
uiHeckles.store(heckles, std::memory_order_relaxed);
changed = true;
}

if (changed) prefsDirty.store(true, std::memory_order_release);

ImGui::Separator();
ImGui::TextUnformatted("Crowd Pack:");
if (!packs.empty()) {
for (size_t i = 0; i < packs.size(); ++i) {
if (i > 0) ImGui::SameLine();
const bool selected = (packs[i] == currentPack);
if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.28f, 1.0f));
if (ImGui::Button(packs[i].c_str())) {
std::lock_guard lock(uiMutex);
pendingPackSwitch = packs[i];
}
if (selected) ImGui::PopStyleColor();
}
ImGui::SameLine();
if (ImGui::Button("Rescan")) {
std::lock_guard lock(uiMutex);
pendingReloadPacks = true;
}
} else {
ImGui::TextColored(ImVec4(0.95f, 0.70f, 0.25f, 1.0f), "No packs found in RSMods\\CrowdPacks\\");
if (ImGui::Button("Rescan CrowdPacks")) {
std::lock_guard lock(uiMutex);
pendingReloadPacks = true;
}
}

ImGui::Separator();
const float energy = uiEnergy.load(std::memory_order_relaxed);
const auto zone = static_cast<DynamicCrowd::CrowdZone>(uiZone.load(std::memory_order_relaxed));
ImGui::Text("Crowd Energy: %.0f / 100  (%s)", energy, ZoneLabel(zone));
ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ZoneColor(zone));
ImGui::ProgressBar(energy / 100.0f, ImVec2(-1.0f, 14.0f), "");
ImGui::PopStyleColor();
ImGui::Text("Wrong: %d  |  Missed: %d", uiWrongNotes.load(std::memory_order_relaxed), uiMissedNotes.load(std::memory_order_relaxed));

const float songLen = uiSongLength.load(std::memory_order_relaxed);
const float leadSec = uiOutroLeadSec.load(std::memory_order_relaxed);
if (songLen > 0.0f) {
ImGui::Text("Song: %.0fs / %.0fs  (0%% Heckle: last %.1fs)",
uiSongTime.load(std::memory_order_relaxed), songLen, leadSec);
} else {
ImGui::Text("0%% Song-End Heckle Window: last %.1fs", leadSec);
}
if (!reaction.empty()) {
ImGui::Text("Last Reaction: %s", reaction.c_str());
}

ImGui::Separator();
ImGui::TextUnformatted("Audition Reactions:");
auto testBtn = [this](const char* label, DynamicCrowd::CrowdPool pool) {
if (ImGui::Button(label)) {
std::lock_guard lock(uiMutex);
pendingTestPool = static_cast<int>(pool);
}
};
testBtn("Intro", DynamicCrowd::CrowdPool::Intro); ImGui::SameLine();
testBtn("Boo", DynamicCrowd::CrowdPool::BooBurst); ImGui::SameLine();
testBtn("Heckle", DynamicCrowd::CrowdPool::Heckle); ImGui::SameLine();
testBtn("Gasp", DynamicCrowd::CrowdPool::Gasp);
testBtn("Cheer", DynamicCrowd::CrowdPool::CheerBurst); ImGui::SameLine();
testBtn("Big Roar", DynamicCrowd::CrowdPool::SoloScream); ImGui::SameLine();
testBtn("Win", DynamicCrowd::CrowdPool::OutroWin); ImGui::SameLine();
testBtn("Fail", DynamicCrowd::CrowdPool::OutroBoo);
}
ImGui::End();

if (!open) audioPanelOpen.store(false, std::memory_order_relaxed);
}

void DynamicCrowdMod::DrawMeterPanel() {
bool open = true;
ImGui::SetNextWindowSize(ImVec2(430.0f, 0.0f), ImGuiCond_FirstUseEver);
if (ImGui::Begin("Dynamic Crowd: Crowd Meter", &open)) {
bool changed = false;

ImGui::Text("Meter Status: %s  |  Position: %s",
uiShowHud.load(std::memory_order_relaxed) ? "ON" : "OFF",
HudPositionLabel(uiHudPosition.load(std::memory_order_relaxed)));

ImGui::Separator();
ImGui::TextUnformatted("Meter Style:");
int style = uiHudStyle.load(std::memory_order_relaxed);
if (ImGui::RadioButton("Guitar Hero (Arched)", &style, 0)) {
uiHudStyle.store(0, std::memory_order_relaxed);
changed = true;
}
ImGui::SameLine();
if (ImGui::RadioButton("Rock Band (Vertical)", &style, 1)) {
uiHudStyle.store(1, std::memory_order_relaxed);
changed = true;
}

ImGui::Separator();
ImGui::PushItemWidth(190.0f);
int scalePct = uiHudScalePct.load(std::memory_order_relaxed);
if (ImGui::SliderInt("Meter Size (%)", &scalePct, 60, 200)) {
uiHudScalePct.store(scalePct, std::memory_order_relaxed);
changed = true;
}
int offX = uiHudOffsetX.load(std::memory_order_relaxed);
if (ImGui::SliderInt("Horizontal Offset (%)", &offX, -30, 30)) {
uiHudOffsetX.store(offX, std::memory_order_relaxed);
changed = true;
}
int offY = uiHudOffsetY.load(std::memory_order_relaxed);
if (ImGui::SliderInt("Vertical Offset (%)", &offY, -30, 30)) {
uiHudOffsetY.store(offY, std::memory_order_relaxed);
changed = true;
}
ImGui::PopItemWidth();

if (ImGui::Button("Reset Size & Offsets")) {
uiHudScalePct.store(100, std::memory_order_relaxed);
uiHudOffsetX.store(0, std::memory_order_relaxed);
uiHudOffsetY.store(0, std::memory_order_relaxed);
changed = true;
}

if (changed) prefsDirty.store(true, std::memory_order_release);

ImGui::Separator();
ImGui::Checkbox("Preview Meter in Menu", &uiPreviewMeter);
if (uiPreviewMeter && !uiSongActive.load(std::memory_order_relaxed)) {
ImGui::PushItemWidth(190.0f);
ImGui::SliderFloat("Preview Energy", &uiPreviewEnergy, 0.0f, 100.0f, "%.0f%%");
ImGui::PopItemWidth();
}
}
ImGui::End();

if (!open) meterPanelOpen.store(false, std::memory_order_relaxed);
}

void DynamicCrowdMod::DrawLiveHud() {
const bool inActiveSong = uiInSong.load(std::memory_order_relaxed) && uiSongActive.load(std::memory_order_relaxed);
const bool showForSong = uiShowHud.load(std::memory_order_relaxed) && inActiveSong;
const bool showForPreview = uiPreviewMeter && Menu::menuEnabled && !inActiveSong;
if (!showForSong && !showForPreview) return;

const uint64_t nowMs = GetTickCount64();
float dt = (hudLastFrameMs > 0 && nowMs >= hudLastFrameMs)
? static_cast<float>(nowMs - hudLastFrameMs) * 0.001f : 0.016f;
dt = std::clamp(dt, 0.001f, 0.1f);
hudLastFrameMs = nowMs;
const float animSec = static_cast<float>(nowMs % 1000000ull) * 0.001f;

const float targetEnergy = showForSong ? uiEnergy.load(std::memory_order_relaxed) : uiPreviewEnergy;
hudDisplayEnergy += (targetEnergy - hudDisplayEnergy) * std::min(1.0f, dt * 11.0f);
if (std::abs(targetEnergy - hudDisplayEnergy) < 0.05f) hudDisplayEnergy = targetEnergy;

const auto zone = showForSong
? static_cast<DynamicCrowd::CrowdZone>(uiZone.load(std::memory_order_relaxed))
: ZoneForEnergy(hudDisplayEnergy);
const bool highEnergy = showForSong && uiHighEnergy.load(std::memory_order_relaxed) && (zone == DynamicCrowd::CrowdZone::Good);
const int streak = showForSong ? uiStreak.load(std::memory_order_relaxed) : 0;
const float age = showForSong ? uiReactionAge.load(std::memory_order_relaxed) : 999.0f;

const ImGuiIO& io = ImGui::GetIO();
const float dispW = io.DisplaySize.x;
const float dispH = io.DisplaySize.y;
if (dispW < 320.0f || dispH < 240.0f) return;

constexpr float kAspect169 = 16.0f / 9.0f;
float areaW = dispW;
float areaLeft = 0.0f;
if ((dispW / dispH) > kAspect169) {
areaW = dispH * kAspect169;
areaLeft = (dispW - areaW) * 0.5f;
}

const float resScale = std::max(0.75f, dispH / 1080.0f);
const float userScale = static_cast<float>(std::clamp(uiHudScalePct.load(std::memory_order_relaxed), 60, 200)) / 100.0f;
const float s = resScale * userScale;

const int style = uiHudStyle.load(std::memory_order_relaxed);
const bool isRockBand = (style == 1);
const float winW = (isRockBand ? 164.0f : 310.0f) * s;
const float winH = (isRockBand ? 344.0f : 228.0f) * s;
const float margin = 24.0f * resScale;

const int posMode = uiHudPosition.load(std::memory_order_relaxed);
float posX = 0.0f;
float posY = 0.0f;
if (posMode == 1) {
posX = areaLeft + areaW * (isRockBand ? 0.130f : 0.145f) - winW * 0.5f;
posY = dispH * (isRockBand ? 0.635f : 0.615f) - winH;
} else if (posMode == 2) {
posX = areaLeft + areaW * (isRockBand ? 0.870f : 0.855f) - winW * 0.5f;
posY = dispH * (isRockBand ? 0.635f : 0.615f) - winH;
} else if (posMode == 3) {
posX = areaLeft + margin;
posY = dispH - winH - margin;
} else {
posX = areaLeft + areaW - winW - margin;
posY = dispH - winH - margin;
}

const float offX = (static_cast<float>(uiHudOffsetX.load(std::memory_order_relaxed)) / 100.0f) * areaW;
const float offY = (static_cast<float>(uiHudOffsetY.load(std::memory_order_relaxed)) / 100.0f) * dispH;
posX = std::clamp(posX + offX, 4.0f, std::max(4.0f, dispW - winW - 4.0f));
posY = std::clamp(posY + offY, 4.0f, std::max(4.0f, dispH - winH - 4.0f));

std::string label;
if (showForSong && age < 3.0f) {
std::lock_guard lock(uiMutex);
if (!uiLastReaction.empty()) label = uiLastReaction;
}
if (label.empty()) {
char buf[64]{};
if (highEnergy) {
std::snprintf(buf, sizeof(buf), "YOU ROCK!  %.0f%%", hudDisplayEnergy);
} else if (streak >= 10 && !isRockBand) {
std::snprintf(buf, sizeof(buf), "%s  %.0f%%  (%dx)", ZoneLabel(zone), hudDisplayEnergy, streak);
} else {
std::snprintf(buf, sizeof(buf), "%s  %.0f%%", ZoneLabel(zone), hudDisplayEnergy);
}
label = buf;
}

if (isRockBand) {
DrawRockBandMeter(posX, posY, winW, winH, s, animSec, zone, highEnergy, label);
} else {
DrawGuitarHeroMeter(posX, posY, winW, winH, s, animSec, zone, highEnergy, label);
}
}

void DynamicCrowdMod::DrawGuitarHeroMeter(float posX, float posY, float winW, float winH, float s,
float animSec, DynamicCrowd::CrowdZone zone, bool highEnergy, const std::string& label) {
ImGui::SetNextWindowPos(ImVec2(posX, posY), ImGuiCond_Always);
ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
ImGui::SetNextWindowBgAlpha(0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration
| ImGuiWindowFlags_NoInputs
| ImGuiWindowFlags_NoNav
| ImGuiWindowFlags_NoSavedSettings
| ImGuiWindowFlags_NoFocusOnAppearing;

if (ImGui::Begin("##DynamicCrowdGHMeter", nullptr, flags)) {
ImDrawList* dl = ImGui::GetWindowDrawList();
const ImVec2 p = ImGui::GetWindowPos();
const ImVec2 c(p.x + winW * 0.5f, p.y + 138.0f * s);
const float rOuter = 110.0f * s;
const float rInner = 64.0f * s;

const bool inDanger = (zone == DynamicCrowd::CrowdZone::Danger);
const bool inYellow = (zone == DynamicCrowd::CrowdZone::Poor || zone == DynamicCrowd::CrowdZone::Neutral);
const bool inGood   = (zone == DynamicCrowd::CrowdZone::Good);
const float dangerPulse = 0.5f + 0.5f * std::sin(animSec * (hudDisplayEnergy <= 2.5f ? 14.0f : 8.0f));
const float hypePulse   = 0.5f + 0.5f * std::sin(animSec * 5.0f);

if (inDanger) {
const int alpha = static_cast<int>(60.0f + 100.0f * dangerPulse);
DrawArcBand(dl, c, rOuter + 6.0f * s, rOuter + 18.0f * s, -0.02f, 0.30f, 16, IM_COL32(255, 35, 25, alpha));
} else if (inGood || highEnergy) {
const int alpha = static_cast<int>(50.0f + 70.0f * hypePulse);
const ImU32 auraCol = highEnergy ? IM_COL32(255, 215, 65, alpha) : IM_COL32(45, 240, 95, alpha);
DrawArcBand(dl, c, rOuter + 6.0f * s, rOuter + 17.0f * s, 0.66f, 1.02f, 16, auraCol);
}

DrawSectorFan(dl, ImVec2(c.x, c.y + 4.0f * s), rOuter + 13.0f * s, -0.03f, 1.03f, 40, IM_COL32(0, 0, 0, 135));
DrawSectorFan(dl, c, rOuter + 10.5f * s, -0.03f, 1.03f, 40, IM_COL32(20, 23, 29, 240));
dl->AddRectFilled(
ImVec2(c.x - (rOuter + 8.0f * s), c.y - 2.0f * s),
ImVec2(c.x + (rOuter + 8.0f * s), c.y + 44.0f * s),
IM_COL32(20, 23, 29, 240), 12.0f * s);

DrawArcBand(dl, c, rOuter + 4.5f * s, rOuter + 10.5f * s, -0.03f, 1.03f, 40, IM_COL32(138, 146, 160, 228));
DrawArcBand(dl, c, rOuter + 7.2f * s, rOuter + 9.8f * s, 0.10f, 0.90f, 30, IM_COL32(208, 216, 228, 165));
dl->AddRect(
ImVec2(c.x - (rOuter + 8.0f * s), c.y + 2.0f * s),
ImVec2(c.x + (rOuter + 8.0f * s), c.y + 44.0f * s),
IM_COL32(120, 128, 142, 170), 12.0f * s, 0, 1.4f * s);

DrawArcBand(dl, c, rInner - 2.5f * s, rOuter + 3.0f * s, 0.0f, 1.0f, 36, IM_COL32(10, 12, 16, 248));

const ImU32 redCol = inDanger
? IM_COL32(255, static_cast<int>(38 + 44 * dangerPulse), 30, 252)
: IM_COL32(150, 26, 24, 212);
const ImU32 yelCol = inYellow
? IM_COL32(250, 200, 34, 248)
: IM_COL32(158, 124, 24, 202);
const ImU32 grnCol = inGood
? IM_COL32(42, static_cast<int>(218 + 34 * hypePulse), 78, 252)
: IM_COL32(26, 132, 48, 208);

DrawArcBand(dl, c, rInner, rOuter, 0.005f, 0.274f, 14, redCol);
DrawArcBand(dl, c, rInner, rOuter, 0.286f, 0.674f, 18, yelCol);
DrawArcBand(dl, c, rInner, rOuter, 0.686f, 0.995f, 14, grnCol);
DrawArcBand(dl, c, rInner + (rOuter - rInner) * 0.58f, rOuter - 2.0f * s, 0.01f, 0.99f, 32, IM_COL32(255, 255, 255, 38));

DrawSectorFan(dl, c, rInner - 2.5f * s, -0.02f, 1.02f, 32, IM_COL32(16, 19, 25, 248));
for (int t = 0; t <= 10; ++t) {
const float frac = static_cast<float>(t) * 0.1f;
const float ang = GaugeAngle(frac);
const bool major = (t == 0 || t == 5 || t == 10);
const float tickIn = rInner - (major ? 12.0f : 7.5f) * s;
const float tickOut = rInner - 2.0f * s;
dl->AddLine(
PolarPoint(c, tickIn, ang),
PolarPoint(c, tickOut, ang),
major ? IM_COL32(238, 242, 250, 218) : IM_COL32(154, 164, 178, 142),
(major ? 2.6f : 1.5f) * s);
}
for (float div : { 0.28f, 0.68f }) {
const float ang = GaugeAngle(div);
dl->AddLine(PolarPoint(c, rInner - 2.5f * s, ang), PolarPoint(c, rOuter + 2.5f * s, ang), IM_COL32(12, 14, 18, 255), 3.0f * s);
}

float flutter = 0.0f;
if (inDanger || inGood || highEnergy) {
flutter = 0.75f * std::sin(animSec * 19.0f) * std::cos(animSec * 7.3f);
}
const float needleT = std::clamp((hudDisplayEnergy + flutter) / 100.0f, 0.0f, 1.0f);
const float nAng = GaugeAngle(needleT);
const float perp = nAng + kPi * 0.5f;
const float baseHalf = 5.6f * s;
const float tipHalf  = 1.6f * s;
const float tailLen  = 13.5f * s;
const float tipLen   = rOuter - 3.0f * s;

const ImVec2 nTipL  = PolarPoint(PolarPoint(c, tipLen, nAng), tipHalf, perp);
const ImVec2 nTipR  = PolarPoint(PolarPoint(c, tipLen, nAng), -tipHalf, perp);
const ImVec2 nBaseL = PolarPoint(PolarPoint(c, -tailLen, nAng), baseHalf, perp);
const ImVec2 nBaseR = PolarPoint(PolarPoint(c, -tailLen, nAng), -baseHalf, perp);

const ImVec2 sh(2.2f * s, 2.8f * s);
dl->AddQuadFilled(
ImVec2(nBaseL.x + sh.x, nBaseL.y + sh.y), ImVec2(nTipL.x + sh.x, nTipL.y + sh.y),
ImVec2(nTipR.x + sh.x, nTipR.y + sh.y),   ImVec2(nBaseR.x + sh.x, nBaseR.y + sh.y),
IM_COL32(0, 0, 0, 155));
dl->AddQuadFilled(nBaseL, nTipL, nTipR, nBaseR, IM_COL32(250, 252, 255, 255));

dl->AddCircleFilled(c, 15.5f * s, IM_COL32(36, 40, 48, 255), 28);
dl->AddCircleFilled(c, 11.5f * s, IM_COL32(184, 192, 206, 255), 28);
dl->AddCircleFilled(c, 5.8f * s,  IM_COL32(45, 50, 60, 255), 18);
dl->AddCircle(c, 15.5f * s, IM_COL32(218, 226, 238, 195), 28, 1.6f * s);

const float bulbY = c.y + 26.5f * s;
const float bulbSp = 34.0f * s;
const float bulbR = 7.2f * s;
DrawStatusBulb(dl, ImVec2(c.x - bulbSp, bulbY), bulbR, inDanger, 255, 42, 36);
DrawStatusBulb(dl, ImVec2(c.x,          bulbY), bulbR, inYellow, 252, 202, 36);
DrawStatusBulb(dl, ImVec2(c.x + bulbSp, bulbY), bulbR, inGood,   44,  240, 92);

const float pillW = 276.0f * s;
const float pillH = 32.0f * s;
const ImVec2 pillMin(c.x - pillW * 0.5f, c.y + 48.0f * s);
const ImVec2 pillMax(c.x + pillW * 0.5f, pillMin.y + pillH);
dl->AddRectFilled(pillMin, pillMax, IM_COL32(14, 16, 22, 224), 8.0f * s);
dl->AddRect(pillMin, pillMax, IM_COL32(125, 134, 150, 165), 8.0f * s, 0, 1.3f * s);

const ImVec4 zc = ZoneColor(zone);
const ImU32 textCol = IM_COL32(static_cast<int>(zc.x * 255.0f), static_cast<int>(zc.y * 255.0f), static_cast<int>(zc.z * 255.0f), 255);
DrawCenteredScaledText(dl, c.x, pillMin.y, pillH, 18.0f * s, s, label, textCol);
}
ImGui::End();
ImGui::PopStyleVar(2);
}

void DynamicCrowdMod::DrawRockBandMeter(float posX, float posY, float winW, float winH, float s,
float animSec, DynamicCrowd::CrowdZone zone, bool highEnergy, const std::string& label) {
ImGui::SetNextWindowPos(ImVec2(posX, posY), ImGuiCond_Always);
ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
ImGui::SetNextWindowBgAlpha(0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration
| ImGuiWindowFlags_NoInputs
| ImGuiWindowFlags_NoNav
| ImGuiWindowFlags_NoSavedSettings
| ImGuiWindowFlags_NoFocusOnAppearing;

if (ImGui::Begin("##DynamicCrowdRBMeter", nullptr, flags)) {
ImDrawList* dl = ImGui::GetWindowDrawList();
const ImVec2 p = ImGui::GetWindowPos();
const float cx = p.x + winW * 0.5f;

const float frameW = 54.0f * s;
const float frameH = 282.0f * s;
const float frameLeft = cx - frameW * 0.5f;
const float frameTop  = p.y + 12.0f * s;
const float frameRight = frameLeft + frameW;
const float frameBottom = frameTop + frameH;

const bool inDanger = (zone == DynamicCrowd::CrowdZone::Danger);
const bool inGood   = (zone == DynamicCrowd::CrowdZone::Good);
const float dangerPulse = 0.5f + 0.5f * std::sin(animSec * (hudDisplayEnergy <= 2.5f ? 14.0f : 8.0f));
const float hypePulse   = 0.5f + 0.5f * std::sin(animSec * 5.0f);

if (inDanger) {
const int alpha = static_cast<int>(55.0f + 95.0f * dangerPulse);
dl->AddRectFilled(
ImVec2(frameLeft - 8.0f * s, frameTop - 6.0f * s),
ImVec2(frameRight + 8.0f * s, frameBottom + 6.0f * s),
IM_COL32(255, 32, 24, alpha), 14.0f * s);
} else if (inGood || highEnergy) {
const int alpha = static_cast<int>(45.0f + 65.0f * hypePulse);
const ImU32 glow = highEnergy ? IM_COL32(255, 215, 65, alpha) : IM_COL32(40, 240, 92, alpha);
dl->AddRectFilled(
ImVec2(frameLeft - 7.0f * s, frameTop - 6.0f * s),
ImVec2(frameRight + 7.0f * s, frameBottom + 6.0f * s),
glow, 14.0f * s);
}

dl->AddRectFilled(
ImVec2(frameLeft + 3.0f * s, frameTop + 4.0f * s),
ImVec2(frameRight + 3.0f * s, frameBottom + 4.0f * s),
IM_COL32(0, 0, 0, 140), 10.0f * s);
dl->AddRectFilled(
ImVec2(frameLeft, frameTop),
ImVec2(frameRight, frameBottom),
IM_COL32(18, 21, 27, 242), 10.0f * s);
dl->AddRect(
ImVec2(frameLeft, frameTop),
ImVec2(frameRight, frameBottom),
IM_COL32(165, 174, 190, 225), 10.0f * s, 0, 2.4f * s);

const float barPadX = 9.0f * s;
const float barPadY = 10.0f * s;
const float barL = frameLeft + barPadX;
const float barR = frameRight - barPadX;
const float barT = frameTop + barPadY;
const float barB = frameBottom - barPadY;
const float barH = barB - barT;
dl->AddRectFilled(ImVec2(barL - 2.0f * s, barT - 2.0f * s), ImVec2(barR + 2.0f * s, barB + 2.0f * s), IM_COL32(8, 10, 14, 250), 4.0f * s);

constexpr int kSegs = 20;
const float segGap = 2.6f * s;
const float segH = (barH - segGap * static_cast<float>(kSegs - 1)) / static_cast<float>(kSegs);
const float fillFrac = std::clamp(hudDisplayEnergy / 100.0f, 0.0f, 1.0f);

for (int i = 0; i < kSegs; ++i) {
const float segMid = (static_cast<float>(i) + 0.5f) / static_cast<float>(kSegs);
const float segBot = barB - static_cast<float>(i) * (segH + segGap);
const float segTop = segBot - segH;
const bool lit = (fillFrac >= (static_cast<float>(i) / static_cast<float>(kSegs)) + 0.015f);

int r = 42, g = 228, b = 82;
if (segMid < 0.28f)      { r = 248; g = 42;  b = 34; }
else if (segMid < 0.68f) { r = 248; g = 198; b = 34; }

ImU32 segCol;
if (lit) {
if (inDanger && segMid < 0.28f) {
g = static_cast<int>(38 + 46 * dangerPulse);
} else if (inGood && segMid >= 0.68f) {
g = static_cast<int>(214 + 38 * hypePulse);
}
segCol = IM_COL32(r, g, b, 250);
} else {
segCol = IM_COL32(r / 4, g / 4, b / 4, 150);
}
dl->AddRectFilled(ImVec2(barL, segTop), ImVec2(barR, segBot), segCol, 2.0f * s);
}

dl->AddRectFilled(
ImVec2(barL + 2.0f * s, barT + 1.0f * s),
ImVec2(barL + (barR - barL) * 0.34f, barB - 1.0f * s),
IM_COL32(255, 255, 255, 34), 2.0f * s);

for (float thr : { 0.28f, 0.68f }) {
const float ty = barB - thr * barH;
dl->AddLine(ImVec2(frameLeft + 2.0f * s, ty), ImVec2(barL - 1.0f * s, ty), IM_COL32(220, 226, 238, 190), 1.6f * s);
dl->AddLine(ImVec2(barR + 1.0f * s, ty), ImVec2(frameRight - 2.0f * s, ty), IM_COL32(220, 226, 238, 190), 1.6f * s);
}

float flutter = 0.0f;
if (inDanger || inGood || highEnergy) {
flutter = 0.65f * std::sin(animSec * 18.0f) * std::cos(animSec * 7.0f);
}
const float ptrFrac = std::clamp((hudDisplayEnergy + flutter) / 100.0f, 0.0f, 1.0f);
const float py = barB - ptrFrac * barH;

dl->AddLine(ImVec2(barL - 2.0f * s, py), ImVec2(barR + 2.0f * s, py), IM_COL32(255, 255, 255, 245), 2.6f * s);

const float triW = 14.0f * s;
const float triH = 8.5f * s;
dl->AddTriangleFilled(
ImVec2(frameRight - 1.0f * s, py),
ImVec2(frameRight + triW, py - triH),
ImVec2(frameRight + triW, py + triH),
IM_COL32(248, 250, 255, 255));
dl->AddTriangle(
ImVec2(frameRight - 1.0f * s, py),
ImVec2(frameRight + triW, py - triH),
ImVec2(frameRight + triW, py + triH),
IM_COL32(24, 28, 36, 220), 1.4f * s);
dl->AddTriangleFilled(
ImVec2(frameLeft + 1.0f * s, py),
ImVec2(frameLeft - triW, py - triH),
ImVec2(frameLeft - triW, py + triH),
IM_COL32(248, 250, 255, 255));
dl->AddTriangle(
ImVec2(frameLeft + 1.0f * s, py),
ImVec2(frameLeft - triW, py - triH),
ImVec2(frameLeft - triW, py + triH),
IM_COL32(24, 28, 36, 220), 1.4f * s);

const float pillW = winW - 8.0f * s;
const float pillH = 30.0f * s;
const ImVec2 pillMin(cx - pillW * 0.5f, frameBottom + 10.0f * s);
const ImVec2 pillMax(cx + pillW * 0.5f, pillMin.y + pillH);
dl->AddRectFilled(pillMin, pillMax, IM_COL32(14, 16, 22, 226), 7.0f * s);
dl->AddRect(pillMin, pillMax, IM_COL32(125, 134, 150, 170), 7.0f * s, 0, 1.3f * s);

const ImVec4 zc = ZoneColor(zone);
const ImU32 textCol = IM_COL32(static_cast<int>(zc.x * 255.0f), static_cast<int>(zc.y * 255.0f), static_cast<int>(zc.z * 255.0f), 255);
DrawCenteredScaledText(dl, cx, pillMin.y, pillH, 16.0f * s, s, label, textCol);
}
ImGui::End();
ImGui::PopStyleVar(2);
}

static Framework::ModRegistrar<DynamicCrowdMod> _dynamicCrowdModReg;