#include "../stdafx.h"
#include "ExtendedRangeMode.hpp"
#include "CollectColors.hpp"
#include "../GameReads/ExtendedRangeReads.hpp"
#include "../D3D/D3D.hpp"
#include "../D3D/D3DHooks.hpp"
#include "../Settings.hpp"
#include "../StringState.h"
#include "TwitchMod.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

using Settings::StringColorMode;
namespace Setting = Settings::Setting;

/// <param name="stringnum"> - Number of string</param>
/// <param name="state"> - Structs::string_state</param>
/// <returns>Pointer to String Color</returns>
uintptr_t GetStringColor(uintptr_t stringnum, int state) {
	const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
	const auto& memory = MemUtil::LiveMemory();
	const int mode = ExtendedRangeReads::ModeOf(memory, manager, 0);
	return ExtendedRangeReads::StockColor(memory, manager, mode, stringnum, state);
}

namespace {
	// The string states Use Exact Colors writes.
	constexpr std::array<int, 15> kExactColorStates = {
		Ambient, Enabled, Disabled, Glow, PegsTuning, PegsReset, PegsInactive, PegsInTune, PegsNotInTune,
		EvenHighlightedFretNumber, TextIndicator, Text, BodyPrev, BodyNorm, BodyAcc,
	};
	constexpr size_t kEnabledStateIdx = 1;
	constexpr int kStringCount = 6;
	constexpr int kColorModes = 2;

	using StateColors = std::array<std::array<RSColor, kStringCount>, kExactColorStates.size()>;

	// MainThread only. The game's own string colors per color mode (0 normal, 1 colorblind), saved before
	// anything recolors them, and the exact colors built from them, per game color mode and per INI color set.
	std::array<StateColors, kColorModes> gameStringColors{};
	bool gameStringColorsSaved = false;
	std::array<std::array<StateColors, 2>, kColorModes> exactStringColors{};
	StateColors exactZagColors{};

	const ColorList& ZagColors() {
		static const ColorList colors = [] {
			const RSColor palette[] = {
				{ 255, 79, 90 }, { 226, 193, 2 }, { 29, 172, 249 }, { 255, 146, 22 },
				{ 63, 204, 12 }, { 200, 37, 237 }, { 0, 198, 142 }
			};
			ColorList lanes;
			for (unsigned lane = 0; lane < 6; ++lane)
				lanes.push_back(palette[ExtendedRangePolicy::ColorSlot(lane, true)]);
			return lanes;
		}();
		return colors;
	}

	// The color mode the game is drawing with, or -1 before it is available.
	int ActiveColorMode(unsigned player = 0) {
		const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		return ExtendedRangeReads::ModeOf(MemUtil::LiveMemory(), manager, player);
	}

	uintptr_t StringColorInMode(int mode, int stringnum, int state) {
		const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		return ExtendedRangeReads::StockColor(MemUtil::LiveMemory(), manager, mode, stringnum, state);
	}

	// Each state starts from the game's color for the string whose color is closest to the user's, moved to
	// the user's color. Picking one of the game's own string colors gives exactly the game's colors.
	StateColors BuildExactColors(const StateColors& game, const ColorList& targets) {
		const auto& gameEnabled = game[kEnabledStateIdx];
		const ColorList anchors(gameEnabled.begin(), gameEnabled.end());

		StateColors exact{};
		for (int strIndex = 0; strIndex < kStringCount; strIndex++) {
			const size_t source = CollectColors::NearestColor(targets[strIndex], anchors, strIndex);
			for (size_t stateIdx = 0; stateIdx < kExactColorStates.size(); stateIdx++)
				exact[stateIdx][strIndex] = CollectColors::Recolor(game[stateIdx][source], anchors[source], targets[strIndex]);
		}

		return exact;
	}

	void RebuildExactColors() {
		if (!gameStringColorsSaved)
			return;

		for (const bool colorBlind : { false, true }) {
			const ColorList targets = Settings::GetStringColors(colorBlind);
			if (targets.size() < kStringCount)
				return;

			for (int mode = 0; mode < kColorModes; mode++)
				exactStringColors[mode][colorBlind] = BuildExactColors(gameStringColors[mode], targets);
		}
		exactZagColors = BuildExactColors(gameStringColors[1], ZagColors());
	}
}

/// <summary>
/// Save the game's own string colors in both color modes, once. Use Exact Colors builds every string color from
/// these, so this runs before anything recolors the strings, even with the option off.
/// </summary>
void ERMode::SaveGameStringColors() {
	if (gameStringColorsSaved)
		return;

	std::array<StateColors, kColorModes> saved{};
	for (int mode = 0; mode < kColorModes; mode++) {
		for (size_t stateIdx = 0; stateIdx < kExactColorStates.size(); stateIdx++) {
			for (int strIndex = 0; strIndex < kStringCount; strIndex++) {
				const uintptr_t color = StringColorInMode(mode, strIndex, kExactColorStates[stateIdx]);
				// Not loaded yet; the next tick tries again.
				if (!color)
					return;

				const auto value = MemUtil::LiveMemory().Read<RSColor>(color);
				if (!value) return;
				saved[mode][stateIdx][strIndex] = *value;
			}
		}
	}

	gameStringColors = saved;
	gameStringColorsSaved = true;
	RebuildExactColors();
}

namespace {
	bool AppendColor(MemUtil::PreparedPatchSet& patches, uintptr_t color, const RSColor& desired) {
		if (!color) return false;

		RSColor current;
		if (!MemUtil::LiveMemory().ReadBytes(color, &current, sizeof(current))) return false;
		if (memcmp(&current, &desired, sizeof(current)) == 0) return true;

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<void*>(color);
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = { reinterpret_cast<const unsigned char*>(&current), sizeof(current) };
		request.replacementBytes = { reinterpret_cast<const unsigned char*>(&desired), sizeof(desired) };
		return patches.Append(request);
	}

