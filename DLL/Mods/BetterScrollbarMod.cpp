#include "../stdafx.h"
#include "BetterScrollbarMod.hpp"
#include "../D3D/D3DHooks.hpp"
#include "../Lib/ImGUI/imgui.h"
#include "../MemUtil.hpp"
#include "../Framework/MenuRegistry.hpp"
#include "../Menu.hpp"
#include "GfxReadHook.hpp"
#include "../SettingEdits.hpp"
#include "../SettingsMenu.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

using Framework::DrawContext;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::DrawResult;
using Framework::ModContext;
using Framework::Numeric;
using Framework::SettingDefs;
using Framework::String;
using Framework::Toggle;

namespace {
constexpr char kEnabled[]       = "BetterScrollbarEnabled";
constexpr char kCustomEnabled[] = "BetterScrollbarCustomEnabled";
constexpr char kWidthPx[]       = "BetterScrollbarWidthPx";
constexpr char kStyle[]         = "BetterScrollbarStyle";
constexpr char kThumbColor[]    = "BetterScrollbarThumbUpColor";
constexpr char kThumbColor2[]   = "BetterScrollbarThumbColor2";
constexpr char kAnimate[]       = "BetterScrollbarAnimate";
constexpr char kAnimSpeed[]     = "BetterScrollbarAnimSpeed";
constexpr char kDefaultToken[]  = "DEFAULT";

// Hidden from the F9 "Mod Settings" list; still persisted in RSMods.ini.
constexpr char kHiddenParent[]  = "BetterScrollbarEnabled";
constexpr char kHiddenValue[]   = "__internal__";

constexpr uint32_t kStockThumbPreview = 0xFF383F44u;
constexpr uint32_t kDefaultColor2     = 0xFF00D1FFu;
constexpr uint32_t kKnownTrackHash    = 0x03D081DBu;
constexpr uint32_t kKnownThumbHash    = 0x660B4421u;

constexpr int kStockWidthPx       = 8;
constexpr int kDefaultWidthPx     = 20;
constexpr int kMinLiveWidthPx     = 8;
constexpr int kMaxLiveWidthPx     = 27;
constexpr int kMaxWidthStep       = kMaxLiveWidthPx - kMinLiveWidthPx + 1;
constexpr int kStockCanvasWidthPx = 16;
constexpr int kMaxNativeWidthPx   = 30;
constexpr int kDefaultAnimSpeed   = 4;
constexpr float kPi               = 3.14159265359f;
constexpr float kTwoPi            = 6.28318530718f;

constexpr int kOrigTexW   = 16;
constexpr int kOrigTexH   = 64;
constexpr int kCustomTexW = 128;
constexpr int kCustomTexH = 256;

constexpr uintptr_t kFileNameOffset = 0x0C;
constexpr int kExpectedCommonLibSize = 492301;
constexpr int kExpectedLasSongsListSize = 95418;

enum class ColorStyle : int { Solid = 0, Gradient = 1, Rainbow = 2 };

bool g_hooksRegistered = false;
bool g_gfxHookRegistered = false;
std::atomic<bool> g_texCacheClearRequested{ false };
std::atomic<uint64_t> g_thumbVisibleFrame{ 0 };
std::atomic<uint64_t> g_renderFrameId{ 0 };
std::atomic<uint32_t> g_pendingLogMask{ 0 };
constexpr uint32_t kLogCommonLib = 1u << 0;
constexpr uint32_t kLogGrid = 1u << 1;
constexpr uint32_t kLogLasHitbox = 1u << 2;
constexpr uint32_t kLogLasDepth = 1u << 3;
constexpr uint32_t kLogLasXPos = 1u << 4;
constexpr uint32_t kLogLasBottom = 1u << 5;

std::atomic<bool>     g_modEnabled{ true };
std::atomic<bool>     g_bootEnabled{ true };
std::atomic<bool>     g_bootStateCaptured{ false };
std::atomic<bool>     g_customEnabled{ true };
std::atomic<int>      g_widthPx{ kDefaultWidthPx };
std::atomic<int>      g_style{ static_cast<int>(ColorStyle::Solid) };
std::atomic<bool>     g_useCustomColor{ false };
std::atomic<uint32_t> g_thumbColor{ kStockThumbPreview };
std::atomic<uint32_t> g_thumbColor2{ kDefaultColor2 };
std::atomic<bool>     g_animate{ false };
std::atomic<int>      g_animSpeed{ kDefaultAnimSpeed };
std::atomic<bool>     g_texDirty{ true };
std::atomic<bool>     g_colorDirty{ true };
std::atomic<bool>     g_hsvSyncNeeded{ true };

std::atomic<int> g_commonLibPatched{ 0 };
std::atomic<int> g_gridPatched{ 0 };
std::atomic<int> g_lasHitboxPatched{ 0 };
std::atomic<int> g_lasDepthPatched{ 0 };
std::atomic<int> g_lasXPosPatched{ 0 };
std::atomic<int> g_lasBottomPatched{ 0 };

// Render-thread owned D3D9 textures and captured stock 16x64 artwork
IDirect3DTexture9* g_thumbTex = nullptr;
IDirect3DTexture9* g_trackTex = nullptr;

std::array<uint32_t, kOrigTexW * kOrigTexH> g_origThumb{};
std::array<uint32_t, kOrigTexW * kOrigTexH> g_origTrack{};
bool  g_haveOrigThumb = false;
bool  g_haveOrigTrack = false;
float g_thumbAvgLuma = 62.0f;
float g_trackRgb[3] = { 104.0f, 104.0f, 104.0f };
float g_trackAlpha  = 112.0f;
float g_thumbRgb[3] = { 56.0f, 63.0f, 68.0f };

// Precomputed pill/stock shape mask so animated gradients only do fast integer color fills.
struct MaskPixel {
	uint8_t alpha = 0;
	uint8_t weight = 0;
};

std::array<MaskPixel, kCustomTexW * kCustomTexH> g_thumbMask{};
bool g_haveThumbMask = false;
int  g_maskMinX = 0;
int  g_maskMaxX = kCustomTexW - 1;

// Render-thread animation & proportional-scaling state
uint64_t g_frameId = 0;
uint64_t g_trackDrawFrame = 0;
uint64_t g_lastThumbDrawFrame = 0;
float    g_trackC1[4] = {};
float    g_builtThumbCapScaleY = 1.0f;
float    g_activeThumbScaleY = 1.0f;
float    g_animPhase = 0.0f;
std::chrono::steady_clock::time_point g_lastAnimTime = std::chrono::steady_clock::now();

// Unified color wheel & locked-aspect window UI state (RenderThread / ImGui only)
enum class WheelDragPart { None, Ring, Tri };
float         g_gradHsv[2][3] = { { 0.56f, 0.18f, 0.27f }, { 0.53f, 1.0f, 1.0f } };
int           g_activeStop = 0;
WheelDragPart g_dragPart = WheelDragPart::None;
int           g_dragStop = 0;
bool          g_hsvInitialized = false;

constexpr float kMinUiScale = 0.80f;
constexpr float kMaxUiScale = 1.65f;
float  g_uiScale = 1.0f;
bool   g_resizing = false;
std::atomic<bool> g_windowOpen{ false };
ImVec2 g_resizeGripOffset(0.0f, 0.0f);
struct Tex16x64Stats {
	uint32_t hash = 0;
	uint32_t visPixels = 0;
	uint32_t avgA = 0;
	uint32_t chroma = 0;
	float    unpremultR = 60.0f;
	float    unpremultG = 60.0f;
	float    unpremultB = 60.0f;
	float    avgInteriorLuma = 62.0f;
};

enum class TexRole : uint8_t { None, Track, Thumb };

struct CachedTex {
	TexRole role = TexRole::None;
	UINT width = 0;
	UINT height = 0;
	D3DFORMAT format = D3DFMT_UNKNOWN;
	D3DPOOL pool = D3DPOOL_DEFAULT;
	DWORD usage = 0;
};

std::unordered_map<IDirect3DBaseTexture9*, CachedTex> g_texCache;

constexpr std::array<uint32_t, 4> kShapeOffsets = {
	0xFEDFu, 0xFF47u, 0xFFB1u, 0x10019u
};

constexpr std::array<uint8_t, 37> kShapeTemplate = {
	0xD4, 0x02, 0x60, 0x00, 0x0A, 0x00, 0x00, 0x28, 0x00, 0x01, 0x41, 0x22, 0x00,
	0xD9, 0x40, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x10, 0x15, 0x4A, 0x00, 0x01,
	0xE9, 0x50, 0x0E, 0x0B, 0x03, 0xA6, 0xC0, 0x38, 0x14, 0x00, 0x00
};

struct ScalingGridPatch {
	uint32_t baseOffset;
	uint8_t  expectedByte5;
};

constexpr std::array<ScalingGridPatch, 4> kScalingGridPatches = {{
	{ 0xFF1Cu,  0xC5u },
	{ 0xFF84u,  0x65u },
	{ 0xFFEEu,  0x25u },
	{ 0x10056u, 0x25u },
}};

constexpr std::array<uint32_t, 6> kLasThumbHitboxOffsets = {
	0x148BBu, 0x148CBu, 0x148DBu, 0x148E9u, 0x148FAu, 0x14908u
};

constexpr uint32_t kDepthPatchBase = 0x149F2u;
constexpr std::array<uint8_t, 18> kDepthExpected = {
	0x96u, 0x11u, 0x00u, 0x04u, 0x04u, 0x08u, 0x78u, 0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u, 0x01u
};
constexpr std::array<uint8_t, 18> kDepthReplacement = {
	0x96u, 0x09u, 0x00u, 0x04u, 0x04u, 0x08u, 0x78u, 0x07u, 0x9Fu, 0x86u, 0x01u, 0x00u,
	0x4Fu,
	0x99u, 0x02u, 0x00u, 0x0Au, 0x00u
};

constexpr uint32_t kXPosPatchBase = 0x16CF6u;
constexpr std::array<uint8_t, 4> kXPosExpected    = { 0x02u, 0x00u, 0x00u, 0x00u };
constexpr std::array<uint8_t, 4> kXPosReplacement = { 0xFEu, 0xFFu, 0xFFu, 0xFFu };

constexpr uint32_t kBottomFixBase = 0x15F15u;
constexpr std::array<uint8_t, 8> kBottomFixExpected = {
	0x96u, 0x04u, 0x00u, 0x04u, 0x01u, 0x08u, 0x15u, 0x4Eu
};
constexpr bool kBottomFixHasExactIdx = true;
constexpr std::array<uint8_t, 8> kBottomFixReplacement = {
	0x96u, 0x05u, 0x00u, 0x07u, 0x10u, 0x00u, 0x00u, 0x00u
};

enum class TargetGfx { None, CommonLib, LasSongsList };

int ActiveCanvasWidth() {
	return (g_commonLibPatched.load(std::memory_order_relaxed) > 0)
		? kMaxNativeWidthPx
		: kStockCanvasWidthPx;
}

std::string ToHex8(uint32_t v) {
	char buf[16]{};
	std::snprintf(buf, sizeof(buf), "%08X", v);
	return buf;
}

bool ParseSavedColor(const std::string& s, uint32_t fallback, uint32_t& outColor) {
	if (s.empty() || s == kDefaultToken || s == "default") {
		outColor = fallback;
		return false;
	}
	char* end = nullptr;
	const unsigned long val = std::strtoul(s.c_str(), &end, 16);
	if (end == s.c_str() || val == 0ul) {
		outColor = fallback;
		return false;
	}
	outColor = 0xFF000000u | (static_cast<uint32_t>(val) & 0x00FFFFFFu);
	return true;
}

void SaveSetting(const char* key, const std::string& val, const char* label, bool isInt) {
	SettingEdits::Apply({ key, "Mod Settings", key, val, label, isInt });
}

void HsvToRgbBytes(float h, float s, float v, uint32_t& outR, uint32_t& outG, uint32_t& outB) {
	h -= std::floor(h);
	const float sector = h * 6.0f;
	const int idx = static_cast<int>(sector) % 6;
	const float f = sector - std::floor(sector);
	const float p = v * (1.0f - s);
	const float q = v * (1.0f - f * s);
	const float t = v * (1.0f - (1.0f - f) * s);

	float r = v, g = t, b = p;
	switch (idx) {
	case 0: r = v; g = t; b = p; break;
	case 1: r = q; g = v; b = p; break;
	case 2: r = p; g = v; b = t; break;
	case 3: r = p; g = q; b = v; break;
	case 4: r = t; g = p; b = v; break;
	default: r = v; g = p; b = q; break;
	}
	outR = static_cast<uint32_t>(std::clamp(static_cast<int>(r * 255.0f + 0.5f), 0, 255));
	outG = static_cast<uint32_t>(std::clamp(static_cast<int>(g * 255.0f + 0.5f), 0, 255));
	outB = static_cast<uint32_t>(std::clamp(static_cast<int>(b * 255.0f + 0.5f), 0, 255));
}

uint32_t HsvToArgb(float h, float s, float v) {
	uint32_t r = 0, g = 0, b = 0;
	HsvToRgbBytes(h, s, v, r, g, b);
	return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void ArgbToHsv(uint32_t argb, float outHsv[3], bool preserveHueIfGray = false) {
	const float r = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
	const float g = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
	const float b = static_cast<float>(argb & 0xFFu) / 255.0f;
	const float mx = (std::max)(r, (std::max)(g, b));
	const float mn = (std::min)(r, (std::min)(g, b));
	const float d = mx - mn;

	if (d > 1e-5f) {
		float h = 0.0f;
		if (mx == r)      h = std::fmod((g - b) / d + 6.0f, 6.0f) / 6.0f;
		else if (mx == g) h = ((b - r) / d + 2.0f) / 6.0f;
		else              h = ((r - g) / d + 4.0f) / 6.0f;
		outHsv[0] = h;
	} else if (!preserveHueIfGray) {
		outHsv[0] = 0.0f;
	}
	outHsv[1] = (mx > 1e-5f) ? (d / mx) : 0.0f;
	outHsv[2] = mx;
}
// Perceptual Oklab / Oklch color space so gradients stay bright and vivid across the middle.
struct Oklab {
	float L = 0.0f;
	float a = 0.0f;
	float b = 0.0f;
};

float SrgbToLinear(float c) {
	return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float LinearToSrgb(float c) {
	c = std::clamp(c, 0.0f, 1.0f);
	return (c <= 0.0031308f) ? (12.92f * c) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
}

Oklab ArgbToOklab(uint32_t argb) {
	const float r = SrgbToLinear(static_cast<float>((argb >> 16) & 0xFFu) / 255.0f);
	const float g = SrgbToLinear(static_cast<float>((argb >> 8) & 0xFFu) / 255.0f);
	const float b = SrgbToLinear(static_cast<float>(argb & 0xFFu) / 255.0f);

	const float l = 0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b;
	const float m = 0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b;
	const float s = 0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b;

	const float l_ = (l > 0.0f) ? std::cbrt(l) : 0.0f;
	const float m_ = (m > 0.0f) ? std::cbrt(m) : 0.0f;
	const float s_ = (s > 0.0f) ? std::cbrt(s) : 0.0f;

	return {
		0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_,
		1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_,
		0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_
	};
}

void OklabToRgbBytes(const Oklab& c, uint32_t& outR, uint32_t& outG, uint32_t& outB) {
	const float l_ = c.L + 0.3963377774f * c.a + 0.2158037573f * c.b;
	const float m_ = c.L - 0.1055613458f * c.a - 0.0638541728f * c.b;
	const float s_ = c.L - 0.0894841775f * c.a - 1.2914855480f * c.b;

	const float l = l_ * l_ * l_;
	const float m = m_ * m_ * m_;
	const float s = s_ * s_ * s_;

	const float r = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
	const float g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
	const float b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;

	outR = static_cast<uint32_t>(std::clamp(static_cast<int>(LinearToSrgb(r) * 255.0f + 0.5f), 0, 255));
	outG = static_cast<uint32_t>(std::clamp(static_cast<int>(LinearToSrgb(g) * 255.0f + 0.5f), 0, 255));
	outB = static_cast<uint32_t>(std::clamp(static_cast<int>(LinearToSrgb(b) * 255.0f + 0.5f), 0, 255));
}

void BlendOklab(const Oklab& lab1, const Oklab& lab2, float t, uint32_t& outR, uint32_t& outG, uint32_t& outB) {
	t = std::clamp(t, 0.0f, 1.0f);
	const Oklab mixed{
		lab1.L + (lab2.L - lab1.L) * t,
		lab1.a + (lab2.a - lab1.a) * t,
		lab1.b + (lab2.b - lab1.b) * t
	};
	OklabToRgbBytes(mixed, outR, outG, outB);
}
float ShapeGradientCurve(float u, float hold) {
	const float s = std::clamp((u - hold) / (1.0f - 2.0f * hold), 0.0f, 1.0f);
	const float smooth = s * s * (3.0f - 2.0f * s);
	return 0.72f * s + 0.28f * smooth;
}

float EvalGradientT(float v, bool animate, float phase) {
	if (!animate)
		return ShapeGradientCurve(v, 0.16f);

	float u = v - phase;
	u -= std::floor(u);
	const float tri = (u < 0.5f) ? (u * 2.0f) : ((1.0f - u) * 2.0f);
	return ShapeGradientCurve(tri, 0.12f);
}

float TexYToVisualV(float ty) {
	if (ty < 0.25f) return ty * (0.16f / 0.25f);
	if (ty <= 0.75f) return 0.16f + (ty - 0.25f) * (0.68f / 0.50f);
	return 0.84f + (ty - 0.75f) * (0.16f / 0.25f);
}

bool AnalyzeAndCapture16x64Safe(const uint8_t* pBits, int pitch, Tex16x64Stats& out, uint32_t* outPixels) {
	__try {
		const size_t stride = (pitch >= kOrigTexW * 4) ? static_cast<size_t>(pitch) : static_cast<size_t>(kOrigTexW * 4);
		uint32_t hash = 2166136261u;
		uint32_t vis = 0, sumA = 0, sumR = 0, sumG = 0, sumB = 0;
		uint32_t sampleCount = 0;
		double sumUR = 0.0, sumUG = 0.0, sumUB = 0.0, sumLuma = 0.0;

		for (size_t y = 0; y < static_cast<size_t>(kOrigTexH); ++y) {
			const uint8_t* row = pBits + y * stride;
			for (size_t x = 0; x < static_cast<size_t>(kOrigTexW); ++x) {
				const uint8_t b = row[x * 4u + 0u];
				const uint8_t g = row[x * 4u + 1u];
				const uint8_t r = row[x * 4u + 2u];
				const uint8_t a = row[x * 4u + 3u];
				hash ^= b; hash *= 16777619u;
				hash ^= g; hash *= 16777619u;
				hash ^= r; hash *= 16777619u;
				hash ^= a; hash *= 16777619u;

				outPixels[y * kOrigTexW + x] =
					(static_cast<uint32_t>(a) << 24) |
					(static_cast<uint32_t>(r) << 16) |
					(static_cast<uint32_t>(g) << 8) |
					static_cast<uint32_t>(b);

				if (a >= 16u) {
					++vis;
					sumA += a;
					sumR += r;
					sumG += g;
					sumB += b;
					if (a >= 64u) {
						const double invA = 255.0 / static_cast<double>(a);
						const double ur = (r * invA < 255.0) ? (r * invA) : 255.0;
						const double ug = (g * invA < 255.0) ? (g * invA) : 255.0;
						const double ub = (b * invA < 255.0) ? (b * invA) : 255.0;
						sumUR += ur;
						sumUG += ug;
						sumUB += ub;
						sumLuma += 0.299 * ur + 0.587 * ug + 0.114 * ub;
						++sampleCount;
					}
				}
			}
		}

		out.hash = (hash == 0u) ? 1u : hash;
		out.visPixels = vis;
		if (vis > 0u) {
			out.avgA = sumA / vis;
			const uint32_t avgR = sumR / vis;
			const uint32_t avgG = sumG / vis;
			const uint32_t avgB = sumB / vis;
			uint32_t mx = avgR; if (avgG > mx) mx = avgG; if (avgB > mx) mx = avgB;
			uint32_t mn = avgR; if (avgG < mn) mn = avgG; if (avgB < mn) mn = avgB;
			out.chroma = mx - mn;
		}
		if (sampleCount > 0u) {
			out.unpremultR = static_cast<float>(sumUR / static_cast<double>(sampleCount));
			out.unpremultG = static_cast<float>(sumUG / static_cast<double>(sampleCount));
			out.unpremultB = static_cast<float>(sumUB / static_cast<double>(sampleCount));
			out.avgInteriorLuma = static_cast<float>(sumLuma / static_cast<double>(sampleCount));
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

uint32_t SampleBilinearStock(const std::array<uint32_t, kOrigTexW * kOrigTexH>& src, float fx, float fy) {
	const int x0 = static_cast<int>(std::floor(fx));
	const int y0 = static_cast<int>(std::floor(fy));
	const float tx = fx - static_cast<float>(x0);
	const float ty = fy - static_cast<float>(y0);

	auto getPx = [&](int x, int y) -> uint32_t {
		if (x < 0 || x >= kOrigTexW || y < 0 || y >= kOrigTexH) return 0u;
		return src[y * kOrigTexW + x];
	};

	const uint32_t c00 = getPx(x0, y0);
	const uint32_t c10 = getPx(x0 + 1, y0);
	const uint32_t c01 = getPx(x0, y0 + 1);
	const uint32_t c11 = getPx(x0 + 1, y0 + 1);

	auto bilerp = [&](int shift) -> uint32_t {
		const float v00 = static_cast<float>((c00 >> shift) & 0xFFu);
		const float v10 = static_cast<float>((c10 >> shift) & 0xFFu);
		const float v01 = static_cast<float>((c01 >> shift) & 0xFFu);
		const float v11 = static_cast<float>((c11 >> shift) & 0xFFu);
		const float top = v00 + (v10 - v00) * tx;
		const float bot = v01 + (v11 - v01) * tx;
		return static_cast<uint32_t>(std::clamp(static_cast<int>(top + (bot - top) * ty + 0.5f), 0, 255));
	};

	const uint32_t a = bilerp(24);
	if (a == 0u) return 0u;
	return (a << 24) | (bilerp(16) << 16) | (bilerp(8) << 8) | bilerp(0);
}

void BuildStockCenteredTexture(IDirect3DTexture9* tex,
							   const std::array<uint32_t, kOrigTexW * kOrigTexH>& src,
							   float canvasW,
							   float centerPx) {
	if (!tex) return;
	D3DLOCKED_RECT lr{};
	if (FAILED(tex->LockRect(0, &lr, nullptr, 0)) || !lr.pBits) return;

	auto* base = static_cast<uint8_t*>(lr.pBits);
	for (int y = 0; y < kCustomTexH; ++y) {
		auto* row = reinterpret_cast<uint32_t*>(base + y * lr.Pitch);
		const float py = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kCustomTexH)) * static_cast<float>(kOrigTexH);
		const float srcY = py - 0.5f;

		for (int x = 0; x < kCustomTexW; ++x) {
			const float px = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kCustomTexW)) * canvasW;
			const float srcX = (px - centerPx) + (static_cast<float>(kOrigTexW) * 0.5f) - 0.5f;
			row[x] = (srcX < -1.0f || srcX > static_cast<float>(kOrigTexW))
				? 0u
				: SampleBilinearStock(src, srcX, srcY);
		}
	}
	tex->UnlockRect(0);
}

void BuildTrackPillTexture(IDirect3DTexture9* tex,
						   float canvasW,
						   float centerPx,
						   int widthPx,
						   float baseR, float baseG, float baseB,
						   float maxAlpha) {
	if (!tex) return;
	D3DLOCKED_RECT lr{};
	if (FAILED(tex->LockRect(0, &lr, nullptr, 0)) || !lr.pBits) return;

	const float maxVisW = canvasW - 1.0f;
	const float visW = std::clamp(static_cast<float>(widthPx), static_cast<float>(kMinLiveWidthPx), maxVisW);
	const float cx = centerPx;
	const float cy = static_cast<float>(kOrigTexH) * 0.5f;
	const float hw = visW * 0.5f;
	const float hh = 31.5f;
	const float r  = std::clamp(hw, 3.5f, 14.5f);

	auto* base = static_cast<uint8_t*>(lr.pBits);
	for (int y = 0; y < kCustomTexH; ++y) {
		auto* row = reinterpret_cast<uint32_t*>(base + y * lr.Pitch);
		const float py = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kCustomTexH)) * static_cast<float>(kOrigTexH);
		const float sy = std::fabs(py - cy) - (hh - r);

		for (int x = 0; x < kCustomTexW; ++x) {
			const float px = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kCustomTexW)) * canvasW;
			const float sx = std::fabs(px - cx) - (hw - r);

