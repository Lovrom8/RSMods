#include "CrowdAudio.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <mmreg.h>
#include <numeric>
#include <random>

#include "MemUtil.hpp"
#include "Offsets.hpp"

namespace DynamicCrowd::Audio {
namespace {

using OutputCallback = int(__cdecl*)(const void* input, void* output, unsigned long frameCount,
const void* timeInfo, unsigned long statusFlags, void* userData);

constexpr unsigned char kOutputCallbackPrologue[] = {
0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15
};
constexpr unsigned char kOutputCallbackSignature[] = {
0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15, 0x00, 0x00, 0x00, 0x00,
0x8B, 0x86, 0xAC, 0x00, 0x00, 0x00, 0x80, 0x7C, 0xC6, 0x2C, 0x00, 0x74, 0x00,
0x8B, 0x44, 0xC6, 0x28, 0x85, 0xC0, 0x74, 0x00, 0x8B, 0x4D, 0x0C, 0x85, 0xC9, 0x74, 0x00,
0x0F, 0xB7, 0x96, 0xC6, 0x00, 0x00, 0x00, 0x0F, 0xAF, 0x15,
};
constexpr char kOutputCallbackMask[] = "xxxxxxxxxxxxxx????xxxxxxxxxxxx?xxxxxxx?xxxxxx?xxxxxxxxxx";
static_assert(sizeof(kOutputCallbackMask) - 1 == sizeof(kOutputCallbackSignature));

constexpr uintptr_t kRingFormat = 0xBA;
constexpr uint16_t kWaveFormatPcm = 1;
constexpr uint16_t kWaveFormatFloat = 3;
constexpr uint16_t kWaveFormatExtensible = 0xFFFE;
constexpr size_t kMaxFramesPerClip = 48000u * 45u;
constexpr size_t kPoolCount = static_cast<size_t>(CrowdPool::Count);
constexpr size_t kMaxVoices = 10;
constexpr int kMaxConcurrentNonFadingVoices = 4;
constexpr uint32_t kQueueSize = 32;

enum class SampleFormat { Float32, Int16, Int32 };
enum StatusFlag : int { kHookInstalled = 1 << 0, kHookChained = 1 << 1, kHookFailed = 1 << 2, kFormatBad = 1 << 3, kAudioFaulted = 1 << 4 };

struct StereoClip { std::vector<int16_t> samples; uint32_t frames = 0; uint32_t sampleRate = 48000; };
struct CrowdPack {
std::string name;
std::array<StereoClip, 4> beds;
std::array<std::vector<StereoClip>, kPoolCount> pools;
int bedCount = 0, stingerCount = 0;
};
struct TriggerCmd {
uint32_t packGen = 0; uint8_t pool = 0; uint16_t clipIndex = 0;
float gain = 1.0f, pitch = 1.0f, panL = 1.0f, panR = 1.0f;
uint32_t delayMs = 0;
};
struct Voice {
const StereoClip* clip = nullptr;
double pos = 0.0;
float gain = 1.0f, pitch = 1.0f, panL = 1.0f, panR = 1.0f;
uint32_t delayFrames = 0, playedFrames = 0, fadeInFrames = 960;
uint32_t ageSeq = 0;
uint8_t pool = 0;
float fadeOutEnv = 1.0f;
bool fadingOut = false;
bool active = false;
};

OutputCallback g_originalOutput = nullptr;
std::atomic<bool> g_hookAttempted{ false }, g_hookInstalled{ false }, g_audioFaulted{ false }, g_badFormatReported{ false };
std::atomic<int> g_pendingStatus{ 0 };
std::atomic<const CrowdPack*> g_activePack{ nullptr };
std::atomic<uint32_t> g_packGen{ 0 };
std::atomic<int> g_inCallback{ 0 };
std::atomic<bool> g_masterEnabled{ false }, g_bedsActive{ false };
std::atomic<float> g_masterGain{ 0.75f }, g_bedGain{ 0.75f }, g_reactionGain{ 0.95f };
std::atomic<float> g_targetBedWeight[4]{ 0.0f, 0.0f, 0.42f, 0.0f };
std::atomic<uint32_t> g_stopVoicesGen{ 0 };

TriggerCmd g_queue[kQueueSize]{};
std::atomic<uint32_t> g_queueWrite{ 0 }, g_queueRead{ 0 };

uint32_t g_audioPackGen = 0, g_audioStopGen = 0, g_voiceAgeSeq = 0;
double g_bedPos[4]{ 0.0, 0.0, 0.0, 0.0 };
float g_bedEnv[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
float g_bedsGateEnv = 0.0f;
float g_busGain = 1.0f;
Voice g_voices[kMaxVoices]{};

struct ShuffleBag { std::vector<size_t> order; size_t cursor = 0; size_t lastPicked = static_cast<size_t>(-1); };
std::array<ShuffleBag, kPoolCount> g_bags{};
std::array<float, kPoolCount> g_poolMaxDurationSec{};
std::mt19937 g_rng{ std::random_device{}() };
PackSummary g_summary{};

int MaxVoicesForPool(uint8_t pool) {
const auto p = static_cast<CrowdPool>(pool);
if (p == CrowdPool::BooBurst || p == CrowdPool::CheerBurst || p == CrowdPool::SoloScream) {
return 2;
}
return 1;
}

bool LoadWavFile(const std::filesystem::path& path, StereoClip& out) {
std::ifstream file(path, std::ios::binary | std::ios::ate);
if (!file.is_open()) return false;
const std::streamsize size = file.tellg();
if (size < 44 || size > 64 * 1024 * 1024) return false;
file.seekg(0, std::ios::beg);

std::vector<uint8_t> bytes(static_cast<size_t>(size));
if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return false;
if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) return false;

uint16_t audioFormat = 0, channels = 0, bitsPerSample = 0;
uint32_t sampleRate = 0, dataSize = 0;
const uint8_t* dataPtr = nullptr;

size_t pos = 12;
while (pos + 8 <= bytes.size()) {
const uint8_t* hdr = bytes.data() + pos;
uint32_t chunkSize = 0;
std::memcpy(&chunkSize, hdr + 4, sizeof(chunkSize));
pos += 8;
if (pos + chunkSize > bytes.size()) break;
if (std::memcmp(hdr, "fmt ", 4) == 0 && chunkSize >= 16) {
std::memcpy(&audioFormat, bytes.data() + pos + 0, 2);
std::memcpy(&channels, bytes.data() + pos + 2, 2);
std::memcpy(&sampleRate, bytes.data() + pos + 4, 4);
std::memcpy(&bitsPerSample, bytes.data() + pos + 14, 2);
if (audioFormat == kWaveFormatExtensible && chunkSize >= 40) {
uint16_t subFormat = 0;
std::memcpy(&subFormat, bytes.data() + pos + 24, 2);
audioFormat = subFormat;
}
} else if (std::memcmp(hdr, "data", 4) == 0) {
dataPtr = bytes.data() + pos; dataSize = chunkSize;
}
pos += chunkSize + (chunkSize & 1u);
}

if (audioFormat != kWaveFormatPcm || bitsPerSample != 16 || (channels != 1 && channels != 2)
|| sampleRate < 8000 || sampleRate > 192000 || dataPtr == nullptr || dataSize == 0) return false;

const size_t frames = std::min<size_t>(dataSize / (static_cast<size_t>(channels) * sizeof(int16_t)), kMaxFramesPerClip);
if (frames == 0) return false;

out.sampleRate = sampleRate; out.frames = static_cast<uint32_t>(frames);
out.samples.resize(frames * 2);
const auto* src = reinterpret_cast<const int16_t*>(dataPtr);
if (channels == 2) std::memcpy(out.samples.data(), src, frames * 2 * sizeof(int16_t));
else for (size_t i = 0; i < frames; ++i) { out.samples[i * 2] = src[i]; out.samples[i * 2 + 1] = src[i]; }
return true;
}

void LoadFolderIntoPool(const std::filesystem::path& folder, std::vector<StereoClip>& dest) {
std::error_code ec;
if (!std::filesystem::exists(folder, ec) || !std::filesystem::is_directory(folder, ec)) return;
std::vector<std::filesystem::path> wavs;
for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
if (!entry.is_regular_file(ec)) continue;
auto ext = entry.path().extension().wstring();
std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
if (ext == L".wav") wavs.push_back(entry.path());
}
std::sort(wavs.begin(), wavs.end());
for (const auto& p : wavs) { StereoClip clip; if (LoadWavFile(p, clip)) dest.push_back(std::move(clip)); }
}

inline void SampleLinearStereo(const StereoClip& clip, double pos, bool loop, float& outL, float& outR) {
if (clip.frames == 0) { outL = 0.0f; outR = 0.0f; return; }
const uint32_t i0 = static_cast<uint32_t>(pos) % clip.frames;
const float frac = static_cast<float>(pos - std::floor(pos));
uint32_t i1 = i0 + 1;
if (i1 >= clip.frames) i1 = loop ? 0u : (clip.frames - 1u);
constexpr float kInv = 1.0f / 32768.0f;
const float l0 = static_cast<float>(clip.samples[i0 * 2]) * kInv;
const float r0 = static_cast<float>(clip.samples[i0 * 2 + 1]) * kInv;
const float l1 = static_cast<float>(clip.samples[i1 * 2]) * kInv;
const float r1 = static_cast<float>(clip.samples[i1 * 2 + 1]) * kInv;
outL = l0 + (l1 - l0) * frac;
outR = r0 + (r1 - r0) * frac;
}

inline float SoftMasterSum(float x) {
constexpr float kKnee = 0.92f;
constexpr float kHead = 0.075f;
if (x > kKnee)  return kKnee + kHead * std::tanh((x - kKnee) / kHead);
if (x < -kKnee) return -kKnee - kHead * std::tanh((-x - kKnee) / kHead);
return x;
}

std::optional<SampleFormat> ReadSampleFormat(uintptr_t ring, uint16_t& channels, uint32_t& sampleRate) {
const auto* format = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(ring + kRingFormat);
channels = format->Format.nChannels;
sampleRate = format->Format.nSamplesPerSec;
uint16_t tag = format->Format.wFormatTag;
if (tag == kWaveFormatExtensible) tag = static_cast<uint16_t>(format->SubFormat.Data1);
const uint16_t bits = format->Format.wBitsPerSample;
if (tag == kWaveFormatFloat && bits == 32) return SampleFormat::Float32;
if (tag == kWaveFormatPcm && bits == 16) return SampleFormat::Int16;
if (tag == kWaveFormatPcm && bits == 32) return SampleFormat::Int32;
return std::nullopt;
}

void FadeOldestMatching(bool filterByPool, uint8_t pool) {
int best = -1;
uint32_t oldestSeq = UINT32_MAX;
for (int i = 0; i < static_cast<int>(kMaxVoices); ++i) {
const auto& v = g_voices[i];
if (!v.active || v.fadingOut) continue;
if (filterByPool && v.pool != pool) continue;
if (v.ageSeq < oldestSeq) {
oldestSeq = v.ageSeq;
best = i;
}
}
if (best >= 0) {
g_voices[best].fadingOut = true;
}
}

void DrainTriggerQueue(const CrowdPack* pack, uint32_t currentGen, uint32_t sampleRate) {
uint32_t r = g_queueRead.load(std::memory_order_relaxed);
const uint32_t w = g_queueWrite.load(std::memory_order_acquire);
while (r != w) {
const TriggerCmd& cmd = g_queue[r & (kQueueSize - 1)];
++r;
if (cmd.packGen != currentGen || pack == nullptr || cmd.pool >= kPoolCount) continue;
const auto& pool = pack->pools[cmd.pool];
if (cmd.clipIndex >= pool.size()) continue;

const int maxPoolVoices = MaxVoicesForPool(cmd.pool);
int poolActive = 0;
for (const auto& v : g_voices) {
if (v.active && !v.fadingOut && v.pool == cmd.pool) ++poolActive;
}
while (poolActive >= maxPoolVoices) {
FadeOldestMatching(true, cmd.pool);
--poolActive;
}

int totalActive = 0;
for (const auto& v : g_voices) {
if (v.active && !v.fadingOut) ++totalActive;
}
while (totalActive >= kMaxConcurrentNonFadingVoices) {
FadeOldestMatching(false, 0);
--totalActive;
}

size_t slot = 0;
bool foundFree = false;
for (size_t i = 0; i < kMaxVoices; ++i) {
if (!g_voices[i].active) { slot = i; foundFree = true; break; }
}
if (!foundFree) {
float minEnv = 2.0f;
uint32_t oldest = UINT32_MAX;
for (size_t i = 0; i < kMaxVoices; ++i) {
if (g_voices[i].fadingOut && g_voices[i].fadeOutEnv < minEnv) {
minEnv = g_voices[i].fadeOutEnv;
slot = i;
} else if (minEnv > 1.5f && g_voices[i].ageSeq < oldest) {
oldest = g_voices[i].ageSeq;
slot = i;
}
}
}

auto& v = g_voices[slot];
v.clip = &pool[cmd.clipIndex];
v.pos = 0.0;
v.gain = cmd.gain;
v.pitch = cmd.pitch;
v.panL = cmd.panL;
v.panR = cmd.panR;
v.delayFrames = static_cast<uint32_t>((static_cast<uint64_t>(cmd.delayMs) * sampleRate) / 1000u);
v.playedFrames = 0;
v.fadeInFrames = std::max<uint32_t>(1u, sampleRate / 50u);
v.ageSeq = ++g_voiceAgeSeq;
v.pool = cmd.pool;
v.fadeOutEnv = 1.0f;
v.fadingOut = false;
v.active = true;
}
g_queueRead.store(r, std::memory_order_release);
}

void MixIntoOutput(uintptr_t ring, void* output, unsigned long frameCount) {
if (!g_masterEnabled.load(std::memory_order_relaxed) || frameCount == 0 || output == nullptr) return;
uint16_t channels = 0; uint32_t sampleRate = 0;
const auto fmt = ReadSampleFormat(ring, channels, sampleRate);
if (!fmt || channels == 0 || sampleRate == 0) {
if (!g_badFormatReported.exchange(true)) g_pendingStatus.fetch_or(kFormatBad);
return;
}

g_inCallback.fetch_add(1, std::memory_order_acq_rel);
const CrowdPack* pack = g_activePack.load(std::memory_order_acquire);
const uint32_t curGen = g_packGen.load(std::memory_order_acquire);
if (curGen != g_audioPackGen) {
g_audioPackGen = curGen;
g_busGain = 1.0f;
for (int i = 0; i < 4; ++i) { g_bedPos[i] = 0.0; g_bedEnv[i] = 0.0f; }
for (auto& v : g_voices) v.active = false;
}
const uint32_t stopGen = g_stopVoicesGen.load(std::memory_order_acquire);
if (stopGen != g_audioStopGen) {
g_audioStopGen = stopGen;
for (auto& v : g_voices) if (v.active) v.fadingOut = true;
}

DrainTriggerQueue(pack, curGen, sampleRate);

if (pack != nullptr) {
const float masterGain = g_masterGain.load(std::memory_order_relaxed);
const float bedGain = g_bedGain.load(std::memory_order_relaxed);
const float reactionGain = g_reactionGain.load(std::memory_order_relaxed);
const float gateTarget = g_bedsActive.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
float targets[4];
for (int i = 0; i < 4; ++i) targets[i] = g_targetBedWeight[i].load(std::memory_order_relaxed);

const float sr = static_cast<float>(sampleRate);
const float bedAlpha = 1.0f - std::exp(-1.0f / (0.45f * sr));
const float gateAlpha = 1.0f - std::exp(-1.0f / (0.09f * sr));
const float limAttack = 1.0f - std::exp(-1.0f / (0.0015f * sr));
const float limRelease = 1.0f - std::exp(-1.0f / (0.18f * sr));
const float fadeOutStep = 1.0f / std::max(1.0f, 0.045f * sr);
const double invSr = 1.0 / static_cast<double>(sampleRate);

bool anyBedActive = (g_bedsGateEnv > 0.0005f || gateTarget > 0.0f);
bool anyVoiceActive = false;
for (const auto& v : g_voices) if (v.active) { anyVoiceActive = true; break; }

if ((anyBedActive || anyVoiceActive) && masterGain > 0.0005f) {
for (unsigned long f = 0; f < frameCount; ++f) {
g_bedsGateEnv += (gateTarget - g_bedsGateEnv) * gateAlpha;
float crowdL = 0.0f, crowdR = 0.0f;

if (g_bedsGateEnv > 0.0005f && bedGain > 0.0005f) {
const float bedScale = g_bedsGateEnv * bedGain;
for (int b = 0; b < 4; ++b) {
g_bedEnv[b] += (targets[b] - g_bedEnv[b]) * bedAlpha;
const StereoClip& clip = pack->beds[b];
if (clip.frames == 0) continue;
if (g_bedEnv[b] > 0.0005f) {
float sL = 0.0f, sR = 0.0f;
SampleLinearStereo(clip, g_bedPos[b], true, sL, sR);
const float g = g_bedEnv[b] * bedScale;
crowdL += sL * g; crowdR += sR * g;
}
g_bedPos[b] += static_cast<double>(clip.sampleRate) * invSr;
if (g_bedPos[b] >= static_cast<double>(clip.frames)) g_bedPos[b] -= static_cast<double>(clip.frames);
}
}

if (anyVoiceActive && reactionGain > 0.0005f) {
for (auto& v : g_voices) {
if (!v.active || v.clip == nullptr || v.clip->frames == 0) continue;
if (v.fadingOut) {
v.fadeOutEnv -= fadeOutStep;
if (v.fadeOutEnv <= 0.0f) { v.active = false; continue; }
}
if (v.delayFrames > 0) { --v.delayFrames; continue; }

float sL = 0.0f, sR = 0.0f;
SampleLinearStereo(*v.clip, v.pos, false, sL, sR);
const float inEnv = (v.playedFrames < v.fadeInFrames)
? (static_cast<float>(v.playedFrames) / static_cast<float>(v.fadeInFrames)) : 1.0f;
++v.playedFrames;
const float g = v.gain * reactionGain * inEnv * v.fadeOutEnv;
crowdL += sL * g * v.panL;
crowdR += sR * g * v.panR;
v.pos += static_cast<double>(v.clip->sampleRate) * static_cast<double>(v.pitch) * invSr;
if (v.pos >= static_cast<double>(v.clip->frames - 1)) v.active = false;
}
}

crowdL *= masterGain;
crowdR *= masterGain;
constexpr float kCrowdCeiling = 0.56f;
const float peak = std::max(std::abs(crowdL), std::abs(crowdR));
const float targetGr = (peak > kCrowdCeiling) ? (kCrowdCeiling / peak) : 1.0f;
const float limAlpha = (targetGr < g_busGain) ? limAttack : limRelease;
g_busGain += (targetGr - g_busGain) * limAlpha;
crowdL = std::clamp(crowdL * g_busGain, -0.65f, 0.65f);
crowdR = std::clamp(crowdR * g_busGain, -0.65f, 0.65f);

if (*fmt == SampleFormat::Float32) {
auto* dst = reinterpret_cast<float*>(output) + f * channels;
if (channels >= 2) {
dst[0] = SoftMasterSum(dst[0] + crowdL);
dst[1] = SoftMasterSum(dst[1] + crowdR);
} else {
dst[0] = SoftMasterSum(dst[0] + 0.5f * (crowdL + crowdR));
}
} else if (*fmt == SampleFormat::Int16) {
auto* dst = reinterpret_cast<int16_t*>(output) + f * channels;
constexpr float kInv16 = 1.0f / 32768.0f;
if (channels >= 2) {
const float l = SoftMasterSum(static_cast<float>(dst[0]) * kInv16 + crowdL);
const float r = SoftMasterSum(static_cast<float>(dst[1]) * kInv16 + crowdR);
dst[0] = static_cast<int16_t>(std::clamp(l * 32767.0f, -32768.0f, 32767.0f));
dst[1] = static_cast<int16_t>(std::clamp(r * 32767.0f, -32768.0f, 32767.0f));
} else {
const float m = SoftMasterSum(static_cast<float>(dst[0]) * kInv16 + 0.5f * (crowdL + crowdR));
dst[0] = static_cast<int16_t>(std::clamp(m * 32767.0f, -32768.0f, 32767.0f));
}
} else if (*fmt == SampleFormat::Int32) {
auto* dst = reinterpret_cast<int32_t*>(output) + f * channels;
constexpr double kScale = 2147483647.0;
constexpr double kInv32 = 1.0 / 2147483648.0;
if (channels >= 2) {
const float l = SoftMasterSum(static_cast<float>(static_cast<double>(dst[0]) * kInv32) + crowdL);
const float r = SoftMasterSum(static_cast<float>(static_cast<double>(dst[1]) * kInv32) + crowdR);
dst[0] = static_cast<int32_t>(std::clamp(static_cast<double>(l) * kScale, -2147483648.0, 2147483647.0));
dst[1] = static_cast<int32_t>(std::clamp(static_cast<double>(r) * kScale, -2147483648.0, 2147483647.0));
} else {
const float m = SoftMasterSum(static_cast<float>(static_cast<double>(dst[0]) * kInv32) + 0.5f * (crowdL + crowdR));
dst[0] = static_cast<int32_t>(std::clamp(static_cast<double>(m) * kScale, -2147483648.0, 2147483647.0));
}
}
}
} else {
g_busGain = 1.0f;
}
}
g_inCallback.fetch_sub(1, std::memory_order_release);
}

void MixIntoOutputSafely(uintptr_t ring, void* output, unsigned long frameCount) {
__try { MixIntoOutput(ring, output, frameCount); }
__except (EXCEPTION_EXECUTE_HANDLER) {
g_audioFaulted.store(true, std::memory_order_release);
g_pendingStatus.fetch_or(kAudioFaulted);
}
}

int __cdecl OutputCallbackHook(const void* input, void* output, unsigned long frameCount,
const void* timeInfo, unsigned long statusFlags, void* userData) {
const int result = g_originalOutput(input, output, frameCount, timeInfo, statusFlags, userData);
if (output != nullptr && userData != nullptr && !g_audioFaulted.load(std::memory_order_relaxed))
MixIntoOutputSafely(reinterpret_cast<uintptr_t>(userData), output, frameCount);
return result;
}

uintptr_t FindOutputCallback(bool& alreadyChained) {
alreadyChained = false;
const uintptr_t known = Offsets::func_wwiseOutputCallback.Get();
if (known != 0 && !MemUtil::IsBadReadPtr(reinterpret_cast<const void*>(known))) {
if (MemUtil::MatchesBytes(known, kOutputCallbackPrologue)) return known;
if (*reinterpret_cast<const unsigned char*>(known) == 0xE9) { alreadyChained = true; return known; }
}
return MemUtil::FindPattern<uintptr_t>(MemUtil::GetTextSectionAddress(), MemUtil::GetTextSectionLength(),
const_cast<PBYTE>(kOutputCallbackSignature), kOutputCallbackMask);
}

} // namespace

