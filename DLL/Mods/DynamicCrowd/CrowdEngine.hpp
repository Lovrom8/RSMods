#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace DynamicCrowd {

enum class CrowdPool : uint8_t {
Intro = 0, ToBad, ToGood, Recover, CoolDown,
BooBurst, Heckle, Gasp, CheerBurst, SoloScream, OutroWin, OutroBoo, OutroStinks, Count
};

enum class CrowdZone : uint8_t { Danger = 0, Poor, Neutral, Good };

struct EngineConfig {
int aggression = 2; // 1 = Chill, 2 = Standard, 3 = Brutal
bool hecklesEnabled = true;
};

struct EngineSnapshot {
float energy = 55.0f;
CrowdZone zone = CrowdZone::Neutral;
bool inSolo = false;
int32_t currentStreak = 0;
int32_t consecutiveMisses = 0;
int32_t wrongNotes = 0;
int32_t missedNotes = 0;
std::string lastReaction;
float lastReactionAgeSec = 999.0f;
};

class CrowdEngine {
public:
CrowdEngine() : rng(std::random_device{}()) {}

void ResetForSong() {
energy = 55.0f;
zone = CrowdZone::Neutral;
hasBaseline = false;
lastHits = 0; lastMisses = 0;
currentStreak = 0; consecutiveMisses = 0;
wrongNotesCount = 0; missedNotesCount = 0;
lastNoteSongTime = -10.0f; lastSongTime = -1.0f;
introTriggered = false; wasInDanger = false; wasAtZero = false;
hecklesThisSong = 0; zeroHeckleRetryTimer = 0.0f;
inSolo = false; soloLowDensityStart = -1.0f;
soloHits = 0; soloMisses = 0;
recentNotes.clear();
globalCooldown = 0.0f;
poolCooldowns.fill(0.0f);
lastReaction.clear();
lastReactionAge = 999.0f;
totalObservedNotes = 0;
}

std::vector<CrowdPool> Update(float dt, float songTime, int32_t totalHits, int32_t totalMisses,
bool playing, bool wrongNoteDetected, const EngineConfig& cfg) {
std::vector<CrowdPool> triggers;
dt = std::clamp(dt, 0.0f, 0.5f);

lastReactionAge += dt;
if (globalCooldown > 0.0f) globalCooldown = std::max(0.0f, globalCooldown - dt);
if (zeroHeckleRetryTimer > 0.0f) zeroHeckleRetryTimer = std::max(0.0f, zeroHeckleRetryTimer - dt);
for (float& cd : poolCooldowns) if (cd > 0.0f) cd = std::max(0.0f, cd - dt);
if (!playing) return triggers;

const bool rewound = (lastSongTime >= 0.0f && songTime + 1.5f < lastSongTime)
|| (hasBaseline && (totalHits < lastHits || totalMisses < lastMisses));
if (rewound) {
if (songTime < 2.5f && totalHits == 0 && totalMisses == 0) {
ResetForSong();
} else {
hasBaseline = false; currentStreak = 0; consecutiveMisses = 0;
inSolo = false; soloLowDensityStart = -1.0f; soloHits = 0; soloMisses = 0;
recentNotes.clear();
}
}
lastSongTime = songTime;

if (!introTriggered && songTime >= 0.12f) {
introTriggered = true;
triggers.push_back(CrowdPool::Intro);
SetReaction("SHOWTIME!");
}

if (!hasBaseline) {
hasBaseline = true; lastHits = totalHits; lastMisses = totalMisses;
return triggers;
}

const int32_t dHits = std::max<int32_t>(0, totalHits - lastHits);
const int32_t dMisses = std::max<int32_t>(0, totalMisses - lastMisses);
lastHits = totalHits; lastMisses = totalMisses;
totalObservedNotes += dHits + dMisses;

// Normal (2) rewards hits strongly (+2.4..+3.2) vs. gentle silent misses (-0.55) and heavier wrong notes (-2.20).
const int aggr = std::clamp(cfg.aggression, 1, 3);
const float hitGain          = (aggr == 1) ? 2.80f : (aggr == 3 ? 1.25f : 2.40f);
const float missDrop         = (aggr == 1) ? 0.35f : (aggr == 3 ? 1.10f : 0.55f);
const float wrongDrop        = (aggr == 1) ? 1.40f : (aggr == 3 ? 3.20f : 2.20f);
const float streakScale      = (aggr == 3) ? 0.008f : 0.016f;
const float maxStreakBonus   = (aggr == 3) ? 0.40f : 0.80f;
const float missChainMax     = (aggr == 1) ? 0.20f : (aggr == 3 ? 0.90f : 0.35f);
const float wrongChainMax    = (aggr == 1) ? 0.50f : (aggr == 3 ? 1.60f : 0.80f);
const int32_t gaspThreshold  = (aggr == 1) ? 50 : (aggr == 3 ? 28 : 40);
const float booCooldown      = (aggr == 1) ? 10.5f : (aggr == 3 ? 6.0f : 8.5f);

const int32_t streakBefore = currentStreak;
bool streakSnappedBig = false;
float tickDelta = 0.0f;

if (dHits > 0) {
lastNoteSongTime = songTime;
consecutiveMisses = 0;
for (int32_t i = 0; i < dHits; ++i) {
++currentStreak;
const float streakBonus = std::min(maxStreakBonus, static_cast<float>(currentStreak) * streakScale);
tickDelta += (hitGain + streakBonus);
recentNotes.push_back({ songTime, true });
if (inSolo) ++soloHits;
}
}

if (dMisses > 0) {
lastNoteSongTime = songTime;
if (streakBefore >= gaspThreshold) streakSnappedBig = true;
currentStreak = 0;
const float baseDrop = wrongNoteDetected ? wrongDrop : missDrop;
const float chainCap = wrongNoteDetected ? wrongChainMax : missChainMax;
const float chainStep = wrongNoteDetected ? 0.20f : 0.08f;
for (int32_t i = 0; i < dMisses; ++i) {
++consecutiveMisses;
if (wrongNoteDetected) ++wrongNotesCount;
else ++missedNotesCount;
const float chainPenalty = std::min(chainCap, static_cast<float>(std::max<int32_t>(0, consecutiveMisses - 3)) * chainStep);
tickDelta -= (baseDrop + chainPenalty);
recentNotes.push_back({ songTime, false });
if (inSolo) ++soloMisses;
}
}

if (tickDelta != 0.0f) {
energy = std::clamp(energy + std::clamp(tickDelta, -9.0f, 12.0f), 0.0f, 100.0f);
}

while (!recentNotes.empty() && (songTime - recentNotes.front().time) > 4.0f)
recentNotes.pop_front();

// High-density passage detector (no "SOLO" text; awards excitement cheers in green).
const float density = static_cast<float>(recentNotes.size()) / 4.0f;
if (!inSolo) {
const float span = recentNotes.size() >= 2 ? (recentNotes.back().time - recentNotes.front().time) : 0.0f;
if (density >= 4.2f && span >= 2.2f && recentNotes.size() >= 17) {
inSolo = true;
soloLowDensityStart = -1.0f; soloHits = 0; soloMisses = 0;
for (const auto& n : recentNotes) { if (n.hit) ++soloHits; else ++soloMisses; }
}
} else {
if (density < 2.4f || (songTime - lastNoteSongTime) >= 1.4f) {
if (soloLowDensityStart < 0.0f) soloLowDensityStart = songTime;
if ((songTime - soloLowDensityStart) >= 0.9f || (songTime - lastNoteSongTime) >= 1.5f) {
const int32_t soloTotal = soloHits + soloMisses;
if (soloTotal >= 16) {
const float acc = static_cast<float>(soloHits) / static_cast<float>(soloTotal);
if (acc >= 0.82f && energy >= 68.0f) {
energy = std::min(100.0f, energy + 10.0f);
if (TryFire(CrowdPool::SoloScream, 15.0f, true, triggers)) SetReaction("YOU ROCK!");
} else if (acc < 0.55f && energy < 28.0f) {
energy = std::max(0.0f, energy - 6.0f);
if (TryFire(CrowdPool::BooBurst, booCooldown, true, triggers)) SetReaction("BOOOO!");
}
}
inSolo = false; soloLowDensityStart = -1.0f; soloHits = 0; soloMisses = 0;
}
} else {
soloLowDensityStart = -1.0f;
}
}

// Zone transitions with hysteresis.
const CrowdZone prevZone = zone;
zone = NextZone(zone, energy);
if (zone == CrowdZone::Danger) wasInDanger = true;

if (zone != prevZone) {
if (zone == CrowdZone::Danger) {
if (TryFire(CrowdPool::ToBad, 11.0f, false, triggers)) SetReaction("CROWD BOOING!");
} else if (zone == CrowdZone::Good && prevZone != CrowdZone::Good) {
if (TryFire(CrowdPool::ToGood, 12.0f, false, triggers)) SetReaction("CROWD GOING WILD!");
} else if ((prevZone == CrowdZone::Danger || prevZone == CrowdZone::Poor) && zone == CrowdZone::Neutral && wasInDanger) {
wasInDanger = false;
if (TryFire(CrowdPool::Recover, 12.0f, false, triggers)) SetReaction("WINNING THEM BACK!");
} else if (prevZone == CrowdZone::Good && zone == CrowdZone::Neutral) {
TryFire(CrowdPool::CoolDown, 14.0f, false, triggers);
}
}

if (streakSnappedBig && energy < 72.0f && TryFire(CrowdPool::Gasp, 16.0f, true, triggers))
SetReaction("CROWD GASP!");

// Occasional mid-song heckle ONLY when bottomed out at 0% (30% chance, max once per song).
const bool atZero = (energy <= 0.5f);
const bool justHitZero = (atZero && !wasAtZero);
if (!atZero && energy >= 12.0f) wasAtZero = false;

bool firedHeckleNow = false;
if (atZero && dMisses > 0 && cfg.hecklesEnabled && songTime > 8.0f && hecklesThisSong < 1) {
if (justHitZero || zeroHeckleRetryTimer <= 0.0f) {
wasAtZero = true;
zeroHeckleRetryTimer = 25.0f;
std::uniform_int_distribution<int> pct(0, 99);
if (pct(rng) < 30 && TryFire(CrowdPool::Heckle, 120.0f, true, triggers)) {
++hecklesThisSong;
firedHeckleNow = true;
SetReaction("HECKLER!");
}
}
} else if (atZero) {
wasAtZero = true;
}

// Meter-driven booing: strong in the red (< 28), rare on big miss streaks otherwise, NEVER above 70.
if (!firedHeckleNow && dMisses > 0 && energy <= 70.0f) {
if (energy < 28.0f) {
if (TryFire(CrowdPool::BooBurst, booCooldown, false, triggers)) SetReaction("BOOOO!");
} else if (consecutiveMisses >= 10) {
std::uniform_int_distribution<int> pct(0, 99);
if (pct(rng) < 25 && TryFire(CrowdPool::BooBurst, booCooldown * 1.6f, false, triggers)) {
SetReaction("GRUMBLING...");
}
}
}

// Meter-driven cheering: mostly in the green (>= 72), rare rally cheer in the red on a big streak.
if (dHits > 0 && CrossedMilestone(streakBefore, currentStreak)) {
if (energy >= 72.0f) {
if (TryFire(CrowdPool::CheerBurst, 9.5f, false, triggers))
SetReaction(std::to_string(currentStreak) + " NOTE STREAK!");
} else if (energy < 28.0f && currentStreak >= 40) {
std::uniform_int_distribution<int> pct(0, 99);
if (pct(rng) < 30 && TryFire(CrowdPool::CheerBurst, 15.0f, false, triggers))
SetReaction("RALLYING!");
}
}
return triggers;
}

CrowdPool EvaluateSongEnd(bool exitedFromPause, bool hecklesEnabled) const {
if (exitedFromPause || totalObservedNotes < 5) return CrowdPool::Count;
if (energy <= 2.0f && hecklesEnabled) return CrowdPool::OutroStinks;
if (energy >= 72.0f) return CrowdPool::OutroWin;
if (energy < 28.0f) return CrowdPool::OutroBoo;
return CrowdPool::Count;
}

bool HasEnoughNotesForOutro() const { return totalObservedNotes >= 5; }
float Energy() const { return energy; }

std::array<float, 4> ComputeBedWeights() const {
std::array<float, 4> w{ 0.0f, 0.0f, 0.0f, 0.0f };
constexpr float kAnchors[4] = { 12.0f, 36.0f, 58.0f, 86.0f };
constexpr float kScale[4] = { 1.12f, 0.85f, 0.42f, 1.05f };
constexpr float kHalfPi = 1.57079632679f;

if (energy <= kAnchors[0]) {
w[0] = kScale[0] * ((energy <= 2.0f) ? 1.15f : 1.0f);
} else if (energy >= kAnchors[3]) {
w[3] = kScale[3];
} else {
for (int i = 0; i < 3; ++i) {
if (energy >= kAnchors[i] && energy <= kAnchors[i + 1]) {
const float t = (energy - kAnchors[i]) / (kAnchors[i + 1] - kAnchors[i]);
w[i] = std::cos(t * kHalfPi) * kScale[i];
w[i + 1] = std::sin(t * kHalfPi) * kScale[i + 1];
break;
}
}
}
return w;
}

EngineSnapshot Snapshot() const {
return { energy, zone, inSolo, currentStreak, consecutiveMisses, wrongNotesCount, missedNotesCount, lastReaction, lastReactionAge };
}

private:
struct NoteEvent { float time = 0.0f; bool hit = true; };

static CrowdZone NextZone(CrowdZone cur, float e) {
switch (cur) {
case CrowdZone::Danger:
if (e >= 74.0f) return CrowdZone::Good;
if (e >= 48.0f) return CrowdZone::Neutral;
if (e >= 33.0f) return CrowdZone::Poor;
return CrowdZone::Danger;
case CrowdZone::Poor:
if (e < 24.0f) return CrowdZone::Danger;
if (e >= 74.0f) return CrowdZone::Good;
if (e >= 49.0f) return CrowdZone::Neutral;
return CrowdZone::Poor;
case CrowdZone::Neutral:
if (e < 24.0f) return CrowdZone::Danger;
if (e < 42.0f) return CrowdZone::Poor;
if (e >= 74.0f) return CrowdZone::Good;
return CrowdZone::Neutral;
case CrowdZone::Good:
if (e < 24.0f) return CrowdZone::Danger;
if (e < 42.0f) return CrowdZone::Poor;
if (e < 64.0f) return CrowdZone::Neutral;
return CrowdZone::Good;
}
return CrowdZone::Neutral;
}

static bool CrossedMilestone(int32_t before, int32_t after) {
static constexpr int32_t kFixed[] = { 40, 80, 125, 175, 250 };
for (int32_t m : kFixed) if (before < m && after >= m) return true;
return after >= 350 && (before / 100) < (after / 100);
}

bool TryFire(CrowdPool pool, float cooldownSec, bool ignoreGlobal, std::vector<CrowdPool>& out) {
const size_t idx = static_cast<size_t>(pool);
if (idx >= poolCooldowns.size() || poolCooldowns[idx] > 0.0f) return false;
if (!ignoreGlobal && globalCooldown > 0.0f) return false;
out.push_back(pool);
poolCooldowns[idx] = cooldownSec;
globalCooldown = 2.4f;
return true;
}

void SetReaction(std::string text) { lastReaction = std::move(text); lastReactionAge = 0.0f; }

std::mt19937 rng;
float energy = 55.0f;
CrowdZone zone = CrowdZone::Neutral;
bool hasBaseline = false;
int32_t lastHits = 0, lastMisses = 0, currentStreak = 0, consecutiveMisses = 0, totalObservedNotes = 0;
int32_t wrongNotesCount = 0, missedNotesCount = 0;
float lastNoteSongTime = -10.0f, lastSongTime = -1.0f;
bool introTriggered = false, wasInDanger = false, wasAtZero = false;
int hecklesThisSong = 0;
float zeroHeckleRetryTimer = 0.0f;
bool inSolo = false;
float soloLowDensityStart = -1.0f;
int32_t soloHits = 0, soloMisses = 0;
std::deque<NoteEvent> recentNotes;
float globalCooldown = 0.0f;
std::array<float, static_cast<size_t>(CrowdPool::Count)> poolCooldowns{};
std::string lastReaction;
float lastReactionAge = 999.0f;
};

} // namespace DynamicCrowd