			const float ox = (sx > 0.0f) ? sx : 0.0f;
			const float oy = (sy > 0.0f) ? sy : 0.0f;
			const float dist = std::hypot(ox, oy) + (std::min)((std::max)(sx, sy), 0.0f) - r;

			const float cov = std::clamp(0.5f - dist / 0.85f, 0.0f, 1.0f);
			const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<int>(cov * maxAlpha + 0.5f), 0, 255));
			if (a == 0u) {
				row[x] = 0u;
				continue;
			}

			const float rim = std::clamp((-dist) / 1.25f, 0.0f, 1.0f);
			const float shade = 0.82f + 0.18f * rim;
			const float aNorm = static_cast<float>(a) / 255.0f;
			const uint32_t outR = static_cast<uint32_t>(std::clamp(static_cast<int>(baseR * shade * aNorm + 0.5f), 0, static_cast<int>(a)));
			const uint32_t outG = static_cast<uint32_t>(std::clamp(static_cast<int>(baseG * shade * aNorm + 0.5f), 0, static_cast<int>(a)));
			const uint32_t outB = static_cast<uint32_t>(std::clamp(static_cast<int>(baseB * shade * aNorm + 0.5f), 0, static_cast<int>(a)));
			row[x] = (a << 24) | (outR << 16) | (outG << 8) | outB;
		}
	}
	tex->UnlockRect(0);
}