void InstallHook() {
if (g_hookAttempted.exchange(true)) return;
bool chained = false;
const uintptr_t target = FindOutputCallback(chained);
if (target == 0) { g_pendingStatus.fetch_or(kHookFailed); return; }
g_originalOutput = reinterpret_cast<OutputCallback>(DetourFunction(
reinterpret_cast<PBYTE>(target), reinterpret_cast<PBYTE>(OutputCallbackHook)));
if (g_originalOutput != nullptr) {
g_hookInstalled.store(true, std::memory_order_release);
g_pendingStatus.fetch_or(kHookInstalled | (chained ? kHookChained : 0));
} else g_pendingStatus.fetch_or(kHookFailed);
}

bool IsHooked() { return g_hookInstalled.load(std::memory_order_acquire) && !g_audioFaulted.load(std::memory_order_relaxed); }

void LogStatus() {
const int status = g_pendingStatus.exchange(0);
if (status & kHookInstalled)
LOG_INFO("(DynamicCrowd) Hooked Wwise output callback" << ((status & kHookChained) ? " (chained cleanly after existing audio hook)" : "") << std::endl);
if (status & kHookFailed)   LOG_ERROR("(DynamicCrowd) Couldn't hook Wwise output callback" << std::endl);
if (status & kFormatBad)    LOG_ERROR("(DynamicCrowd) Unsupported Wwise output format" << std::endl);
if (status & kAudioFaulted) LOG_ERROR("(DynamicCrowd) Audio callback faulted and was switched off" << std::endl);
}