	bool FlushColorPatches(MemUtil::PreparedPatchSet& patches, uintptr_t expectedManager) {
		if (!patches.Size())
			return true;
		const uintptr_t currentManager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		if (expectedManager != currentManager) {
#ifdef _DEBUG
			static bool loggedManagerMismatch = false;
			if (!loggedManagerMismatch) {
				loggedManagerMismatch = true;
				LOG_WARNING("(ER) FlushColorPatches aborted: manager changed (" << std::hex << expectedManager
					<< " -> " << currentManager << std::dec << ")" << std::endl);
			}
#endif
			return false;
		}
		const MemUtil::PatchResult result = patches.Commit();
		const bool ok = result == MemUtil::PatchResult::Installed;
#ifdef _DEBUG
		if (!ok) {
			static bool loggedCommitFail = false;
			if (!loggedCommitFail) {
				loggedCommitFail = true;
				LOG_WARNING("(ER) FlushColorPatches failed: result=" << static_cast<int>(result)
					<< " count=" << patches.Size() << std::endl);
			}
		}
#endif
		patches.Reset();
		return ok;
	}

	bool SetExactColors(MemUtil::PreparedPatchSet& patches, uintptr_t manager, int mode, const StateColors& exact, bool tuner) {
		std::array<uintptr_t, ExtendedRangePolicy::kColorPatchBatchLimit> queued{};
		size_t queuedCount = 0;

		for (size_t stateIdx = 0; stateIdx < kExactColorStates.size(); stateIdx++) {
			const int state = kExactColorStates[stateIdx];
			const bool peg = ExtendedRangePolicy::UseStringForPeg(tuner, mode, state);
			const auto& source = exact[peg ? kEnabledStateIdx : stateIdx];
			for (int strIndex = 0; strIndex < kStringCount; strIndex++) {
				if (patches.Size() >= ExtendedRangePolicy::kColorPatchBatchLimit) {
					if (!FlushColorPatches(patches, manager))
						return false;
					queuedCount = 0;
				}
				const uintptr_t color = StringColorInMode(mode, strIndex, state);
				if (!color)
					continue;
				if (std::find(queued.begin(), queued.begin() + queuedCount, color) != queued.begin() + queuedCount)
					continue;
				const size_t before = patches.Size();
				if (!AppendColor(patches, color, source[strIndex])) {
#ifdef _DEBUG
					static bool loggedAppendFail = false;
					if (!loggedAppendFail) {
						loggedAppendFail = true;
						LOG_WARNING("(ER) AppendColor failed: mode=" << mode << " state=" << state
							<< " str=" << strIndex << " addr=0x" << std::hex << color << std::dec << std::endl);
					}
#endif
					return false;
				}
				if (patches.Size() > before)
					queued[queuedCount++] = color;
			}
		}
		return true;
	}
}

/// <summary>
/// Store backup of original string color.
/// </summary>
/// <param name="strings"> - Pointers to string colors</param>
/// <param name="state"> - Structs::string_state</param>
void ERMode::InitStrings(std::vector<uintptr_t>& strings, int state) {
	strings.clear();
	for (int strIndex = 0; strIndex < 6;strIndex++)
		strings.push_back(GetStringColor(strIndex, state));
}

/// <summary>
/// Set strings to their respective colors
/// </summary>
/// <param name="strings"> - Pointers to string colors</param>
/// <param name="colors"> - New String Colors</param>
void ERMode::SetColors(std::vector<uintptr_t> strings, std::vector<RSColor> colors) {
	MemUtil::PreparedPatchSet patches;
	for (int strIndex = 0; strIndex < kStringCount; ++strIndex) {
		if (!AppendColor(patches, strings[strIndex], colors[strIndex]))
			return;
	}
	if (patches.Size()) patches.Commit();
}

void ERMode::Initialize() {
	std::map<std::string, RSColor> emptyMap;

	for (int str = 0; str < 6; str++)
		customColors.emplace_back(emptyMap);
}

void ERMode::SetCustomColors(int strIdx, const ColorMap& customColorMap) {
	customColors[strIdx] = customColorMap;
}

ColorMap ERMode::GetCustomColors(int strIdx, bool CB) {
	return CollectColors::BuildStringColors(Settings::GetStringColors(CB)[strIdx], strIdx, CB);
}

void ERMode::SetCustomColors() {
	if (customColors.size() < 6) {
		customColors.resize(6);
	}
	for (int strIdx = 0; strIdx < 6; strIdx++) {
		ColorMap customColorsFull;

		ColorMap normalColors = GetCustomColors(strIdx, false);
		ColorMap cbColors = GetCustomColors(strIdx, true);

		customColorsFull.insert(normalColors.begin(), normalColors.end());
		customColorsFull.insert(cbColors.begin(), cbColors.end());

		ERMode::SetCustomColors(strIdx, customColorsFull);
	}

	RebuildExactColors();
}

namespace {
	void ClampColorComponents(RSColor& c) {
		auto clamp = [](float& value) {
			if (value > 1.0f) value = value - (value - 1.0f);
			if (value < 0.0f) value *= -1.0f;
		};

		clamp(c.r);
		clamp(c.g);
		clamp(c.b);
	}

	// The game's note color ramp: one row per string, 8 normal rows then 8 colorblind rows, the same layout
	// as the gradient textures. Render thread only, and empty until the first note head is drawn.
	constexpr UINT kRampWidth = 256;
	constexpr UINT kRampHeight = 128;
	constexpr int kRampRows = 16;
	constexpr int kRampRowHeight = 8;
	ColorList noteColorRamp;
	bool noteColorRampUnsupported = false;