void RebuildThumbMask(float canvasW, float stockCenterPx, int widthPx, float verticalScaleY) {
	int minX = kCustomTexW;
	int maxX = -1;

	if (widthPx <= kDefaultWidthPx) {
		const float safeAvgLuma = (g_thumbAvgLuma > 8.0f) ? g_thumbAvgLuma : 62.0f;
		for (int y = 0; y < kCustomTexH; ++y) {
			const float py = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kCustomTexH)) * static_cast<float>(kOrigTexH);
			const float srcY = py - 0.5f;
			for (int x = 0; x < kCustomTexW; ++x) {
				const float px = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kCustomTexW)) * canvasW;
				const float srcX = (px - stockCenterPx) + (static_cast<float>(kOrigTexW) * 0.5f) - 0.5f;
				uint32_t spx = 0u;
				if (srcX >= -1.0f && srcX <= static_cast<float>(kOrigTexW))
					spx = SampleBilinearStock(g_origThumb, srcX, srcY);

				const uint32_t a = (spx >> 24) & 0xFFu;
				MaskPixel mp{};
				if (a > 0u) {
					float shade = 1.0f;
					if (a >= 180u) {
						const float invA = 255.0f / static_cast<float>(a);
						const float ur = (std::min)(255.0f, static_cast<float>((spx >> 16) & 0xFFu) * invA);
						const float ug = (std::min)(255.0f, static_cast<float>((spx >> 8) & 0xFFu) * invA);
						const float ub = (std::min)(255.0f, static_cast<float>(spx & 0xFFu) * invA);
						const float origLuma = 0.299f * ur + 0.587f * ug + 0.114f * ub;
						shade = std::clamp(origLuma / safeAvgLuma, 0.78f, 1.0f);
					}
					mp.alpha = static_cast<uint8_t>(a);
					mp.weight = static_cast<uint8_t>(std::clamp(static_cast<int>(static_cast<float>(a) * shade + 0.5f), 0, static_cast<int>(a)));
					if (x < minX) minX = x;
					if (x > maxX) maxX = x;
				}
				g_thumbMask[y * kCustomTexW + x] = mp;
			}
		}
	} else {
		const float maxVisW = canvasW - 1.0f;
		const float visW = std::clamp(static_cast<float>(widthPx), static_cast<float>(kMinLiveWidthPx), maxVisW);
		const float cx = stockCenterPx;
		const float cy = static_cast<float>(kOrigTexH) * 0.5f;
		const float hw = visW * 0.5f;
		const float scaleY = (verticalScaleY > 1.0f) ? verticalScaleY : 1.0f;
		const float hh = 32.0f - (0.5f / scaleY);
		const float rx = std::clamp(hw, 3.5f, 14.5f);
		const float ry = std::clamp(rx / scaleY, 1.5f, 14.5f);

		for (int y = 0; y < kCustomTexH; ++y) {
			const float py = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kCustomTexH)) * static_cast<float>(kOrigTexH);
			const float dyTex = std::fabs(py - cy) - (hh - ry);
			const float sy = dyTex * scaleY;

			for (int x = 0; x < kCustomTexW; ++x) {
				const float px = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kCustomTexW)) * canvasW;
				const float sx = std::fabs(px - cx) - (hw - rx);

				const float ox = (sx > 0.0f) ? sx : 0.0f;
				const float oy = (sy > 0.0f) ? sy : 0.0f;
				const float dist = std::hypot(ox, oy) + (std::min)((std::max)(sx, sy), 0.0f) - rx;

				const float cov = std::clamp(0.5f - dist / 0.85f, 0.0f, 1.0f);
				const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<int>(cov * 255.0f + 0.5f), 0, 255));
				MaskPixel mp{};
				if (a > 0u) {
					const float rim = std::clamp((-dist) / 1.35f, 0.0f, 1.0f);
					const float edgeRoll = 1.0f - 0.06f * (std::fabs(px - cx) / hw);
					const float shade = (0.74f + 0.26f * rim) * edgeRoll;
					mp.alpha = static_cast<uint8_t>(a);
					mp.weight = static_cast<uint8_t>(std::clamp(static_cast<int>(static_cast<float>(a) * shade + 0.5f), 0, static_cast<int>(a)));
					if (x < minX) minX = x;
					if (x > maxX) maxX = x;
				}
				g_thumbMask[y * kCustomTexW + x] = mp;
			}
		}
	}

	g_maskMinX = (minX <= maxX) ? minX : 0;
	g_maskMaxX = (minX <= maxX) ? maxX : (kCustomTexW - 1);
	g_haveThumbMask = true;
}

void ColorizeThumbFromMask(IDirect3DTexture9* tex, bool clearOutside) {
	if (!tex || !g_haveThumbMask) return;

	const ColorStyle style = static_cast<ColorStyle>(std::clamp(g_style.load(std::memory_order_relaxed), 0, 2));
	const bool useTint = g_useCustomColor.load(std::memory_order_relaxed);
	const uint32_t col1 = (useTint || style == ColorStyle::Gradient)
		? g_thumbColor.load(std::memory_order_relaxed)
		: (0xFF000000u
			| (static_cast<uint32_t>(std::clamp(static_cast<int>(g_thumbRgb[0] + 0.5f), 0, 255)) << 16)
			| (static_cast<uint32_t>(std::clamp(static_cast<int>(g_thumbRgb[1] + 0.5f), 0, 255)) << 8)
			|  static_cast<uint32_t>(std::clamp(static_cast<int>(g_thumbRgb[2] + 0.5f), 0, 255)));
	const uint32_t col2 = g_thumbColor2.load(std::memory_order_relaxed);
	const bool animate = g_animate.load(std::memory_order_relaxed);
	const float phase = g_animPhase;

	const Oklab lab1 = (style == ColorStyle::Gradient) ? ArgbToOklab(col1) : Oklab{};
	const Oklab lab2 = (style == ColorStyle::Gradient) ? ArgbToOklab(col2) : Oklab{};

	uint32_t rowR[kCustomTexH]{};
	uint32_t rowG[kCustomTexH]{};
	uint32_t rowB[kCustomTexH]{};

	for (int y = 0; y < kCustomTexH; ++y) {
		const float ty = (static_cast<float>(y) + 0.5f) / static_cast<float>(kCustomTexH);
		const float v = TexYToVisualV(ty);

		if (style == ColorStyle::Solid) {
			rowR[y] = (col1 >> 16) & 0xFFu;
			rowG[y] = (col1 >> 8) & 0xFFu;
			rowB[y] = col1 & 0xFFu;
		} else if (style == ColorStyle::Gradient) {
			const float t = EvalGradientT(v, animate, phase);
			BlendOklab(lab1, lab2, t, rowR[y], rowG[y], rowB[y]);
		} else {
			const float hue = animate ? (v - phase) : v;
			HsvToRgbBytes(hue, 0.88f, 1.0f, rowR[y], rowG[y], rowB[y]);
		}
	}

	D3DLOCKED_RECT lr{};
	if (FAILED(tex->LockRect(0, &lr, nullptr, 0)) || !lr.pBits) return;

	auto* base = static_cast<uint8_t*>(lr.pBits);
	const int xMin = g_maskMinX;
	const int xMax = g_maskMaxX;

	for (int y = 0; y < kCustomTexH; ++y) {
		auto* row = reinterpret_cast<uint32_t*>(base + y * lr.Pitch);
		const MaskPixel* mrow = &g_thumbMask[y * kCustomTexW];
		const uint32_t r = rowR[y];
		const uint32_t g = rowG[y];
		const uint32_t b = rowB[y];

		if (clearOutside) {
			for (int x = 0; x < xMin; ++x) row[x] = 0u;
			for (int x = xMax + 1; x < kCustomTexW; ++x) row[x] = 0u;
		}
		for (int x = xMin; x <= xMax; ++x) {
			const uint32_t a = mrow[x].alpha;
			if (a == 0u) {
				row[x] = 0u;
				continue;
			}
			const uint32_t w = mrow[x].weight;
			row[x] = (a << 24)
				   | (((r * w + 127u) / 255u) << 16)
				   | (((g * w + 127u) / 255u) << 8)
				   |  ((b * w + 127u) / 255u);
		}
	}

	tex->UnlockRect(0);
}

// Unified single-wheel + upright single-triangle color picker (1 handle for Solid, 2 handles for Gradient).
ImVec2 ClosestPointOnSegment(ImVec2 p, ImVec2 a, ImVec2 b) {
	const float abx = b.x - a.x;
	const float aby = b.y - a.y;
	const float lenSq = abx * abx + aby * aby;
	if (lenSq <= 1e-6f) return a;
	const float t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq, 0.0f, 1.0f);
	return ImVec2(a.x + abx * t, a.y + aby * t);
}

void ComputeTriBarycentric(ImVec2 p, ImVec2 a, ImVec2 b, ImVec2 c, float& u, float& v, float& w) {
	const float v0x = b.x - a.x, v0y = b.y - a.y;
	const float v1x = c.x - a.x, v1y = c.y - a.y;
	const float v2x = p.x - a.x, v2y = p.y - a.y;
	const float denom = v0x * v1y - v1x * v0y;
	if (std::fabs(denom) <= 1e-6f) {
		u = 1.0f; v = 0.0f; w = 0.0f;
		return;
	}
	v = (v2x * v1y - v1x * v2y) / denom;
	w = (v0x * v2y - v2x * v0y) / denom;
	u = 1.0f - v - w;
}

void ProjectToTriSV(ImVec2 m, ImVec2 pHue, ImVec2 pWhite, ImVec2 pBlack, float& outS, float& outV) {
	float wHue = 0.0f, wWhite = 0.0f, wBlack = 0.0f;
	ComputeTriBarycentric(m, pHue, pWhite, pBlack, wHue, wWhite, wBlack);
	if (wHue < 0.0f || wWhite < 0.0f || wBlack < 0.0f) {
		const ImVec2 c0 = ClosestPointOnSegment(m, pHue, pWhite);
		const ImVec2 c1 = ClosestPointOnSegment(m, pWhite, pBlack);
		const ImVec2 c2 = ClosestPointOnSegment(m, pBlack, pHue);
		auto distSq = [](ImVec2 p, ImVec2 q) {
			const float dx = p.x - q.x, dy = p.y - q.y;
			return dx * dx + dy * dy;
		};
		ImVec2 best = c0;
		float bestD = distSq(m, c0);
		if (distSq(m, c1) < bestD) { best = c1; bestD = distSq(m, c1); }
		if (distSq(m, c2) < bestD) { best = c2; }
		ComputeTriBarycentric(best, pHue, pWhite, pBlack, wHue, wWhite, wBlack);
		wHue   = (std::max)(0.0f, wHue);
		wWhite = (std::max)(0.0f, wWhite);
		wBlack = (std::max)(0.0f, wBlack);
		const float sum = wHue + wWhite + wBlack;
		if (sum > 1e-6f) { wHue /= sum; wWhite /= sum; wBlack /= sum; }
	}
	outV = std::clamp(wHue + wWhite, 0.0f, 1.0f);
	outS = (outV > 1e-5f) ? std::clamp(wHue / outV, 0.0f, 1.0f) : 0.0f;
}