std::vector<std::string> DiscoverPacks(const std::filesystem::path& packsRoot) {
std::vector<std::string> names;
std::error_code ec;
if (!std::filesystem::exists(packsRoot, ec) || !std::filesystem::is_directory(packsRoot, ec)) return names;
for (const auto& entry : std::filesystem::directory_iterator(packsRoot, ec)) {
if (!entry.is_directory(ec)) continue;
if (std::filesystem::exists(entry.path() / "beds", ec) || std::filesystem::exists(entry.path() / "stingers", ec))
names.push_back(entry.path().filename().string());
}
std::sort(names.begin(), names.end());
return names;
}

PackSummary LoadPack(const std::filesystem::path& packDir) {
auto* next = new CrowdPack();
next->name = packDir.filename().string();
const std::filesystem::path bedsDir = packDir / "beds";
static constexpr const char* kBedFiles[4] = { "1_danger.wav", "2_poor.wav", "3_norm.wav", "4_good.wav" };
for (int i = 0; i < 4; ++i) if (LoadWavFile(bedsDir / kBedFiles[i], next->beds[i])) ++next->bedCount;

StereoClip introClip;
if (LoadWavFile(bedsDir / "0_intro.wav", introClip))
next->pools[static_cast<size_t>(CrowdPool::Intro)].push_back(std::move(introClip));

LoadFolderIntoPool(packDir / "transitions" / "to_bad",      next->pools[static_cast<size_t>(CrowdPool::ToBad)]);
LoadFolderIntoPool(packDir / "transitions" / "to_good",     next->pools[static_cast<size_t>(CrowdPool::ToGood)]);
LoadFolderIntoPool(packDir / "transitions" / "recover",     next->pools[static_cast<size_t>(CrowdPool::Recover)]);
LoadFolderIntoPool(packDir / "transitions" / "cool_down",   next->pools[static_cast<size_t>(CrowdPool::CoolDown)]);
LoadFolderIntoPool(packDir / "stingers"    / "boo_burst",   next->pools[static_cast<size_t>(CrowdPool::BooBurst)]);
LoadFolderIntoPool(packDir / "stingers"    / "heckle",      next->pools[static_cast<size_t>(CrowdPool::Heckle)]);
{
std::error_code ec;
const auto heckleDir = packDir / "stingers" / "heckle";
if (std::filesystem::exists(heckleDir, ec)) {
for (const auto& entry : std::filesystem::directory_iterator(heckleDir, ec)) {
if (!entry.is_regular_file(ec)) continue;
auto fn = entry.path().filename().string();
std::transform(fn.begin(), fn.end(), fn.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
if (fn.find("this_guy_stinks") != std::string::npos && fn.ends_with(".wav")) {
StereoClip clip;
if (LoadWavFile(entry.path(), clip)) next->pools[static_cast<size_t>(CrowdPool::OutroStinks)].push_back(std::move(clip));
}
}
}
}
LoadFolderIntoPool(packDir / "stingers"    / "gasp",        next->pools[static_cast<size_t>(CrowdPool::Gasp)]);
LoadFolderIntoPool(packDir / "stingers"    / "cheer_burst", next->pools[static_cast<size_t>(CrowdPool::CheerBurst)]);
LoadFolderIntoPool(packDir / "stingers"    / "solo_scream", next->pools[static_cast<size_t>(CrowdPool::SoloScream)]);
LoadFolderIntoPool(packDir / "stingers"    / "outro_win",   next->pools[static_cast<size_t>(CrowdPool::OutroWin)]);
LoadFolderIntoPool(packDir / "stingers"    / "outro_boo",   next->pools[static_cast<size_t>(CrowdPool::OutroBoo)]);

g_poolMaxDurationSec.fill(0.0f);
for (size_t p = 0; p < kPoolCount; ++p) {
next->stingerCount += static_cast<int>(next->pools[p].size());
float maxSec = 0.0f;
for (const auto& clip : next->pools[p]) {
if (clip.sampleRate > 0) {
const float sec = static_cast<float>(clip.frames) / static_cast<float>(clip.sampleRate);
if (sec > maxSec) maxSec = sec;
}
}
g_poolMaxDurationSec[p] = maxSec;
}
for (auto& bag : g_bags) { bag.order.clear(); bag.cursor = 0; bag.lastPicked = static_cast<size_t>(-1); }

const CrowdPack* prev = g_activePack.exchange(next, std::memory_order_acq_rel);
g_packGen.fetch_add(1, std::memory_order_release);
if (prev != nullptr) {
for (int i = 0; i < 200 && g_inCallback.load(std::memory_order_acquire) > 0; ++i) Sleep(1);
delete prev;
}

g_summary = { next->name, next->bedCount, next->stingerCount, (next->bedCount > 0 || next->stingerCount > 0) };
LOG_INFO("(DynamicCrowd) Loaded pack '" << next->name << "' (" << next->bedCount << " beds, "
<< next->stingerCount << " bus-limited v17 stingers, OutroStinks="
<< next->pools[static_cast<size_t>(CrowdPool::OutroStinks)].size()
<< " @ " << g_poolMaxDurationSec[static_cast<size_t>(CrowdPool::OutroStinks)] << "s)" << std::endl);
return g_summary;
}

void UnloadPack() {
g_masterEnabled.store(false, std::memory_order_release);
g_bedsActive.store(false, std::memory_order_release);
const CrowdPack* prev = g_activePack.exchange(nullptr, std::memory_order_acq_rel);
g_packGen.fetch_add(1, std::memory_order_release);
if (prev != nullptr) {
for (int i = 0; i < 200 && g_inCallback.load(std::memory_order_acquire) > 0; ++i) Sleep(1);
delete prev;
}
g_poolMaxDurationSec.fill(0.0f);
g_summary = {};
}

PackSummary CurrentPackSummary() { return g_summary; }

float GetPoolMaxDurationSec(CrowdPool pool) {
const size_t idx = static_cast<size_t>(pool);
return (idx < kPoolCount) ? g_poolMaxDurationSec[idx] : 0.0f;
}

void SetMasterEnabled(bool enabled) { g_masterEnabled.store(enabled, std::memory_order_release); }
void SetBedsActive(bool active) { g_bedsActive.store(active, std::memory_order_release); }
void SetGains(float masterGain, float bedGain, float reactionGain) {
g_masterGain.store(std::clamp(masterGain, 0.0f, 2.0f), std::memory_order_relaxed);
g_bedGain.store(std::clamp(bedGain, 0.0f, 2.0f), std::memory_order_relaxed);
g_reactionGain.store(std::clamp(reactionGain, 0.0f, 2.0f), std::memory_order_relaxed);
}
void SetBedWeights(const std::array<float, 4>& weights) {
for (int i = 0; i < 4; ++i) g_targetBedWeight[i].store(std::clamp(weights[i], 0.0f, 1.5f), std::memory_order_relaxed);
}

bool TriggerPool(CrowdPool pool, float gainScale, float pan, uint32_t delayMs) {
const CrowdPack* pack = g_activePack.load(std::memory_order_acquire);
if (pack == nullptr) return false;
const size_t pIdx = static_cast<size_t>(pool);
if (pIdx >= kPoolCount) return false;
const size_t count = pack->pools[pIdx].size();
if (count == 0) return false;

ShuffleBag& bag = g_bags[pIdx];
if (bag.order.size() != count || bag.cursor >= bag.order.size()) {
bag.order.resize(count);
std::iota(bag.order.begin(), bag.order.end(), size_t{ 0 });
std::shuffle(bag.order.begin(), bag.order.end(), g_rng);
if (count > 1 && bag.order.front() == bag.lastPicked) std::swap(bag.order.front(), bag.order.back());
bag.cursor = 0;
}
const size_t chosen = bag.order[bag.cursor++];
bag.lastPicked = chosen;

std::uniform_real_distribution<float> gainJitter(0.92f, 1.06f);
std::uniform_real_distribution<float> pitchJitter(0.975f, 1.025f);
const float pitch = (pool == CrowdPool::Heckle || pool == CrowdPool::OutroStinks) ? 1.0f : pitchJitter(g_rng);

const float clampedPan = std::clamp(pan, -1.0f, 1.0f);
const float angle = (clampedPan + 1.0f) * 0.78539816339f;
const float panL = std::cos(angle) * 1.41421356f;
const float panR = std::sin(angle) * 1.41421356f;

const uint32_t w = g_queueWrite.load(std::memory_order_relaxed);
const uint32_t r = g_queueRead.load(std::memory_order_acquire);
if ((w - r) >= kQueueSize) return false;

TriggerCmd& cmd = g_queue[w & (kQueueSize - 1)];
cmd.packGen = g_packGen.load(std::memory_order_relaxed);
cmd.pool = static_cast<uint8_t>(pIdx);
cmd.clipIndex = static_cast<uint16_t>(chosen);
cmd.gain = std::clamp(gainScale * gainJitter(g_rng), 0.1f, 2.0f);
cmd.pitch = pitch;
cmd.panL = panL;
cmd.panR = panR;
cmd.delayMs = delayMs;
g_queueWrite.store(w + 1, std::memory_order_release);
return true;
}

bool TriggerLayered(CrowdPool pool, int layers, float gainScale) {
const int n = std::clamp(layers, 1, 3);
if (n == 1) return TriggerPool(pool, gainScale, 0.0f, 0);

std::uniform_int_distribution<int> flip(0, 1);
std::uniform_int_distribution<uint32_t> stagger(300u, 580u);
const float side = flip(g_rng) ? 1.0f : -1.0f;

bool ok = TriggerPool(pool, gainScale * 0.78f, side * -0.22f, 0);
ok = TriggerPool(pool, gainScale * 0.64f, side * 0.26f, stagger(g_rng)) || ok;
if (n >= 3) ok = TriggerPool(pool, gainScale * 0.50f, 0.0f, stagger(g_rng) + 400u) || ok;
return ok;
}

void StopAllOneShots() { g_stopVoicesGen.fetch_add(1, std::memory_order_release); }

} // namespace DynamicCrowd::Audio