	// The colors each row of the game's ramp was made for.
	ColorList NoteColorRampAnchors() {
		ColorList anchors;
		anchors.reserve(kRampRows);
		for (const std::string& hex : Settings::defaultStrColors)
			anchors.push_back(Settings::ConvertHexToColor(hex));
		for (const std::string& hex : Settings::defaultStrColorsCB)
			anchors.push_back(Settings::ConvertHexToColor(hex));

		return anchors;
	}

	BYTE ToByte(float value) {
		const float clamped = (std::min)((std::max)(value, 0.0f), 1.0f);
		return static_cast<BYTE>(clamped * 255.0f + 0.5f);
	}

	// One texel of a row: recolored from the game's ramp once it is read, a plain dark to color to white
	// ramp until then.
	RSColor ExactRampTexel(const RSColor& target, const ColorList& anchors, size_t sourceRow, UINT x) {
		const bool haveGameRamp = noteColorRamp.size() == kRampWidth * kRampRows;
		if (haveGameRamp)
			return CollectColors::Recolor(noteColorRamp[sourceRow * kRampWidth + x], anchors[sourceRow], target);

		const CollectColors::HSLColor hsl = CollectColors::ToHSL(target);
		return CollectColors::FromHSL({ hsl.h, hsl.s, static_cast<float>(x) / (kRampWidth - 1) });
	}

	void FillExactRamp(const D3DLOCKED_RECT& locked, const ColorList& colorSet) {
		const ColorList anchors = NoteColorRampAnchors();

		for (int row = 0; row < kRampRows; row++) {
			const RSColor target = row < static_cast<int>(colorSet.size()) ? colorSet[row] : anchors[row];
			// Shade from the game row whose color is closest; its own row wins ties.
			const size_t sourceRow = CollectColors::NearestColor(target, anchors, row);

			for (UINT x = 0; x < kRampWidth; x++) {
				const RSColor texel = ExactRampTexel(target, anchors, sourceRow, x);
				const D3DCOLOR pixel = D3DCOLOR_ARGB(255, ToByte(texel.r), ToByte(texel.g), ToByte(texel.b));

				for (int y = row * kRampRowHeight; y < (row + 1) * kRampRowHeight; y++)
					reinterpret_cast<D3DCOLOR*>(static_cast<BYTE*>(locked.pBits) + y * locked.Pitch)[x] = pixel;
			}
		}
	}

	// Use Exact Colors: the game's own note color ramp recolored, so the shading matches the game's.
	void GenerateExactColorTexture(IDirect3DDevice9* pDevice, IDirect3DTexture9** ppTexture, const ColorList& colorSet) {
		D3D::ReleaseTexture(ppTexture);

		if (FAILED(pDevice->CreateTexture(kRampWidth, kRampHeight, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, ppTexture, nullptr)) || !*ppTexture) {
			LOG_ERROR("Use Exact Colors: failed to create the note color texture" << std::endl);
			*ppTexture = nullptr;
			return;
		}

		D3DLOCKED_RECT locked;
		if (FAILED((*ppTexture)->LockRect(0, &locked, nullptr, 0))) {
			LOG_ERROR("Use Exact Colors: failed to lock the note color texture" << std::endl);
			D3D::ReleaseTexture(ppTexture);
			return;
		}

		FillExactRamp(locked, colorSet);
		(*ppTexture)->UnlockRect(0);
	}

	void GenerateColorTexture(IDirect3DDevice9* pDevice, IDirect3DTexture9** ppTexture, const ColorList& colorsNormal, const ColorList& colorsColorBlind) {
		ColorList colorSet;
		colorSet.reserve(colorsNormal.size() + colorsColorBlind.size());
		colorSet.insert(colorSet.end(), colorsNormal.begin(), colorsNormal.end());
		colorSet.insert(colorSet.end(), colorsColorBlind.begin(), colorsColorBlind.end());

		GenerateExactColorTexture(pDevice, ppTexture, colorSet);
	}

	void GenerateRampVariants(IDirect3DDevice9* pDevice, std::array<LPDIRECT3DTEXTURE9, 3>& variants,
		const ColorList& colorsNormal, const ColorList& colorsExtended) {
		GenerateColorTexture(pDevice, &variants[static_cast<size_t>(ExtendedRangePolicy::RampVariant::NormalOnly)],
			colorsNormal, colorsNormal);
		GenerateColorTexture(pDevice, &variants[static_cast<size_t>(ExtendedRangePolicy::RampVariant::ExtendedOnly)],
			colorsExtended, colorsExtended);
		GenerateColorTexture(pDevice, &variants[static_cast<size_t>(ExtendedRangePolicy::RampVariant::Split)],
			colorsNormal, colorsExtended);
	}

	// A texture RSMods made can still be bound from an earlier draw; it must not be read as the game's ramp.
	bool IsRsModsTexture(IDirect3DBaseTexture9* texture) {
		auto matches = [texture](IDirect3DTexture9* ours) {
			return ours && static_cast<IDirect3DBaseTexture9*>(ours) == texture;
		};

		const bool erTexture = std::ranges::any_of(ERMode::customStringColorTextures, matches)
			|| std::ranges::any_of(ERMode::customNoteColorTextures, matches)
			|| std::ranges::any_of(ERMode::rainbowTextures, matches);
		const bool twitchTexture = matches(TwitchMod::twitchUserDefinedTexture)
			|| std::ranges::any_of(TwitchMod::randomTextures, matches);
		return erTexture || twitchTexture || matches(nonexistentTexture);
	}

	UINT BytesPerTexel(D3DFORMAT format) {
		if (format == D3DFMT_A8R8G8B8 || format == D3DFMT_X8R8G8B8)
			return 4;
		if (format == D3DFMT_R8G8B8)
			return 3;
		return 0;
	}