void DrawVectorDigit(ImDrawList* dl, ImVec2 c, int digit, float h, ImU32 col) {
	const float w = h * 0.64f;
	const float t = (std::max)(2.4f, h * 0.21f);
	const float capR = t * 0.48f;

	auto seg = [&](ImVec2 a, ImVec2 b, bool capA, bool capB) {
		dl->AddLine(a, b, col, t);
		if (capA) dl->AddCircleFilled(a, capR, col, 12);
		if (capB) dl->AddCircleFilled(b, capR, col, 12);
	};

	if (digit == 1) {
		const float sx = c.x + w * 0.04f;
		const ImVec2 top(sx, c.y - h * 0.43f);
		const ImVec2 bot(sx, c.y + h * 0.43f);
		const ImVec2 flag(c.x - w * 0.34f, c.y - h * 0.21f);
		const ImVec2 bL(c.x - w * 0.36f, c.y + h * 0.43f);
		const ImVec2 bR(c.x + w * 0.42f, c.y + h * 0.43f);
		seg(flag, top, true, true);
		seg(top, bot, false, true);
		seg(bL, bR, true, true);
	} else {
		// Open circular top arch + clean diagonal + flat base for high readability
		const float acx = c.x;
		const float acy = c.y - h * 0.19f;
		const float rx  = w * 0.41f;
		const float ry  = h * 0.25f;
		constexpr int kArcSteps = 8;
		const float aStart = 198.0f * (kPi / 180.0f);
		const float aEnd   = 386.0f * (kPi / 180.0f);

		ImVec2 prev(acx + std::cos(aStart) * rx, acy + std::sin(aStart) * ry);
		dl->AddCircleFilled(prev, capR, col, 12);
		for (int i = 1; i <= kArcSteps; ++i) {
			const float f = static_cast<float>(i) / static_cast<float>(kArcSteps);
			const float ang = aStart + (aEnd - aStart) * f;
			const ImVec2 cur(acx + std::cos(ang) * rx, acy + std::sin(ang) * ry);
			seg(prev, cur, false, true);
			prev = cur;
		}
		const ImVec2 bL(c.x - w * 0.43f, c.y + h * 0.43f);
		const ImVec2 bR(c.x + w * 0.44f, c.y + h * 0.43f);
		seg(prev, bL, false, true);
		seg(bL, bR, false, true);
	}
}

void DrawFallbackArrowCursor(ImDrawList* dl, ImVec2 p) {
	const ImVec2 pts[7] = {
		ImVec2(p.x + 0.0f,  p.y + 0.0f),
		ImVec2(p.x + 0.0f,  p.y + 15.0f),
		ImVec2(p.x + 4.0f,  p.y + 11.5f),
		ImVec2(p.x + 7.0f,  p.y + 17.5f),
		ImVec2(p.x + 9.2f,  p.y + 16.5f),
		ImVec2(p.x + 6.2f,  p.y + 10.7f),
		ImVec2(p.x + 11.2f, p.y + 10.7f),
	};
	const ImU32 fill = IM_COL32(255, 255, 255, 255);
	const ImU32 edge = IM_COL32(0, 0, 0, 255);

	dl->PushClipRectFullScreen();
	dl->AddTriangleFilled(pts[0], pts[1], pts[2], fill);
	dl->AddTriangleFilled(pts[0], pts[2], pts[5], fill);
	dl->AddTriangleFilled(pts[0], pts[5], pts[6], fill);
	dl->AddTriangleFilled(pts[2], pts[3], pts[4], fill);
	dl->AddTriangleFilled(pts[2], pts[4], pts[5], fill);
	for (int i = 0; i < 7; ++i)
		dl->AddLine(pts[i], pts[(i + 1) % 7], edge, 1.6f);
	dl->PopClipRect();
}

void DrawColorWheelPicker(bool dualMode, float wheelSize, float uiScale) {
	if (!g_hsvInitialized) {
		ArgbToHsv(g_thumbColor.load(std::memory_order_relaxed), g_gradHsv[0], false);
		ArgbToHsv(g_thumbColor2.load(std::memory_order_relaxed), g_gradHsv[1], false);
		g_hsvInitialized = true;
		g_hsvSyncNeeded.store(false, std::memory_order_release);
	} else if (g_dragPart == WheelDragPart::None && g_hsvSyncNeeded.exchange(false, std::memory_order_acquire)) {
		const uint32_t c0 = g_thumbColor.load(std::memory_order_relaxed);
		const uint32_t c1 = g_thumbColor2.load(std::memory_order_relaxed);
		if (HsvToArgb(g_gradHsv[0][0], g_gradHsv[0][1], g_gradHsv[0][2]) != c0)
			ArgbToHsv(c0, g_gradHsv[0], true);
		if (HsvToArgb(g_gradHsv[1][0], g_gradHsv[1][1], g_gradHsv[1][2]) != c1)
			ArgbToHsv(c1, g_gradHsv[1], true);
	}    if (!dualMode) {
		g_activeStop = 0;
		if (g_dragStop != 0) g_dragStop = 0;
	}

	const float rOut = wheelSize * 0.5f - 4.0f * uiScale;
	const float ringThickness = wheelSize * 0.132f;
	const float rIn = rOut - ringThickness;
	const float rMid = 0.5f * (rIn + rOut);
	const float rTri = rIn - 9.0f * uiScale;

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 center(origin.x + wheelSize * 0.5f, origin.y + wheelSize * 0.5f);

	// Upright equilateral SV triangle: Pure Hue (right), White (top-left), Black (bottom-left).
	const ImVec2 pHue(center.x + rTri, center.y);
	const ImVec2 pWhite(center.x - 0.5f * rTri, center.y - 0.8660254f * rTri);
	const ImVec2 pBlack(center.x - 0.5f * rTri, center.y + 0.8660254f * rTri);

	auto ringHandlePos = [&](int idx) -> ImVec2 {
		const float ang = g_gradHsv[idx][0] * kTwoPi;
		return ImVec2(center.x + std::cos(ang) * rMid, center.y + std::sin(ang) * rMid);
	};
	auto triHandlePos = [&](int idx) -> ImVec2 {
		const float S = g_gradHsv[idx][1];
		const float V = g_gradHsv[idx][2];
		const float wH = V * S;
		const float wW = V * (1.0f - S);
		const float wB = 1.0f - V;
		return ImVec2(
			wH * pHue.x + wW * pWhite.x + wB * pBlack.x,
			wH * pHue.y + wW * pWhite.y + wB * pBlack.y);
	};

	ImGui::InvisibleButton("##unified_color_wheel", ImVec2(wheelSize, wheelSize));
	const ImVec2 mouse = ImGui::GetIO().MousePos;

	auto distSq = [](ImVec2 a, ImVec2 b) {
		const float dx = a.x - b.x, dy = a.y - b.y;
		return dx * dx + dy * dy;
	};

	if (ImGui::IsItemActivated()) {
		const float dCenter = std::hypot(mouse.x - center.x, mouse.y - center.y);
		if (dualMode) {
			const ImVec2 r0 = ringHandlePos(0), r1 = ringHandlePos(1);
			const ImVec2 t0 = triHandlePos(0),  t1 = triHandlePos(1);
			const float hitR = 20.0f * uiScale;
			const float hitR2 = hitR * hitR;
			const float dR0 = distSq(mouse, r0), dR1 = distSq(mouse, r1);
			const float dT0 = distSq(mouse, t0), dT1 = distSq(mouse, t1);

			if (dR0 <= hitR2 || dR1 <= hitR2) {
				const int chosen = (std::fabs(dR0 - dR1) < 12.0f) ? g_activeStop : ((dR0 < dR1) ? 0 : 1);
				g_dragPart = WheelDragPart::Ring;
				g_dragStop = chosen;
				g_activeStop = chosen;
			} else if (dT0 <= hitR2 || dT1 <= hitR2) {
				const int chosen = (std::fabs(dT0 - dT1) < 12.0f) ? g_activeStop : ((dT0 < dT1) ? 0 : 1);
				g_dragPart = WheelDragPart::Tri;
				g_dragStop = chosen;
				g_activeStop = chosen;
			} else if (dCenter >= rIn - 4.0f && dCenter <= rOut + 8.0f) {
				g_dragPart = WheelDragPart::Ring;
				g_dragStop = g_activeStop;
			} else if (dCenter < rIn - 4.0f) {
				g_dragPart = WheelDragPart::Tri;
				g_dragStop = g_activeStop;
			} else {
				g_dragPart = WheelDragPart::None;
			}
		} else {
			g_activeStop = 0;
			g_dragStop = 0;
			if (dCenter >= rIn - 4.0f && dCenter <= rOut + 8.0f)
				g_dragPart = WheelDragPart::Ring;
			else if (dCenter < rIn - 4.0f)
				g_dragPart = WheelDragPart::Tri;
			else
				g_dragPart = WheelDragPart::None;
		}
	}

	if (ImGui::IsItemActive() && g_dragPart != WheelDragPart::None) {
		if (g_dragPart == WheelDragPart::Ring) {
			float ang = std::atan2(mouse.y - center.y, mouse.x - center.x);
			if (ang < 0.0f) ang += kTwoPi;
			g_gradHsv[g_dragStop][0] = ang / kTwoPi;
		} else {
			ProjectToTriSV(mouse, pHue, pWhite, pBlack, g_gradHsv[g_dragStop][1], g_gradHsv[g_dragStop][2]);
		}

		const uint32_t packed = HsvToArgb(g_gradHsv[g_dragStop][0], g_gradHsv[g_dragStop][1], g_gradHsv[g_dragStop][2]);
		if (g_dragStop == 0) {
			g_useCustomColor.store(true, std::memory_order_relaxed);
			g_thumbColor.store(packed, std::memory_order_relaxed);
		} else {
			g_thumbColor2.store(packed, std::memory_order_relaxed);
		}
		g_colorDirty.store(true, std::memory_order_release);
	}

	if (ImGui::IsItemDeactivated()) {
		if (g_dragPart != WheelDragPart::None) {
			if (g_dragStop == 0)
				SaveSetting(kThumbColor, ToHex8(g_thumbColor.load(std::memory_order_relaxed)), "Color", false);
			else
				SaveSetting(kThumbColor2, ToHex8(g_thumbColor2.load(std::memory_order_relaxed)), "Color 2", false);
		}
		g_dragPart = WheelDragPart::None;
	}

	ImDrawList* dl = ImGui::GetWindowDrawList();
	const ImVec2 uvWhite = ImGui::GetFontTexUvWhitePixel();

	// 1. Hue wheel ring
	constexpr int kSegs = 60;
	dl->PrimReserve(kSegs * 6, kSegs * 6);
	for (int i = 0; i < kSegs; ++i) {
		const float h0 = static_cast<float>(i) / static_cast<float>(kSegs);
		const float h1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
		const float a0 = h0 * kTwoPi;
		const float a1 = h1 * kTwoPi;
		const float c0 = std::cos(a0), s0 = std::sin(a0);
		const float c1 = std::cos(a1), s1 = std::sin(a1);

		uint32_t r0, g0, b0, r1, g1, b1;
		HsvToRgbBytes(h0, 1.0f, 1.0f, r0, g0, b0);
		HsvToRgbBytes(h1, 1.0f, 1.0f, r1, g1, b1);
		const ImU32 col0 = IM_COL32(r0, g0, b0, 255);
		const ImU32 col1 = IM_COL32(r1, g1, b1, 255);

		const ImVec2 i0(center.x + c0 * rIn,  center.y + s0 * rIn);
		const ImVec2 o0(center.x + c0 * rOut, center.y + s0 * rOut);
		const ImVec2 i1(center.x + c1 * rIn,  center.y + s1 * rIn);
		const ImVec2 o1(center.x + c1 * rOut, center.y + s1 * rOut);

		dl->PrimVtx(i0, uvWhite, col0);
		dl->PrimVtx(o0, uvWhite, col0);
		dl->PrimVtx(o1, uvWhite, col1);

		dl->PrimVtx(i0, uvWhite, col0);
		dl->PrimVtx(o1, uvWhite, col1);
		dl->PrimVtx(i1, uvWhite, col1);
	}
	dl->AddCircle(center, rOut, IM_COL32(0, 0, 0, 150), 60, 1.5f);
	dl->AddCircle(center, rIn,  IM_COL32(0, 0, 0, 150), 60, 1.5f);

	// 2. Upright SV triangle tinted to active hue
	uint32_t hr, hg, hb;
	HsvToRgbBytes(g_gradHsv[g_activeStop][0], 1.0f, 1.0f, hr, hg, hb);
	dl->PrimReserve(3, 3);
	dl->PrimVtx(pHue,   uvWhite, IM_COL32(hr, hg, hb, 255));
	dl->PrimVtx(pWhite, uvWhite, IM_COL32(255, 255, 255, 255));
	dl->PrimVtx(pBlack, uvWhite, IM_COL32(0, 0, 0, 255));
	dl->AddTriangle(pHue, pWhite, pBlack, IM_COL32(0, 0, 0, 180), 1.6f);

	// 3. Clean solid-fill circles with a single contrasting outline
	auto drawCircleHandle = [&](ImVec2 pos, int digitOrZero, bool isActive) {
		const float radius = (isActive ? 14.5f : 13.0f) * uiScale;
		const float border = 2.8f * uiScale;
		if (isActive) {
			// Solid white circle with bold black outline
			dl->AddCircleFilled(pos, radius + border, IM_COL32(0, 0, 0, 255), 36);
			dl->AddCircleFilled(pos, radius,          IM_COL32(255, 255, 255, 255), 36);
			if (digitOrZero > 0)
				DrawVectorDigit(dl, pos, digitOrZero, radius * 1.18f, IM_COL32(12, 14, 18, 255));
		} else {
			// Solid black circle with crisp white outline
			dl->AddCircleFilled(pos, radius + border, IM_COL32(255, 255, 255, 255), 36);
			dl->AddCircleFilled(pos, radius,          IM_COL32(15, 17, 22, 255), 36);
			if (digitOrZero > 0)
				DrawVectorDigit(dl, pos, digitOrZero, radius * 1.16f, IM_COL32(255, 255, 255, 255));
		}
	};

	if (!dualMode) {
		drawCircleHandle(ringHandlePos(0), 0, true);
		drawCircleHandle(triHandlePos(0),  0, true);
	} else {
		const int order[2] = { 1 - g_activeStop, g_activeStop };
		for (int idx : order) {
			const bool isActive = (idx == g_activeStop);
			drawCircleHandle(ringHandlePos(idx), idx + 1, isActive);
			drawCircleHandle(triHandlePos(idx),  idx + 1, isActive);
		}
	}

	// 4. Swap (Gradient only) + compact Hex entry
	const uint32_t col1 = g_thumbColor.load(std::memory_order_relaxed);
	const uint32_t col2 = g_thumbColor2.load(std::memory_order_relaxed);
	if (dualMode) {
		if (ImGui::Button("Swap")) {
			g_useCustomColor.store(true, std::memory_order_relaxed);
			g_thumbColor.store(col2, std::memory_order_relaxed);
			g_thumbColor2.store(col1, std::memory_order_relaxed);
			for (int k = 0; k < 3; ++k) std::swap(g_gradHsv[0][k], g_gradHsv[1][k]);
			g_colorDirty.store(true, std::memory_order_release);
			SaveSetting(kThumbColor, ToHex8(col2), "Color", false);
			SaveSetting(kThumbColor2, ToHex8(col1), "Color 2", false);
		}
		ImGui::SameLine();
	}

	char hexBuf[16]{};
	const uint32_t activeCol = (!dualMode || g_activeStop == 0) ? col1 : col2;
	std::snprintf(hexBuf, sizeof(hexBuf), "%06X", activeCol & 0x00FFFFFFu);
	ImGui::SetNextItemWidth(std::floor(80.0f * uiScale));
	const char* hexLabel = !dualMode ? "Hex" : (g_activeStop == 0 ? "#1 Hex" : "#2 Hex");
	if (ImGui::InputText(hexLabel, hexBuf, 7,
		ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue)) {
		char* end = nullptr;
		const unsigned long val = std::strtoul(hexBuf, &end, 16);
		if (end != hexBuf) {
			const uint32_t packed = 0xFF000000u | (static_cast<uint32_t>(val) & 0x00FFFFFFu);
			if (!dualMode || g_activeStop == 0) {
				g_useCustomColor.store(true, std::memory_order_relaxed);
				g_thumbColor.store(packed, std::memory_order_relaxed);
				ArgbToHsv(packed, g_gradHsv[0]);
				SaveSetting(kThumbColor, ToHex8(packed), "Color", false);
			} else {
				g_thumbColor2.store(packed, std::memory_order_relaxed);
				ArgbToHsv(packed, g_gradHsv[1]);
				SaveSetting(kThumbColor2, ToHex8(packed), "Color 2", false);
			}
			g_colorDirty.store(true, std::memory_order_release);
		}
	}
}
void ReleaseTextures() {
	if (g_thumbTex) { g_thumbTex->Release(); g_thumbTex = nullptr; }
	if (g_trackTex) { g_trackTex->Release(); g_trackTex = nullptr; }
	g_haveThumbMask = false;
	g_texDirty.store(true, std::memory_order_release);
}

void RegenerateTextures(IDirect3DDevice9* device) {
	if (!device) return;
	auto ensure = [&](IDirect3DTexture9*& tex) -> bool {
		if (tex) return true;
		return SUCCEEDED(device->CreateTexture(
			kCustomTexW, kCustomTexH, 1, 0,
			D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)) && tex != nullptr;
	};

	const bool enabled = g_modEnabled.load(std::memory_order_relaxed);
	const bool customOn = enabled && g_customEnabled.load(std::memory_order_relaxed);
	const int width = customOn ? g_widthPx.load(std::memory_order_relaxed) : kStockWidthPx;
	const ColorStyle style = customOn
		? static_cast<ColorStyle>(std::clamp(g_style.load(std::memory_order_relaxed), 0, 2))
		: ColorStyle::Solid;
	const bool useTint = customOn && g_useCustomColor.load(std::memory_order_relaxed);

	const float canvasW = static_cast<float>(ActiveCanvasWidth());
	const bool patchedAligned = (g_commonLibPatched.load(std::memory_order_relaxed) > 0)
							 && (g_lasXPosPatched.load(std::memory_order_relaxed) > 0);
	const float activeCenterPx = patchedAligned ? 15.5f : (canvasW * 0.5f);
	const float stockCenterPx  = (!enabled && patchedAligned) ? 12.0f : activeCenterPx;

	if (g_haveOrigThumb && ensure(g_thumbTex)) {
		if (!customOn || (width <= kDefaultWidthPx && style == ColorStyle::Solid && !useTint)) {
			g_builtThumbCapScaleY = 1.0f;
			g_haveThumbMask = false;
			BuildStockCenteredTexture(g_thumbTex, g_origThumb, canvasW, stockCenterPx);
		} else {
			g_builtThumbCapScaleY = (width > kDefaultWidthPx) ? g_activeThumbScaleY : 1.0f;
			RebuildThumbMask(canvasW, stockCenterPx, width, g_builtThumbCapScaleY);
			ColorizeThumbFromMask(g_thumbTex, true);
		}
	}

	if (g_haveOrigTrack && ensure(g_trackTex)) {
		if (!customOn || width <= kDefaultWidthPx) {
			BuildStockCenteredTexture(g_trackTex, g_origTrack, canvasW, stockCenterPx);
		} else {
			BuildTrackPillTexture(g_trackTex, canvasW, activeCenterPx, width, g_trackRgb[0], g_trackRgb[1], g_trackRgb[2], g_trackAlpha);
		}
	}

	g_texDirty.store(false, std::memory_order_release);
	g_colorDirty.store(false, std::memory_order_release);
}

void ClearTexCache() {
	g_texCache.clear();
}

void OnBeforeReset(IDirect3DDevice9*) {
	ClearTexCache();
	ReleaseTextures();
}

void OnDeviceReset(IDirect3DDevice9*) {
	ClearTexCache();
	g_texDirty.store(true, std::memory_order_release);
}

void OnFrame(IDirect3DDevice9* device) {
	++g_frameId;
	g_renderFrameId.store(g_frameId, std::memory_order_relaxed);
	if (!device) return;

	const bool enabled = g_modEnabled.load(std::memory_order_relaxed);
	if (!enabled && g_commonLibPatched.load(std::memory_order_relaxed) == 0)
		return;

	if (g_texDirty.load(std::memory_order_acquire)
		|| (g_haveOrigThumb && !g_thumbTex)
		|| (g_haveOrigTrack && !g_trackTex)) {
		RegenerateTextures(device);
		g_lastAnimTime = std::chrono::steady_clock::now();
		return;
	}

	const bool customOn = enabled && g_customEnabled.load(std::memory_order_relaxed);
	const ColorStyle style = static_cast<ColorStyle>(std::clamp(g_style.load(std::memory_order_relaxed), 0, 2));
	const bool animActive = customOn && g_animate.load(std::memory_order_relaxed)
		&& (style == ColorStyle::Gradient || style == ColorStyle::Rainbow)
		&& g_haveThumbMask && g_thumbTex != nullptr
		&& (g_frameId - g_lastThumbDrawFrame <= 2u);

	if (animActive) {
		const auto now = std::chrono::steady_clock::now();
		const float dt = std::clamp(std::chrono::duration<float>(now - g_lastAnimTime).count(), 0.0f, 0.1f);
		g_lastAnimTime = now;
		const float cyclesPerSec = 0.08f * static_cast<float>(std::clamp(g_animSpeed.load(std::memory_order_relaxed), 1, 10));
		g_animPhase += dt * cyclesPerSec;
		g_animPhase -= std::floor(g_animPhase);
		ColorizeThumbFromMask(g_thumbTex, false);
		g_colorDirty.store(false, std::memory_order_release);
	} else {
		g_lastAnimTime = std::chrono::steady_clock::now();
		if (g_colorDirty.exchange(false, std::memory_order_acquire)) {
			if (g_haveThumbMask && g_thumbTex)
				ColorizeThumbFromMask(g_thumbTex, false);
			else
				RegenerateTextures(device);
		}
	}
}

bool TryScaleThumbProportional(DrawContext& ctx, int widthPx, float& outAppliedScale) {
	outAppliedScale = 1.0f;
	if (widthPx <= kStockWidthPx || g_trackDrawFrame != g_frameId)
		return false;

	IDirect3DVertexShader9* vs = nullptr;
	if (FAILED(ctx.device->GetVertexShader(&vs)) || !vs)
		return false;
	vs->Release();

	float regs[16]{};
	if (FAILED(ctx.device->GetVertexShaderConstantF(0, regs, 4)))
		return false;

	const float* c1 = regs + 4;
	if (std::fabs(c1[0]) > 1e-4f || std::fabs(c1[2]) > 1e-4f || c1[1] >= -1e-6f)
		return false;
	if (std::fabs(g_trackC1[0]) > 1e-4f || std::fabs(g_trackC1[2]) > 1e-4f || g_trackC1[1] >= -1e-6f)
		return false;

	const float widthFrac = std::clamp(
		static_cast<float>(widthPx - kDefaultWidthPx) / static_cast<float>(kMaxLiveWidthPx - kDefaultWidthPx),
		0.0f, 1.0f);
	const float desiredScale = 1.0f + 0.85f * widthFrac;
	if (desiredScale <= 1.001f)
		return false;

	float trackH_ndc = 0.0f;
	float origH_ndc  = 0.0f;
	const float absTrackScale = std::fabs(g_trackC1[1]);
	const float absThumbScale = std::fabs(c1[1]);

	if (absThumbScale < absTrackScale * 0.95f) {
		trackH_ndc = g_trackC1[1] * 1280.0f;
		origH_ndc  = c1[1] * 1280.0f;
	} else if (std::fabs(absThumbScale - absTrackScale) <= absTrackScale * 0.05f) {
		const float pxToNdc = (absTrackScale < 0.0005f) ? (g_trackC1[1] * 20.0f) : g_trackC1[1];
		trackH_ndc = pxToNdc * 688.0f;
		origH_ndc  = pxToNdc * 100.0f;
	} else {
		return false;
	}

	if (trackH_ndc >= -0.1f || origH_ndc >= -1e-4f)
		return false;

	const float maxAllowedH_ndc = trackH_ndc * 0.55f;
	const float targetH_ndc = (std::max)(origH_ndc * desiredScale, maxAllowedH_ndc);
	const float actualScale = targetH_ndc / origH_ndc;
	if (actualScale <= 1.001f)
		return false;

	float origTravel = trackH_ndc - origH_ndc;
	if (g_lasBottomPatched.load(std::memory_order_relaxed) == 0) {
		const float gapNdc = trackH_ndc * (15.0f / 688.0f);
		origTravel -= gapNdc;
	}

	const float scroll = (std::fabs(origTravel) > 1e-5f)
		? std::clamp((c1[3] - g_trackC1[3]) / origTravel, 0.0f, 1.0f)
		: 0.0f;

	const float savedC1[4] = { c1[0], c1[1], c1[2], c1[3] };
	const float newC1[4]   = {
		c1[0],
		c1[1] * actualScale,
		c1[2],
		g_trackC1[3] + scroll * (trackH_ndc - targetH_ndc)
	};

	if (FAILED(ctx.device->SetVertexShaderConstantF(1, newC1, 1)))
		return false;

	IDirect3DDevice9* dev = ctx.device;
	ctx.AfterDraw([dev, savedC1]() {
		dev->SetVertexShaderConstantF(1, savedC1, 1);
	});

	outAppliedScale = actualScale;
	return true;
}