	// The middle line of each row of a locked ramp, in B, G, R(, A) byte order.
	ColorList ReadRampRows(const D3DLOCKED_RECT& locked, UINT bytesPerTexel) {
		ColorList ramp;
		ramp.reserve(kRampWidth * kRampRows);

		for (int row = 0; row < kRampRows; row++) {
			const int y = row * kRampRowHeight + kRampRowHeight / 2;
			const BYTE* line = static_cast<const BYTE*>(locked.pBits) + y * locked.Pitch;

			for (UINT x = 0; x < kRampWidth; x++) {
				const BYTE* texel = line + x * bytesPerTexel;
				ramp.emplace_back(texel[2] / 255.0f, texel[1] / 255.0f, texel[0] / 255.0f);
			}
		}

		return ramp;
	}

	// Reads the ramp if the texture has its size and a format we can read. True when it was read.
	bool ReadNoteColorRamp(IDirect3DTexture9* texture) {
		D3DSURFACE_DESC desc;
		const bool rampSized = SUCCEEDED(texture->GetLevelDesc(0, &desc))
			&& desc.Width == kRampWidth && desc.Height == kRampHeight;
		if (!rampSized)
			return false;

		const UINT bytesPerTexel = BytesPerTexel(desc.Format);
		if (bytesPerTexel == 0) {
			LOG_ERROR("Use Exact Colors: unsupported note color ramp format " << desc.Format << ". Using the fallback ramp." << std::endl);
			noteColorRampUnsupported = true;
			return false;
		}

		D3DLOCKED_RECT locked;
		if (FAILED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY)))
			return false;

		noteColorRamp = ReadRampRows(locked, bytesPerTexel);
		texture->UnlockRect(0);
		LOG_INFO("Use Exact Colors: read the game's note color ramp" << std::endl);
		return true;
	}
	// Render-thread only cache of live Gamebryo ramp textures discovered from X_THEAD.
	std::vector<std::pair<IDirect3DBaseTexture9*, ExtendedRangePolicy::RampKind>> g_discoveredRamps;
	std::chrono::steady_clock::time_point g_lastRampScan{};
	bool g_hasScannedRamps = false;
}

void ERMode::ClearDiscoveredGameRamps() noexcept {
	g_discoveredRamps.clear();
	g_hasScannedRamps = false;
}

void ERMode::RefreshGameRamps(IDirect3DDevice9* pDevice) {
	const auto now = std::chrono::steady_clock::now();
	if (g_hasScannedRamps && (now - g_lastRampScan) < std::chrono::milliseconds(500))
		return;

	const uintptr_t csAddr = Offsets::niTextureListCs.Get();
	const ExtendedRangeReads::NiTextureAddresses addrs{
		Offsets::niTextureListHead.Get(),
		Offsets::niSourceTextureVt54.Get(),
		Offsets::niSourceTextureVt50.Get(),
		Offsets::niRendDataVt.Get()
	};
	if (!csAddr || !addrs.listHead || !addrs.vtSource54 || !addrs.vtSource50 || !addrs.vtRendData)
		return;

	auto* cs = reinterpret_cast<CRITICAL_SECTION*>(csAddr);
	if (!TryEnterCriticalSection(cs))
		return;

	std::vector<ExtendedRangeReads::DiscoveredRamp> found;
	const bool ok = ExtendedRangeReads::WalkNiTextureRamps(MemUtil::LiveMemory(), addrs, found);
	LeaveCriticalSection(cs);

	g_lastRampScan = now;
	g_hasScannedRamps = true;
	if (!ok)
		return;

	g_discoveredRamps.clear();
	g_discoveredRamps.reserve(found.size());
	bool capturedNoteRamp = false;
	for (const auto& entry : found) {
		auto* tex = reinterpret_cast<IDirect3DBaseTexture9*>(entry.d3d);
		if (!tex || IsRsModsTexture(tex))
			continue;
		g_discoveredRamps.emplace_back(tex, entry.kind);
		if (!capturedNoteRamp && entry.kind == ExtendedRangePolicy::RampKind::Note
			&& noteColorRamp.empty() && !noteColorRampUnsupported) {
			if (ReadNoteColorRamp(static_cast<IDirect3DTexture9*>(tex)))
				capturedNoteRamp = true;
		}
	}

	if (capturedNoteRamp && pDevice) {
		GenerateStringTextures(pDevice);
		GenerateNoteTextures(pDevice);
	}
}

ExtendedRangePolicy::RampKind ERMode::ClassifyStage1Texture(IDirect3DBaseTexture9* texture) noexcept {
	if (!texture || IsRsModsTexture(texture))
		return ExtendedRangePolicy::RampKind::NotRamp;
	for (const auto& [ptr, kind] : g_discoveredRamps) {
		if (ptr == texture)
			return kind;
	}
	return ExtendedRangePolicy::RampKind::NotRamp;
}

/// <summary>
/// Read the game's note color ramp from texture stage 1, once. Call it while a note head is being drawn,
/// before anything replaces that stage's texture.
/// </summary>
/// <returns>True if this call read it, so the note color textures should be rebuilt.</returns>
bool ERMode::CaptureNoteColorRamp(IDirect3DDevice9* pDevice) {
	if (!noteColorRamp.empty() || noteColorRampUnsupported)
		return false;

	IDirect3DBaseTexture9* bound = nullptr;
	if (FAILED(pDevice->GetTexture(1, &bound)) || !bound)
		return false;

	const bool gameTexture = bound->GetType() == D3DRTYPE_TEXTURE && !IsRsModsTexture(bound);
	const bool captured = gameTexture && ReadNoteColorRamp(static_cast<IDirect3DTexture9*>(bound));
	bound->Release();
	return captured;
}