DrawResult InterceptDraw(DrawContext& ctx) {
	if (ctx.inSong || !ctx.device)
		return { DrawOutcome::Pass };

	const bool enabled = g_modEnabled.load(std::memory_order_relaxed);
	const bool canvasPatched = g_commonLibPatched.load(std::memory_order_relaxed) > 0;
	if (!enabled && !canvasPatched)
		return { DrawOutcome::Pass };

	if (g_texCacheClearRequested.exchange(false, std::memory_order_acq_rel) || g_texCache.size() > 4096)
		ClearTexCache();

	IDirect3DBaseTexture9* base = nullptr;
	if (FAILED(ctx.device->GetTexture(0, &base)) || !base)
		return { DrawOutcome::Pass };

	D3DSURFACE_DESC curDesc{};
	bool haveDesc = false;
	IDirect3DTexture9* tex2d = nullptr;
	if (base->GetType() == D3DRTYPE_TEXTURE) {
		tex2d = static_cast<IDirect3DTexture9*>(base);
		haveDesc = SUCCEEDED(tex2d->GetLevelDesc(0, &curDesc));
	}

	auto it = g_texCache.find(base);
	const bool cacheHit = (it != g_texCache.end())
		&& (!haveDesc || (it->second.width == curDesc.Width && it->second.height == curDesc.Height
			&& it->second.format == curDesc.Format && it->second.pool == curDesc.Pool && it->second.usage == curDesc.Usage));
	if (!cacheHit) {
		CachedTex info{};
		if (haveDesc) {
			info.width = curDesc.Width;
			info.height = curDesc.Height;
			info.format = curDesc.Format;
			info.pool = curDesc.Pool;
			info.usage = curDesc.Usage;
			if (curDesc.Width == static_cast<UINT>(kOrigTexW)
				&& curDesc.Height == static_cast<UINT>(kOrigTexH)
				&& curDesc.Format == D3DFMT_A8R8G8B8
				&& (curDesc.Pool == D3DPOOL_MANAGED || curDesc.Pool == D3DPOOL_SYSTEMMEM)
				&& curDesc.Usage == 0u) {
				D3DLOCKED_RECT lr{};
				if (SUCCEEDED(tex2d->LockRect(0, &lr, nullptr, D3DLOCK_READONLY)) && lr.pBits) {
					Tex16x64Stats st{};
					std::array<uint32_t, kOrigTexW * kOrigTexH> pixels{};
					const bool ok = AnalyzeAndCapture16x64Safe(
						static_cast<const uint8_t*>(lr.pBits), lr.Pitch, st, pixels.data());
					tex2d->UnlockRect(0);

					if (ok && st.hash == kKnownThumbHash) {
						info.role = TexRole::Thumb;
						if (!g_haveOrigThumb) {
							g_origThumb = pixels;
							g_thumbAvgLuma = st.avgInteriorLuma;
							g_thumbRgb[0] = st.unpremultR;
							g_thumbRgb[1] = st.unpremultG;
							g_thumbRgb[2] = st.unpremultB;
							g_haveOrigThumb = true;
							g_texDirty.store(true, std::memory_order_release);
						}
					} else if (ok && st.hash == kKnownTrackHash) {
						info.role = TexRole::Track;
						if (!g_haveOrigTrack) {
							g_origTrack = pixels;
							g_trackRgb[0] = st.unpremultR;
							g_trackRgb[1] = st.unpremultG;
							g_trackRgb[2] = st.unpremultB;
							g_trackAlpha = std::clamp(static_cast<float>(st.avgA) * 1.1f, 75.0f, 150.0f);
							g_haveOrigTrack = true;
							g_texDirty.store(true, std::memory_order_release);
						}
					}
				}
			}
		}
		it = g_texCache.insert_or_assign(base, info).first;
	}

	const TexRole role = it->second.role;
	const bool customOn = enabled && g_customEnabled.load(std::memory_order_relaxed);
	const int width = customOn ? g_widthPx.load(std::memory_order_relaxed) : kStockWidthPx;
	const ColorStyle style = customOn
		? static_cast<ColorStyle>(std::clamp(g_style.load(std::memory_order_relaxed), 0, 2))
		: ColorStyle::Solid;
	const bool useTint = customOn && (g_useCustomColor.load(std::memory_order_relaxed) || style != ColorStyle::Solid);

	if (role == TexRole::Track) {
		IDirect3DVertexShader9* vs = nullptr;
		if (SUCCEEDED(ctx.device->GetVertexShader(&vs)) && vs) {
			vs->Release();
			float regs[16]{};
			if (SUCCEEDED(ctx.device->GetVertexShaderConstantF(0, regs, 4))) {
				std::memcpy(g_trackC1, regs + 4, sizeof(g_trackC1));
				g_trackDrawFrame = g_frameId;
			}
		}
	} else if (role == TexRole::Thumb) {
		g_lastThumbDrawFrame = g_frameId;
		g_thumbVisibleFrame.store(g_frameId, std::memory_order_relaxed);
		float appliedScale = 1.0f;
		if (customOn && width > kStockWidthPx)
			TryScaleThumbProportional(ctx, width, appliedScale);

		if (std::fabs(appliedScale - g_activeThumbScaleY) > 0.02f) {
			g_activeThumbScaleY = appliedScale;
			if (std::fabs(g_activeThumbScaleY - g_builtThumbCapScaleY) > 0.02f)
				g_texDirty.store(true, std::memory_order_release);
		}
	}

	const bool needThumbSwap = canvasPatched || (width > kStockWidthPx) || useTint;
	const bool needTrackSwap = canvasPatched || (width > kStockWidthPx);

	IDirect3DTexture9* replacement = nullptr;
	if (role == TexRole::Thumb && g_thumbTex && needThumbSwap) {
		replacement = g_thumbTex;
	} else if (role == TexRole::Track && g_trackTex && needTrackSwap) {
		replacement = g_trackTex;
	}

	if (replacement) {
		IDirect3DDevice9* dev = ctx.device;
		ctx.AfterDraw([dev, base]() {
			dev->SetTexture(0, base);
			base->Release();
		});
		return { DrawOutcome::ReplaceTexture, 0, replacement };
	}

	base->Release();
	return { DrawOutcome::Pass };
}

struct SwfBitWriter {
	uint8_t* data;
	size_t bitPos = 0;

	void Write(size_t count, int32_t value) {
		const uint32_t uval = static_cast<uint32_t>(value);
		for (size_t i = 0; i < count; ++i) {
			const uint8_t bit = static_cast<uint8_t>((uval >> (count - 1 - i)) & 1u);
			const size_t byteIdx = bitPos / 8;
			const size_t bitInByte = 7 - (bitPos % 8);
			if (bit) data[byteIdx] |= static_cast<uint8_t>(1u << bitInByte);
			else     data[byteIdx] &= static_cast<uint8_t>(~(1u << bitInByte));
			++bitPos;
		}
	}

	void AlignToByte() {
		bitPos = (bitPos + 7u) & ~static_cast<size_t>(7u);
	}
};

std::array<uint8_t, 37> BuildWidenedShape(int widthPx) {
	const int w = std::clamp(widthPx, 16, 64);
	const int32_t twips = w * 20;
	const int32_t scaleXFixed = w * 81920;

	std::array<uint8_t, 37> out{};
	out[0] = kShapeTemplate[0];
	out[1] = kShapeTemplate[1];

	SwfBitWriter bw{ out.data(), 2 * 8 };
	bw.Write(5, 12);
	bw.Write(12, 0);
	bw.Write(12, twips);
	bw.Write(12, 0);
	bw.Write(12, 1280);
	bw.AlignToByte();

	out[9]  = 0x01;
	out[10] = 0x41;
	out[11] = kShapeTemplate[11];
	out[12] = kShapeTemplate[12];

	bw.bitPos = 13 * 8;
	bw.Write(1, 1);
	bw.Write(5, 24);
	bw.Write(24, scaleXFixed);
	bw.Write(24, 1310720);
	bw.Write(1, 0);
	bw.Write(5, 0);
	bw.AlignToByte();

	out[21] = 0x00;
	out[22] = 0x10;

	bw.bitPos = 23 * 8;
	bw.Write(1, 0);
	bw.Write(5, 0x04);
	bw.Write(1, 1);
	bw.Write(2, 3); bw.Write(4, 10); bw.Write(2, 0); bw.Write(12, twips);
	bw.Write(2, 3); bw.Write(4, 10); bw.Write(2, 1); bw.Write(12, 1280);
	bw.Write(2, 3); bw.Write(4, 10); bw.Write(2, 0); bw.Write(12, -twips);
	bw.Write(2, 3); bw.Write(4, 10); bw.Write(2, 1); bw.Write(12, -1280);
	bw.Write(6, 0);

	return out;
}

bool CopyPathSafe(uintptr_t data, size_t len, char* outBuf) {
	__try { std::memcpy(outBuf, reinterpret_cast<const void*>(data), len); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool BufferContainsNoCase(const char* buf, size_t len, const char* token, size_t tokenLen) {
	if (tokenLen == 0 || len < tokenLen)
		return false;
	for (size_t offset = 0; offset + tokenLen <= len; ++offset) {
		bool match = true;
		for (size_t i = 0; i < tokenLen; ++i) {
			unsigned char ch = static_cast<unsigned char>(buf[offset + i]);
			if (ch >= 'A' && ch <= 'Z')
				ch = static_cast<unsigned char>(ch + ('a' - 'A'));
			if (ch != static_cast<unsigned char>(token[i])) {
				match = false;
				break;
			}
		}
		if (match)
			return true;
	}
	return false;
}

TargetGfx IdentifyTargetGfx(uintptr_t file) {
	const uintptr_t name = file + kFileNameOffset;
	uintptr_t heap = 0;
	uintptr_t end = 0;
	uintptr_t storageEnd = 0;
	if (!MemUtil::TryRead(name, heap) || !MemUtil::TryRead(name + 0x10, end)
		|| !MemUtil::TryRead(name + 0x14, storageEnd))
		return TargetGfx::None;

	const uintptr_t data = (storageEnd == name + 0x10) ? name : heap;
	if (!data || end < data || end - data > 1024)
		return TargetGfx::None;

	const size_t len = static_cast<size_t>(end - data);
	char buf[1024];
	if (!CopyPathSafe(data, len, buf))
		return TargetGfx::None;

	constexpr char kCommonLib[] = "commonlib.gfx";
	constexpr char kLasSongsList[] = "las_songslist.gfx";
	if (BufferContainsNoCase(buf, len, kCommonLib, sizeof(kCommonLib) - 1))
		return TargetGfx::CommonLib;
	if (BufferContainsNoCase(buf, len, kLasSongsList, sizeof(kLasSongsList) - 1))
		return TargetGfx::LasSongsList;
	return TargetGfx::None;
}

bool ReadLengthAndPosSafe(void* file, int& outLen, int64_t& outEndPos) {
	__try {
		outLen = GfxReadHook::Length(file);
		outEndPos = GfxReadHook::Tell(file);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

template <size_t N>
int PatchBytesInChunk(uint8_t* bytes, uint64_t chunkStart, uint64_t chunkEnd,
					  uint32_t baseOffset,
					  const std::array<uint8_t, N>& expected,
					  const std::array<uint8_t, N>& replacement) {
	int applied = 0;
	for (size_t i = 0; i < N; ++i) {
		const uint64_t absOff = static_cast<uint64_t>(baseOffset) + i;
		if (absOff >= chunkStart && absOff < chunkEnd) {
			uint8_t& target = bytes[absOff - chunkStart];
			if (target == expected[i]) {
				target = replacement[i];
				++applied;
			}
		}
	}
	return applied;
}

int OnGfxRead(void* file, void* buffer, int /*length*/, int result) {
	if (!g_modEnabled.load(std::memory_order_relaxed) || !file || !buffer || result <= 0)
		return result;

	const TargetGfx targetGfx = IdentifyTargetGfx(reinterpret_cast<uintptr_t>(file));
	if (targetGfx == TargetGfx::None)
		return result;

	int totalLen = 0;
	int64_t endPos = -1;
	if (!ReadLengthAndPosSafe(file, totalLen, endPos) || endPos < result)
		return result;

	const uint64_t chunkStart = static_cast<uint64_t>(endPos - result);
	const uint64_t chunkEnd = static_cast<uint64_t>(endPos);
	auto* bytes = static_cast<uint8_t*>(buffer);

	if (targetGfx == TargetGfx::CommonLib && totalLen == kExpectedCommonLibSize) {
		const auto patchedShape = BuildWidenedShape(kMaxNativeWidthPx);
		int appliedHere = 0;
		for (uint32_t shapeBase : kShapeOffsets) {
			for (size_t rel = 2; rel < kShapeTemplate.size(); ++rel) {
				if (rel == 11 || rel == 12 || patchedShape[rel] == kShapeTemplate[rel])
					continue;
				const uint64_t absOff = static_cast<uint64_t>(shapeBase) + rel;
				if (absOff >= chunkStart && absOff < chunkEnd) {
					uint8_t& target = bytes[absOff - chunkStart];
					if (target == kShapeTemplate[rel]) {
						target = patchedShape[rel];
						++appliedHere;
					}
				}
			}
		}
		if (appliedHere > 0 && g_commonLibPatched.fetch_add(appliedHere, std::memory_order_relaxed) == 0)
			g_pendingLogMask.fetch_or(kLogCommonLib, std::memory_order_relaxed);

		int gridHere = 0;
		for (const auto& gp : kScalingGridPatches) {
			const std::array<uint8_t, 2> exp = { 0x22u, gp.expectedByte5 };
			const std::array<uint8_t, 2> rep = { 0x45u, 0x65u };
			gridHere += PatchBytesInChunk(bytes, chunkStart, chunkEnd, gp.baseOffset + 4u, exp, rep);
		}
		if (gridHere > 0 && g_gridPatched.fetch_add(gridHere, std::memory_order_relaxed) == 0)
			g_pendingLogMask.fetch_or(kLogGrid, std::memory_order_relaxed);
	}
	else if (targetGfx == TargetGfx::LasSongsList && totalLen == kExpectedLasSongsListSize) {
		if (chunkStart == 0)
			g_texCacheClearRequested.store(true, std::memory_order_release);

		int appliedHere = 0;
		for (uint32_t absOff : kLasThumbHitboxOffsets) {
			if (absOff >= chunkStart && absOff < chunkEnd) {
				uint8_t& target = bytes[absOff - chunkStart];
				if (target == 0x6Bu) {
					target = 0xBEu;
					++appliedHere;
				}
			}
		}
		if (appliedHere > 0) {
			const int total = g_lasHitboxPatched.fetch_add(appliedHere, std::memory_order_relaxed) + appliedHere;
			if (total == static_cast<int>(kLasThumbHitboxOffsets.size()))
				g_pendingLogMask.fetch_or(kLogLasHitbox, std::memory_order_relaxed);
		}

		const int depthApplied = PatchBytesInChunk(bytes, chunkStart, chunkEnd, kDepthPatchBase, kDepthExpected, kDepthReplacement);
		if (depthApplied > 0) {
			const int total = g_lasDepthPatched.fetch_add(depthApplied, std::memory_order_relaxed) + depthApplied;
			if (total == static_cast<int>(kDepthReplacement.size()))
				g_pendingLogMask.fetch_or(kLogLasDepth, std::memory_order_relaxed);
		}

		const int xPosApplied = PatchBytesInChunk(bytes, chunkStart, chunkEnd, kXPosPatchBase, kXPosExpected, kXPosReplacement);
		if (xPosApplied > 0) {
			const int total = g_lasXPosPatched.fetch_add(xPosApplied, std::memory_order_relaxed) + xPosApplied;
			if (total == static_cast<int>(kXPosReplacement.size()))
				g_pendingLogMask.fetch_or(kLogLasXPos, std::memory_order_relaxed);
		}

		int bottomApplied = 0;
		for (size_t i = 0; i < kBottomFixReplacement.size(); ++i) {
			const uint64_t absOff = static_cast<uint64_t>(kBottomFixBase) + i;
			if (absOff >= chunkStart && absOff < chunkEnd) {
				uint8_t& target = bytes[absOff - chunkStart];
				if ((!kBottomFixHasExactIdx && i == 6) || target == kBottomFixExpected[i]) {
					target = kBottomFixReplacement[i];
					++bottomApplied;
				}
			}
		}
		if (bottomApplied > 0) {
			const int total = g_lasBottomPatched.fetch_add(bottomApplied, std::memory_order_relaxed) + bottomApplied;
			if (total == static_cast<int>(kBottomFixReplacement.size()))
				g_pendingLogMask.fetch_or(kLogLasBottom, std::memory_order_relaxed);
		}
	}
	return result;
}
} // namespace

SettingDefs BetterScrollbarMod::Settings() const {
	return {
		Toggle(kEnabled, "Better Scrollbar")
			.Default("on")
			.Hint("Fixes the song-list scrollbar so you can click anywhere on the track to jump and drag smoothly without getting stuck. Restart the game after toggling.")
			.Heading(Framework::SettingHeading::GameAndWindow),
		Toggle(kCustomEnabled, "Custom Scrollbar")
			.Default("on")
			.Hint("Lets you customize the song-list scrollbar's width, color, gradients, and animations.")
			.WithVisibleWhen(kEnabled),
		Numeric(kWidthPx, "Width")
			.Ini("Mod Settings", kWidthPx)
			.Default(std::to_string(kDefaultWidthPx))
			.Range(kMinLiveWidthPx, kMaxLiveWidthPx)
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
		Numeric(kStyle, "Style")
			.Ini("Mod Settings", kStyle)
			.Default("0")
			.Range(0, 2)
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
		String(kThumbColor, "Color")
			.Ini("Mod Settings", kThumbColor)
			.Default(kDefaultToken)
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
		String(kThumbColor2, "Color 2")
			.Ini("Mod Settings", kThumbColor2)
			.Default(ToHex8(kDefaultColor2))
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
		Numeric(kAnimate, "Animate")
			.Ini("Mod Settings", kAnimate)
			.Default("0")
			.Range(0, 1)
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
		Numeric(kAnimSpeed, "Speed")
			.Ini("Mod Settings", kAnimSpeed)
			.Default("4")
			.Range(1, 10)
			.WithVisibleWhen(kHiddenParent, kHiddenValue),
	};
}

bool BetterScrollbarMod::IsEnabled(const ModContext& c) const {
	const bool on = c.IsOn(kEnabled);
	g_modEnabled.store(on, std::memory_order_relaxed);
	if (!g_bootStateCaptured.exchange(true, std::memory_order_acq_rel))
		g_bootEnabled.store(on, std::memory_order_release);
	return on;
}

void BetterScrollbarMod::OnInitialize(ModContext& c) {
	OnSettingsChanged(c);

	if (!g_hooksRegistered) {
		SettingsMenu::RegisterSettingNotice(kEnabled,
			"Restart Rocksmith 2014 to apply Better Scrollbar changes.",
			[]() {
				return g_bootStateCaptured.load(std::memory_order_acquire)
					&& (g_modEnabled.load(std::memory_order_relaxed) != g_bootEnabled.load(std::memory_order_relaxed));
			});
		SettingsMenu::RegisterSettingButton(kCustomEnabled, "Open Custom Scrollbar", []() {
			g_windowOpen.store(!g_windowOpen.load(std::memory_order_relaxed), std::memory_order_relaxed);
		}, true);
		g_hooksRegistered = true;
		c.Draw().Register("BetterScrollbar", 0, DrawPath::All, InterceptDraw);
		c.Draw().RegisterTextureLifecycle(&RegenerateTextures, &ReleaseTextures);
		c.Draw().RegisterBeforeReset(&OnBeforeReset);
		c.Draw().RegisterDeviceReset(&OnDeviceReset);
		c.Draw().RegisterFrame(&OnFrame);
	}

	if (g_gfxHookRegistered)
		return;

	if (GfxReadHook::Register("BETTER SCROLLBAR", &OnGfxRead, false)) {
		g_gfxHookRegistered = true;
		LOG_INFO("(BetterScrollbar) Armed (enabled=" << (g_modEnabled.load() ? "on" : "off")
			<< ", custom=" << (g_customEnabled.load() ? "on" : "off")
			<< ", width=" << g_widthPx.load() << " px)" << std::endl);
	} else {
		LOG_WARNING("(BetterScrollbar) GFX file sites unavailable on this build" << std::endl);
	}
}

void BetterScrollbarMod::OnShutdown(ModContext&) {
}

void BetterScrollbarMod::OnSettingsChanged(ModContext& c) {
	const bool enabled = c.IsOn(kEnabled);
	const bool customOn = c.IsOn(kCustomEnabled);
	g_modEnabled.store(enabled, std::memory_order_relaxed);
	g_customEnabled.store(customOn, std::memory_order_relaxed);
	g_widthPx.store(std::clamp(c.Int(kWidthPx), kMinLiveWidthPx, kMaxLiveWidthPx), std::memory_order_relaxed);
	g_style.store(std::clamp(c.Int(kStyle), 0, 2), std::memory_order_relaxed);
	g_animate.store(c.Int(kAnimate) != 0, std::memory_order_relaxed);
	g_animSpeed.store(std::clamp(c.Int(kAnimSpeed), 1, 10), std::memory_order_relaxed);

	uint32_t parsedColor1 = kStockThumbPreview;
	const bool custom1 = ParseSavedColor(c.Value(kThumbColor), kStockThumbPreview, parsedColor1);
	g_useCustomColor.store(custom1, std::memory_order_relaxed);
	g_thumbColor.store(parsedColor1, std::memory_order_relaxed);

	uint32_t parsedColor2 = kDefaultColor2;
	ParseSavedColor(c.Value(kThumbColor2), kDefaultColor2, parsedColor2);
	g_thumbColor2.store(parsedColor2, std::memory_order_relaxed);

	g_hsvSyncNeeded.store(true, std::memory_order_release);
	g_texDirty.store(true, std::memory_order_release);

	const bool showCustomWindow = enabled && customOn;
	Framework::Menus().RegisterOverlay(
		this,
		"custom_scrollbar",
		50,
		showCustomWindow ? Framework::MenuDrawFn([this] { DrawMenu(); }) : Framework::MenuDrawFn{});
}

void BetterScrollbarMod::DrawMenu() {
	if (!Menu::menuEnabled
		|| !g_windowOpen.load(std::memory_order_relaxed)
		|| !g_modEnabled.load(std::memory_order_relaxed)
		|| !g_customEnabled.load(std::memory_order_relaxed)) {
		g_resizing = false;
		return;
	}

	if (!ImGui::IsMouseDown(0))
		g_resizing = false;

	int style = g_style.load(std::memory_order_relaxed);
	bool animate = g_animate.load(std::memory_order_relaxed);

	const ImGuiStyle& baseStyle   = ImGui::GetStyle();
	const ImVec2 origWinPad       = baseStyle.WindowPadding;
	const ImVec2 origFramePad     = baseStyle.FramePadding;
	const ImVec2 origItemSpacing  = baseStyle.ItemSpacing;
	const ImVec2 origInnerSpacing = baseStyle.ItemInnerSpacing;
	const float  origGrabMin      = baseStyle.GrabMinSize;

	// Unscaled metrics so the entire window (including padding & title bar) scales linearly by g_uiScale.
	const float baseFontH  = ImGui::GetFontSize();
	const float baseFrameH = baseFontH + 2.0f * origFramePad.y;
	const float baseSpY    = origItemSpacing.y;
	const float radioRowW  = 3.0f * (baseFrameH + origInnerSpacing.x)
						   + ImGui::CalcTextSize("Solid").x
						   + ImGui::CalcTextSize("Gradient").x
						   + ImGui::CalcTextSize("Rainbow").x
						   + 2.0f * origItemSpacing.x;
	const float baseContentW = std::ceil((std::max)(280.0f, radioRowW + 24.0f));

	// Exact unscaled body height for the active mode + extra space below Restore Defaults for the corner grip.
	float baseBodyH = baseFrameH;                       // Width slider
	baseBodyH += baseSpY + baseFrameH;                  // Solid / Gradient / Rainbow
	if (style == 0) {
		baseBodyH += baseSpY + baseContentW;            // Wheel
		baseBodyH += baseSpY + baseFrameH;              // Hex
	} else if (style == 1) {
		baseBodyH += baseSpY + baseContentW;            // Wheel
		baseBodyH += baseSpY + baseFrameH;              // Swap + Hex
		baseBodyH += baseSpY + baseFrameH;              // Animate
		if (animate) baseBodyH += baseSpY + baseFrameH; // Speed
	} else {
		baseBodyH += baseSpY + baseFrameH;              // Animate
		if (animate) baseBodyH += baseSpY + baseFrameH; // Speed
	}
	baseBodyH += 14.0f;                                 // Separation above Restore Defaults
	baseBodyH += baseSpY + baseFrameH;                  // Restore Defaults
	baseBodyH += 6.0f;                                  // Snug bottom margin
	const float titleBarH = baseFrameH; // Always 1.0x to match Mod Settings & Audio Normalization Status
	const float baseWinW  = baseContentW + 2.0f * origWinPad.x;
	const float baseWinH  = 2.0f * origWinPad.y + baseBodyH;

	const float S = g_uiScale;
	const float winW = std::floor(baseWinW * S + 0.5f);
	const float winH = std::floor(titleBarH + baseWinH * S + 0.5f);

	ImGui::SetNextWindowPos(ImVec2(420.0f, 160.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(origWinPad.x * S, origWinPad.y * S));

	constexpr ImGuiWindowFlags kWinFlags =
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	bool keepOpen = true;
	const bool open = ImGui::Begin("Custom Scrollbar", &keepOpen, kWinFlags);
	if (open) {
		ImGui::SetWindowFontScale(S);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,     ImVec2(origFramePad.x * S, origFramePad.y * S));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(origItemSpacing.x * S, origItemSpacing.y * S));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(origInnerSpacing.x * S, origInnerSpacing.y * S));
		ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize,      (std::max)(8.0f, origGrabMin * S));

		const float contentW = std::floor(baseContentW * S);
		const float labelColW = (std::max)(ImGui::CalcTextSize("Width").x, ImGui::CalcTextSize("Speed").x)
							  + ImGui::GetStyle().ItemInnerSpacing.x;
		const float sliderW = (std::max)(60.0f, contentW - labelColW);

		int widthPx = g_widthPx.load(std::memory_order_relaxed);
		int widthStep = std::clamp(widthPx - kMinLiveWidthPx + 1, 1, kMaxWidthStep);
		ImGui::SetNextItemWidth(sliderW);
		if (ImGui::SliderInt("Width", &widthStep, 1, kMaxWidthStep, "%d")) {
			g_widthPx.store(widthStep + kMinLiveWidthPx - 1, std::memory_order_relaxed);
			g_texDirty.store(true, std::memory_order_release);
		}
		if (ImGui::IsItemDeactivatedAfterEdit())
			SaveSetting(kWidthPx, std::to_string(g_widthPx.load(std::memory_order_relaxed)), "Width", true);

		bool styleChanged = false;
		styleChanged |= ImGui::RadioButton("Solid", &style, 0); ImGui::SameLine();
		styleChanged |= ImGui::RadioButton("Gradient", &style, 1); ImGui::SameLine();
		styleChanged |= ImGui::RadioButton("Rainbow", &style, 2);
		if (styleChanged) {
			g_style.store(style, std::memory_order_relaxed);
			g_hsvSyncNeeded.store(true, std::memory_order_release);
			g_texDirty.store(true, std::memory_order_release);
			SaveSetting(kStyle, std::to_string(style), "Style", true);
		}

		if (style == 0) {
			DrawColorWheelPicker(false, contentW, S);
		} else if (style == 1) {
			DrawColorWheelPicker(true, contentW, S);
		}

		if (style == 1 || style == 2) {
			if (ImGui::Checkbox("Animate", &animate)) {
				g_animate.store(animate, std::memory_order_relaxed);
				g_colorDirty.store(true, std::memory_order_release);
				SaveSetting(kAnimate, animate ? "1" : "0", "Animate", true);
			}
			if (animate) {
				int speed = g_animSpeed.load(std::memory_order_relaxed);
				ImGui::SetNextItemWidth(sliderW);
				if (ImGui::SliderInt("Speed", &speed, 1, 10)) {
					g_animSpeed.store(speed, std::memory_order_relaxed);
				}
				if (ImGui::IsItemDeactivatedAfterEdit())
					SaveSetting(kAnimSpeed, std::to_string(speed), "Speed", true);
			}
		}

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 14.0f * S);
		if (ImGui::Button("Restore Defaults")) {
			g_style.store(0, std::memory_order_relaxed);
			g_useCustomColor.store(false, std::memory_order_relaxed);
			g_thumbColor.store(kStockThumbPreview, std::memory_order_relaxed);
			g_thumbColor2.store(kDefaultColor2, std::memory_order_relaxed);
			g_animate.store(false, std::memory_order_relaxed);
			g_animSpeed.store(kDefaultAnimSpeed, std::memory_order_relaxed);
			g_widthPx.store(kDefaultWidthPx, std::memory_order_relaxed);
			g_hsvSyncNeeded.store(true, std::memory_order_release);
			g_texDirty.store(true, std::memory_order_release);
			SaveSetting(kStyle, "0", "Style", true);
			SaveSetting(kThumbColor, kDefaultToken, "Color", false);
			SaveSetting(kThumbColor2, ToHex8(kDefaultColor2), "Color 2", false);
			SaveSetting(kAnimate, "0", "Animate", true);
			SaveSetting(kAnimSpeed, std::to_string(kDefaultAnimSpeed), "Speed", true);
			SaveSetting(kWidthPx, std::to_string(kDefaultWidthPx), "Width", true);
		}

		// Large, easy-to-grab bottom-right corner resize triangle (locked aspect ratio, zero feedback loop).
		const ImVec2 winPos  = ImGui::GetWindowPos();
		const ImVec2 curSize = ImGui::GetWindowSize();
		const ImVec2 br(winPos.x + curSize.x, winPos.y + curSize.y);
		const float gripHit = 30.0f * S;
		const float gripVis = 18.0f * S;
		const ImVec2 mouse  = ImGui::GetIO().MousePos;

		ImGui::SetCursorScreenPos(ImVec2(br.x - gripHit, br.y - gripHit));
		ImGui::InvisibleButton("##custom_resize_grip", ImVec2(gripHit, gripHit));

		if (ImGui::IsItemActivated()) {
			g_resizing = true;
			g_resizeGripOffset = ImVec2(br.x - mouse.x, br.y - mouse.y);
		}
		if (ImGui::IsItemActive() && g_resizing) {
			const float targetW = (mouse.x + g_resizeGripOffset.x) - winPos.x;
			const float targetH = (mouse.y + g_resizeGripOffset.y) - winPos.y - titleBarH;
			const float denom   = baseWinW * baseWinW + baseWinH * baseWinH;
			const float proj    = (denom > 1.0f) ? ((targetW * baseWinW + targetH * baseWinH) / denom) : g_uiScale;
			g_uiScale = std::clamp(proj, kMinUiScale, kMaxUiScale);
		}
		if (ImGui::IsItemDeactivated()) {
			g_resizing = false;
		}

		const bool gripHot = ImGui::IsItemHovered() || g_resizing;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float inset = 2.0f;
		const ImVec2 gBR(br.x - inset, br.y - inset);
		const ImVec2 gBL(br.x - inset - gripVis, br.y - inset);
		const ImVec2 gTR(br.x - inset, br.y - inset - gripVis);
		const ImU32 triCol = g_resizing
			? IM_COL32(110, 175, 255, 235)
			: (gripHot ? IM_COL32(95, 160, 245, 210) : IM_COL32(75, 130, 200, 155));
		dl->AddTriangleFilled(gBL, gTR, gBR, triCol);

		// Subtle grip ribs for clear visual affordance
		const ImU32 ribCol = gripHot ? IM_COL32(255, 255, 255, 220) : IM_COL32(230, 240, 255, 135);
		for (int i = 1; i <= 2; ++i) {
			const float f = static_cast<float>(i) / 3.0f;
			const ImVec2 p1(gBR.x - gripVis * f, gBR.y - 2.0f);
			const ImVec2 p2(gBR.x - 2.0f, gBR.y - gripVis * f);
			dl->AddLine(p1, p2, ribCol, 1.4f);
		}

		// Keep a visible cursor on top of the picker if Rocksmith's WndProc hides/clears the OS cursor.
		const bool interacting = ImGui::IsWindowHovered(
			ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
			|| (g_dragPart != WheelDragPart::None)
			|| g_resizing;
		if (interacting) {
			ImGui::SetMouseCursor(gripHot ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_Arrow);
			CURSORINFO ci{};
			ci.cbSize = sizeof(ci);
			const bool osCursorVisible = GetCursorInfo(&ci) && ((ci.flags & CURSOR_SHOWING) != 0) && (ci.hCursor != nullptr);
			if (!ImGui::GetIO().MouseDrawCursor && !osCursorVisible) {
				DrawFallbackArrowCursor(dl, mouse);
			}
		}
		ImGui::PopStyleVar(4);
	}
	ImGui::End();
	ImGui::PopStyleVar(1);
	if (!keepOpen) {
		g_windowOpen.store(false, std::memory_order_relaxed);
		g_resizing = false;
	}
}
void BetterScrollbarMod::OnMenuTick(ModContext& c) {
	const uint32_t logMask = g_pendingLogMask.exchange(0, std::memory_order_relaxed);
	if (logMask & kLogCommonLib)
		LOG_INFO("(BetterScrollbar) Patched commonlib.gfx canvas to " << kMaxNativeWidthPx << " px" << std::endl);
	if (logMask & kLogGrid)
		LOG_INFO("(BetterScrollbar) Patched commonlib.gfx 9-slice grids for 30 px canvas" << std::endl);
	if (logMask & kLogLasHitbox)
		LOG_INFO("(BetterScrollbar) Patched las_songslist.gfx (full-track ListSceneThumb hitbox)" << std::endl);
	if (logMask & kLogLasDepth)
		LOG_INFO("(BetterScrollbar) Patched las_songslist.gfx (ListSceneThumb depth = 99999)" << std::endl);
	if (logMask & kLogLasXPos)
		LOG_INFO("(BetterScrollbar) Patched las_songslist.gfx (centered SetScrollBarXPos -4 px)" << std::endl);
	if (logMask & kLogLasBottom)
		LOG_INFO("(BetterScrollbar) Patched las_songslist.gfx (fixed bottom-of-track gap)" << std::endl);

	const uint64_t frame = g_renderFrameId.load(std::memory_order_relaxed);
	const uint64_t thumbFrame = g_thumbVisibleFrame.load(std::memory_order_relaxed);
	const bool scrollbarVisible = (frame > 0 && thumbFrame > 0 && (frame - thumbFrame) <= 4u);
	if (!g_modEnabled.load(std::memory_order_relaxed) || Menu::menuEnabled || !scrollbarVisible) {
		prevLeftDown = false;
		nudgeStage = 0;
		return;
	}

	const HWND hwnd = D3DHooks::hThisWnd;
	if (!hwnd || GetForegroundWindow() != hwnd) {
		prevLeftDown = false;
		nudgeStage = 0;
		return;
	}

	// Scaleform's ListSceneThumb only snaps to a stationary track click once it receives a mouse-move
	// delta; inject a 1-px round-trip nudge while the song-list scrollbar is visible on screen.
	c.RequestFastTick();
	const bool leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;

	if (nudgeStage == 1) {
		if (leftDown) {
			INPUT inp{};
			inp.type = INPUT_MOUSE;
			inp.mi.dwFlags = MOUSEEVENTF_MOVE;
			inp.mi.dy = 1;
			SendInput(1, &inp, sizeof(INPUT));
			nudgeStage = 2;
		} else {
			nudgeStage = 0;
		}
	} else if (nudgeStage == 2) {
		INPUT inp{};
		inp.type = INPUT_MOUSE;
		inp.mi.dwFlags = MOUSEEVENTF_MOVE;
		inp.mi.dy = -1;
		SendInput(1, &inp, sizeof(INPUT));
		nudgeStage = 0;
	}

	if (leftDown && !prevLeftDown)
		nudgeStage = 1;
	prevLeftDown = leftDown;
}

static Framework::ModRegistrar<BetterScrollbarMod> _betterScrollbarModReg;