void ERMode::GenerateStringTextures(IDirect3DDevice9* pDevice) {
	const auto mode = Settings::GetStringColorMode();
	if (!Settings::IsOn(Settings::Setting::ExtendedRangeEnabled) && mode != StringColorMode::Custom && mode != StringColorMode::Zag) {
		for (auto& tex : customStringColorTextures)
			D3D::ReleaseTexture(&tex);
		return;
	}
	auto normal = Settings::GetStringColors(false);
	auto extended = Settings::GetStringColors(true);
	if (mode == StringColorMode::Zag && extended.size() >= ZagColors().size()) {
		// Inactive custom settings must not colour the normal half of the Zag ramp.
		normal.clear();
		for (const auto& hex : Settings::defaultStrColors)
			normal.push_back(Settings::ConvertHexToColor(hex));
		std::copy(ZagColors().begin(), ZagColors().end(), extended.begin());
	}
	GenerateRampVariants(pDevice, customStringColorTextures, normal, extended);
}

void ERMode::GenerateNoteTextures(IDirect3DDevice9* pDevice) {
	if (!Settings::IsOn(Settings::Setting::SeparateNoteColors) || Settings::GetNoteColorMode() != Settings::NoteColorMode::Custom) {
		for (auto& tex : customNoteColorTextures)
			D3D::ReleaseTexture(&tex);
		return;
	}
	GenerateRampVariants(pDevice, customNoteColorTextures, Settings::GetNoteColors(false), Settings::GetNoteColors(true));
}

void ERMode::GenerateRainbowTextures(IDirect3DDevice9* pDevice) {
	if (!RainbowNotesEnabled && !Settings::IsOn(Settings::Setting::RainbowNotesEnabled)) {
		for (auto& tex : rainbowTextures) {
			D3D::ReleaseTexture(&tex);
		}
		return;
	}

	const size_t expectedCount = static_cast<size_t>(360.0f / rainbowSpeed);
	if (rainbowTextures.size() != expectedCount) {
		rainbowTextures.resize(expectedCount, nullptr);
	}

	int currTexture = 0;
	constexpr float stringOffset = 20.0f;
	constexpr int stringCount = 6;

	for (float h = 0.0f; h < 360.0f; h += rainbowSpeed) {
		ColorList colorsRainbow;
		colorsRainbow.reserve(stringCount + 2);

		for (int i = 0; i < stringCount; ++i) {
			RSColor c;
			c.setH(h + (stringOffset * i));
			ClampColorComponents(c);
			colorsRainbow.push_back(c);
		}

		colorsRainbow.insert(colorsRainbow.end(), 2, colorsRainbow.back());

		ColorList colorSet;
		colorSet.reserve(colorsRainbow.size() * 2);
		colorSet.insert(colorSet.end(), colorsRainbow.begin(), colorsRainbow.end());
		colorSet.insert(colorSet.end(), colorsRainbow.begin(), colorsRainbow.end());

		D3D::GenerateGradientTexture(pDevice, &rainbowTextures[currTexture++], colorSet);
	}
}

void ERMode::RegenerateTextures(IDirect3DDevice9* pDevice) {
	if (!pDevice) return;
	GenerateStringTextures(pDevice);
	GenerateNoteTextures(pDevice);
	GenerateRainbowTextures(pDevice);
	// customColors is rebuilt on MainThread (ExtendedRangeMod), where PublishColors reads it, not here on the render thread.
}

void ERMode::ReleaseTextures() {
	ClearDiscoveredGameRamps();
	for (auto& tex : customStringColorTextures) {
		D3D::ReleaseTexture(&tex);
	}
	for (auto& tex : customNoteColorTextures) {
		D3D::ReleaseTexture(&tex);
	}
	for (auto& tex : rainbowTextures) {
		D3D::ReleaseTexture(&tex);
	}
}

namespace {
	// Write the six stock columns both players share before the selector flips, so strings change at once.
	bool PublishColors(int mode, StringColorMode palette, bool tuner) {
		const bool custom = palette == StringColorMode::Custom;
		const bool zag = palette == StringColorMode::Zag && mode == 1;
		if (!custom && !zag) return true;

		const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		if (!manager) return false;

		MemUtil::PreparedPatchSet patches;
		const StateColors& exact = zag ? exactZagColors : exactStringColors[mode][mode == 1];
		if (!SetExactColors(patches, manager, mode, exact, tuner))
			return false;

		return FlushColorPatches(patches, manager);
	}
}

std::vector<RSColor> oldNormal, oldDisabled, oldEnabled, oldGlow, oldAmb;

/// <summary>
/// Run ResetString on all six strings.
/// </summary>
bool ERMode::ResetAllStrings() {
	if (!ColorsSaved)
		return false;

	for (int str = 0; str < 6;str++)
		ResetString(str);
	return true;
}

/// <summary>
/// Reset a string back to the original color
/// </summary>
/// <param name="strIndex"> - Current String (zero indexed)</param>
void ERMode::ResetString(int strIndex) {
	std::vector<uintptr_t> stringsGlow, stringsDisabled, stringsAmb, stringsEnabled, stringsPegInTune, stringsPegNotInTune, stringsText, stringsPart, stringsBodyNorm, stringsBodyAcc, stringsBodyPrev;

	// Get the original values for a string.
	InitStrings(stringsGlow, Glow);
	InitStrings(stringsDisabled, Disabled);
	//InitStrings(stringsAmb, Ambient);
	InitStrings(stringsEnabled, Enabled);

	MemUtil::PreparedPatchSet patches;
	if (!AppendColor(patches, stringsGlow[strIndex], oldGlow[strIndex])) return;
	if (!AppendColor(patches, stringsDisabled[strIndex], oldDisabled[strIndex])) return;
	if (!AppendColor(patches, stringsEnabled[strIndex], oldEnabled[strIndex])) return;
	if (patches.Size()) patches.Commit();
}

std::vector<std::vector<RSColor>> defaultColors;

/// <summary>
/// Set colors of strings depending on INI settings.
/// </summary>
bool ERMode::Toggle7StringMode(int mode, int second, bool tuner) {
	const int current = ActiveColorMode();
	if (current < 0) return false;
	if (mode < 0) mode = current;

	SaveGameStringColors();
	if (!gameStringColorsSaved) return false;

	if (!ColorsSaved) {
		const auto& stock = gameStringColors[0];
		for (int i = 0; i < kStringCount; i++) {
			oldAmb.push_back(stock[0][i]);
			oldEnabled.push_back(stock[kEnabledStateIdx][i]);
			oldDisabled.push_back(stock[2][i]);
			oldGlow.push_back(stock[3][i]);
		}
		ColorsSaved = true;
	}

	if (Settings::IsTwitchSettingEnabled(Setting::Twitch::SolidNotes))
		return true;

	const auto palette = Settings::GetStringColorMode();
	if (palette == StringColorMode::Custom || palette == StringColorMode::Zag) {
		if (!PublishColors(0, palette, tuner) || !PublishColors(1, palette, tuner))
			return false;
	}
	else {
		if (!PublishColors(mode, palette, tuner)) return false;
		if (second >= 0 && second != mode && !PublishColors(second, palette, tuner))
			return false;
	}

	std::vector<uintptr_t> stringsTest;
	//NOTE: this overrides string colors, no matter if ER song or not
	if (Settings::GetStringColorMode() == StringColorMode::Test) { // If you want the color testing menu to work
		if (saveDefaults) {
			defaultColors.clear();
			for (int idx = 0; idx < 17; idx++) {
				InitStrings(stringsTest, (idx * 0x18 + 0x350));

				std::vector<RSColor> defaults;
				for (int i = 0; i < 6; i++)
					defaults.push_back(*(RSColor*)stringsTest[i]);

				defaultColors.push_back(defaults);
			}

			saveDefaults = false;
		}

		// Restore previously saved defaults.
		if (restoreDefaults) {
			for (int idx = 0; idx < 17; idx++) {
				InitStrings(stringsTest, (idx * 0x18 + 0x350));

				SetColors(stringsTest, defaultColors[idx]);
			}

			restoreDefaults = false;
		}
		else {
			stringsTest.clear();
			InitStrings(stringsTest, (currentOffsetIdx * 0x18 + 0x350));

			if (currColor == 0)
				SetColors(stringsTest, colorsBlack);
			else
				SetColors(stringsTest, colorsWhite);
		}

		InitStrings(stringsTest, Text);
		SetColors(stringsTest, colorsTest);
		LOG_INFO("Set custom colors" << std::endl);
	}
	return true;
}

namespace {
	std::atomic<ExtendedRangePolicy::RsxrPlayerStringCountFn> g_rsxrStringCountOverride{ nullptr };
}

void ERMode::SetRsxrPlayerStringCountOverride(ExtendedRangePolicy::RsxrPlayerStringCountFn fn) noexcept {
	g_rsxrStringCountOverride.store(fn, std::memory_order_relaxed);
}

int ERMode::GetRsxrPlayerStringCount(int playerIndex) noexcept {
	if (playerIndex < 0)
		return 0;
	if (auto overrideFn = g_rsxrStringCountOverride.load(std::memory_order_relaxed))
		return overrideFn(playerIndex);
	if (HMODULE dinput8 = GetModuleHandleW(L"dinput8.dll")) {
		if (FARPROC sym = GetProcAddress(dinput8, "rsxr_get_player_string_count")) {
			auto fn = reinterpret_cast<ExtendedRangePolicy::RsxrPlayerStringCountFn>(sym);
			return fn(playerIndex);
		}
	}
	return 0;
}

extern "C" __declspec(dllexport) uint32_t __cdecl GetExtendedRangeLowBColor() {
	const auto mode = Settings::GetStringColorMode();
	const bool isZag = mode == StringColorMode::Zag;
	const bool isCustom = mode == StringColorMode::Custom;
	uint32_t customRgb = 0;
	bool hasCustom = false;
	if (isCustom) {
		const auto cbColors = Settings::GetStringColors(true);
		if (!cbColors.empty()) {
			const RSColor& lowB = cbColors[0];
			customRgb = ExtendedRangePolicy::PackRgb24(lowB.r, lowB.g, lowB.b);
			hasCustom = true;
		}
	}
	return ExtendedRangePolicy::ResolveLowBColor(isZag, isCustom, hasCustom, customRgb);
}

void ERMode::RefreshStandalonePegSets() {
	// Skip when RSXR's native PegSet is active (RSXR refreshes cached peg RGBs itself).
	if (HMODULE dinput8 = GetModuleHandleW(L"dinput8.dll")) {
		if (FARPROC sym = GetProcAddress(dinput8, "g_rsxr_native_pegset")) {
			uint32_t nativePegset = 0;
			if (MemUtil::TryRead(reinterpret_cast<uintptr_t>(sym), nativePegset) && nativePegset != 0)
				return;
		}
	}

	const uintptr_t tunerMgrGlobal = Offsets::tunerManagerGlobal.Get();
	if (!tunerMgrGlobal) return;

	const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
	if (!manager) return;

	const auto& memory = MemUtil::LiveMemory();
	const auto tunerMgr = memory.Read<uint32_t>(tunerMgrGlobal);
	if (!tunerMgr || *tunerMgr < Framework::kLowestGameObject) return;

	MemUtil::PreparedPatchSet patches;
	for (unsigned slotIdx = 0; slotIdx < 4; ++slotIdx) {
		const auto session = memory.Read<uint32_t>(static_cast<uintptr_t>(*tunerMgr) + 0x10u + slotIdx * 4u);
		if (!session || *session < Framework::kLowestGameObject) continue;

		const auto player = memory.Read<uint32_t>(static_cast<uintptr_t>(*session) + 0x08u);
		if (!player || *player >= 2) continue;

		const int mode = ExtendedRangeReads::ModeOf(memory, manager, *player);
		if (mode < 0) continue;

		const auto guitar = memory.Read<uint32_t>(static_cast<uintptr_t>(*session) + 0x2Cu);
		if (!guitar || *guitar < Framework::kLowestGameObject) continue;

		const auto head = memory.Read<uint32_t>(static_cast<uintptr_t>(*guitar) + 0x18u);
		if (!head || *head < Framework::kLowestGameObject) continue;

		const auto pegs = memory.Read<uint32_t>(static_cast<uintptr_t>(*head) + 0x0Cu);
		if (!pegs || *pegs < Framework::kLowestGameObject) continue;

		const auto loaded = memory.Read<uint8_t>(static_cast<uintptr_t>(*pegs) + 0x08u);
		if (!loaded || !*loaded) continue;

		const auto activeCount = memory.Read<uint16_t>(static_cast<uintptr_t>(*pegs) + 0x04u);
		if (!activeCount || *activeCount == 0) continue;

		const unsigned limit = (std::min)(static_cast<unsigned>(*activeCount), 6u);
		for (unsigned s = 0; s < limit; ++s) {
			const uintptr_t slotAddr = static_cast<uintptr_t>(*pegs) + 0x0Cu + s * 0x28u;
			const auto taken = memory.Read<uint8_t>(slotAddr);
			if (!taken || !*taken) continue;

			const auto named = memory.Read<uint32_t>(slotAddr + 0x1Cu);
			if (!named || *named > 7) continue;

			const int state = *named == 0 ? PegsInactive : (*named == 1 ? PegsReset : PegsTuning);
			const unsigned strIdx = *named < 2 ? 0u : (*named - 2u);
			const uintptr_t srcAddr = ExtendedRangeReads::StockColor(memory, manager, mode, strIdx, state);
			const auto srcRgb = memory.Read<RSColor>(srcAddr);
			if (!srcRgb) continue;

			if (patches.Size() >= ExtendedRangePolicy::kColorPatchBatchLimit) {
				if (!FlushColorPatches(patches, manager))
					return;
			}
			AppendColor(patches, slotAddr + 0x10u, *srcRgb);
		}
	}
	FlushColorPatches(patches, manager);
}

/// <summary>
/// Toggle RainbowEnabled on / off.
/// </summary>
void ERMode::ToggleRainbowMode() {
	RainbowEnabled = !RainbowEnabled.load();
}

/// <summary>
/// Toggle RainbowNotesEnabled on / off.
/// </summary>
void ERMode::ToggleRainbowNotes() {
	SetRainbowNotes(!RainbowNotesEnabled.load());
}

/// <summary>
/// Turn RainbowNotesEnabled on / off.
/// </summary>
void ERMode::SetRainbowNotes(bool enabled) {
	RainbowNotesEnabled = enabled;
	if (!enabled)
		customNoteColorH.store(-1, std::memory_order_relaxed);
	D3DHooks::RecreateTextures = true;
}

/// <summary>
/// RainbowEnabled Middleware.
/// </summary>
bool ERMode::IsRainbowEnabled() {
	return RainbowEnabled;
}

/// <summary>
/// RainbowNotesEnabled Middleware.
/// </summary>
bool ERMode::IsRainbowNotesEnabled() {
	return RainbowNotesEnabled;
}

namespace {
	// The rainbow animation runs on this dedicated thread instead of the mod MainThread. 
	std::atomic<bool> g_rainbowWorkerRunning{ false };
	std::thread g_rainbowWorker;

	// Resolve the six colour addresses for one string state in a given colour mode.
	// Returns false and leaves `out` untouched if any string fails to resolve.
	bool TryResolveStringColorsForMode(int mode, std::array<uintptr_t, 6>& out, int state) {
		if (mode < 0 || mode >= kColorModes) return false;
		std::array<uintptr_t, 6> resolved{};

		for (int i = 0; i < 6; i++) {
			resolved[i] = StringColorInMode(mode, i, state);

			if (!resolved[i]) return false;
		}

		out = resolved;
		return true;
	}
}

// The blocking animation loop. Reads game memory and cycles the string colours 
// until both rainbow flags are cleared, then returns.
static void RainbowWorker() {
	// Clear the running flag on every exit path, so DoRainbow can relaunch the worker
	// next time the effect is enabled.
	struct RunningGuard {
		~RunningGuard() {
			ERMode::customNoteColorH.store(-1, std::memory_order_relaxed);
			g_rainbowWorkerRunning.store(false);
		}
	} runningGuard;

	// Re-resolved every frame rather than captured once up front, for both colour modes (P1 & P2).
	std::array<std::array<uintptr_t, 6>, kColorModes> stringsAmbient{}, stringsEnabled{}, stringsHigh{}, stringsDisabled{};

	// Latched once per mode, on the first frame that actually recolours that mode's strings.
	std::array<std::array<RSColor, 6>, kColorModes> oldAmbientColors{}, oldEnabledColors{}, oldHigh{}, oldDisabledColors{};
	std::array<bool, kColorModes> savedMode{ false, false };

	auto resolveMode = [&](int mode) {
		return TryResolveStringColorsForMode(mode, stringsAmbient[mode], Ambient)
			&& TryResolveStringColorsForMode(mode, stringsEnabled[mode], Enabled)
			&& TryResolveStringColorsForMode(mode, stringsHigh[mode], Glow)
			&& TryResolveStringColorsForMode(mode, stringsDisabled[mode], Disabled);
	};

	auto restoreMode = [&](int mode) {
		if (!savedMode[mode] || !resolveMode(mode)) return;
		MemUtil::PreparedPatchSet patches;
		for (int i = 0; i < 6; i++) {
			if (!AppendColor(patches, stringsAmbient[mode][i], oldAmbientColors[mode][i])
				|| !AppendColor(patches, stringsEnabled[mode][i], oldEnabledColors[mode][i])
				|| !AppendColor(patches, stringsHigh[mode][i], oldHigh[mode][i])
				|| !AppendColor(patches, stringsDisabled[mode][i], oldDisabledColors[mode][i]))
				return;
		}
		if (patches.Size()) patches.Commit();
		savedMode[mode] = false;
	};

	auto restoreAllModes = [&]() {
		for (int mode = 0; mode < kColorModes; ++mode) {
			restoreMode(mode);
		}
	};

	// Start with Red.
	RSColor c;
	c.r = 1.f;
	c.g = 0.f;
	c.b = 0.f;

	float h = 0.f;
	const float speed = ERMode::rainbowSpeed;
	constexpr float stringOffset = 20.f;
	const int frameCount = (std::max)(1, static_cast<int>(360.0f / speed));
	while (ERMode::RainbowEnabled || ERMode::RainbowNotesEnabled) {
		h += speed;
		if (h >= 360.f) { h -= 360.f; }

		if (ERMode::RainbowNotesEnabled.load(std::memory_order_relaxed)) {
			const int frameIdx = static_cast<int>(h / speed) % frameCount;
			ERMode::customNoteColorH.store(frameIdx, std::memory_order_relaxed);
		}
		else {
			ERMode::customNoteColorH.store(-1, std::memory_order_relaxed);
		}

		const int mode0 = ActiveColorMode(0);
		const int mode1 = ActiveColorMode(1);
		const bool modeActive[kColorModes] = {
			mode0 == 0 || mode1 == 0,
			mode0 == 1 || mode1 == 1
		};

		if (ERMode::RainbowEnabled) {
			for (int mode = 0; mode < kColorModes; ++mode) {
				if (!modeActive[mode] || !resolveMode(mode)) continue;

				if (!savedMode[mode]) {
					bool savedAll = true;
					for (int i = 0; i < 6 && savedAll; i++) {
						const auto amb = MemUtil::LiveMemory().Read<RSColor>(stringsAmbient[mode][i]);
						const auto ena = MemUtil::LiveMemory().Read<RSColor>(stringsEnabled[mode][i]);
						const auto hi = MemUtil::LiveMemory().Read<RSColor>(stringsHigh[mode][i]);
						const auto dis = MemUtil::LiveMemory().Read<RSColor>(stringsDisabled[mode][i]);
						savedAll = amb && ena && hi && dis;
						if (savedAll) {
							oldAmbientColors[mode][i] = *amb;
							oldEnabledColors[mode][i] = *ena;
							oldHigh[mode][i] = *hi;
							oldDisabledColors[mode][i] = *dis;
						}
					}
					savedMode[mode] = savedAll;
				}

				if (savedMode[mode]) {
					MemUtil::PreparedPatchSet patches;
					bool ready = true;
					for (int i = 0; i < 6 && ready; i++) {
						float newH = h + (stringOffset * i);
						if (newH >= 360.f) newH -= 360.f;
						c.setH(newH);

						ready = AppendColor(patches, stringsAmbient[mode][i], c)
							&& AppendColor(patches, stringsEnabled[mode][i], c)
							&& AppendColor(patches, stringsHigh[mode][i], c)
							&& AppendColor(patches, stringsDisabled[mode][i], c);
					}
					if (ready && patches.Size()) patches.Commit();
				}
			}
		}
		else {
			restoreAllModes();
		}

		Sleep(16);
	}

	ERMode::customNoteColorH.store(-1, std::memory_order_relaxed);
	restoreAllModes();
}


// Launch the rainbow animation on its own thread if it isn't already running. Non-blocking: returns
// immediately so MainThread command dispatch keeps flowing and the effect can be toggled off again.
void ERMode::DoRainbow() {
	if (!RainbowEnabled && !RainbowNotesEnabled)
		return;

	if (g_rainbowWorkerRunning.exchange(true))
		return; // already animating

	if (g_rainbowWorker.joinable())
		g_rainbowWorker.join(); // reap the previous, already-finished worker before relaunching

	g_rainbowWorker = std::thread(RainbowWorker);
}

// Stop the rainbow worker and wait for it to finish. Called on mod teardown so the thread never
// outlives the DLL. Safe to call when no worker is running.
void ERMode::StopRainbowThread() {
	RainbowEnabled = false;
	RainbowNotesEnabled = false;

	if (g_rainbowWorker.joinable())
		g_rainbowWorker.join();
}


/* IN CASE THIS IS EVER NEEDED */

/// <summary>
/// Do these colors match
/// </summary>
/// <param name="strings"> - List of strings</param>
/// <param name="R"> - Red (Color to look for)</param>
/// <param name="G"> - Green (Color to look for)</param>
/// <param name="B"> - Blue (Color to look for)</param>
/// <returns></returns>
bool IsMatch(std::vector<uintptr_t> strings, int R, int G, int B) {
	if (strings[0] == NULL)
		return false;

	int r = (int)std::round((*(RSColor*)strings[0]).r * 255); // Remember, just casting to int doesn't round up :(
	int g = (int)std::round((*(RSColor*)strings[0]).g * 255);
	int b = (int)std::round((*(RSColor*)strings[0]).b * 255);
	if (R == 63)
		LOG_INFO(std::dec << R << " " << r << " " << (R == r) << " " << G << " " << g << " " << (G == g) << " " << B << " " << b << " " << (B == b) << std::endl);

	if (R == r && G == g && B == b)
		return true;
	return false;
}
