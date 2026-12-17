#include "../stdafx.h"
#include "MultiplayerInputModeMod.hpp"
#include "BothPlayersDisconnectedMod.hpp"

#include "../LnpSiteCheck.hpp"

#include <array>
#include <cstring>
#include <vector>

// Per-player input mode on the Multiplayer Options screen.
//
// Stock behaviour: only player 1 can choose an input mode. Player 2 is forced back onto the Real Tone
// Cable every time the screen is built. The menu asset adds, for each player, an "Input" slider
// (InputModeP1/P2) and an "Available Inputs" button (AvailableInputsP1/P2). This mod:
//   - takes over the two sliders and writes the chosen mode for that player,
//   - stops the player 2 force once the complete row set is present,
//   - opens the stock device picker for either player (it is hard-wired to player 1),
//   - lets cable swap run with the players on different modes, carrying each mode with its hardware.
//
// Every site is checked against the expected bytes for the running build before anything is
// installed; on any mismatch the mod stays out entirely.

using Framework::ModContext;
namespace MPI = MultiplayerInputMode;

namespace {
	// ---- Sites ------------------------------------------------------------------------------------

	enum SiteId : size_t {
		SetMode,              // EAX = player, CL = mode, AL = result, plain RET
		GetMode,              // 2022: EAX = player. L&P: cdecl(player). Result in AL, 4 when unset.
		ForceGate,            // conditional jump over the player 2 force; 0x74 -> 0xEB
		ScreenBuild,          // thiscall(screen, token) -> pointer, RET 4
		IconsTick,            // thiscall(panel) -> int; repaints input icons when its cache byte is stale
		RowActivate,          // thiscall(screen)
		ScreenBack,           // thiscall(screen)
		SwapCables,           // stdcall(screen)
		FindComponent,        // EAX = &name, [esp+4] = screen, RET 4 -> component
		SliderSetValue,       // EDI = slider, [esp+4] = float, [esp+8] = force, RET 8
		SliderRedraw,         // stdcall(slider); fires the slider's change callback
		SwapSharedModeGate,   // "players share a mode" test inside cable swap
		SwapRowSharedModeGate,// same test, gating the cable swap row's input action
		PickerSlotLookup,     // player input id -> device slot helper prologue
		PickerSlotSite,       // device-slot lookup in the picker list build
		PickerFilterPlayer,   // profile index for the picker's mode filter
		PickerMeterSite,      // picker signal meter readout
		PickerCloseSlot,      // picker vtable slot 30 (transition-out finished), thiscall(dialog, uint), RET 4
		PickerAssignId,       // 4-byte player input id the accepted device is assigned to
		PickerReleaseId,      // matching old-slot release scan
		PickerModePlayer,     // player number for the mode write on accept
		ShowDialog,           // EDI = &name, [esp] = out, [esp+4] = params, caller cleans 8
		PickerName,           // the picker dialog's name literal
		PlayerTwoReset,       // no args, AL = whether it acted; caches player 2's mode, then sets it to 0
		SongDisconnectedCall, // CALL rel32 to the "any player disconnected" test, in the song screen's data build
		ConnectServiceRef,    // CMP [service singleton],0 inside that test; the multiplayer test is its slot 0x78
		SiteCount
	};

	struct SiteSpec {
		const char* name;
		uintptr_t septemberVa;
		const char* septemberBytes;
		const LnpSites::Span* lnp;
	};

	// L&P spans live in LnpSites.hpp so the offline verifier covers them.
	const std::array<SiteSpec, SiteCount> kSites = { {
		{ "set mode", 0x00863EF0, "51 56 8B F0 32 C0 57 80 F9 04 73 36", &LnpSites::kMpInputSetMode },
		{ "get mode", 0x00863F40, "55 8B EC 83 EC 0C 8B 15 CC 04 36 01 53 56 57 B3 04", &LnpSites::kMpInputGetMode },
		{ "player 2 force gate", 0x0066FAD9, "74 41 E8", &LnpSites::kMpInputForceGate },
		{ "screen build", 0x0066B970, "55 8B EC 83 E4 F8 83 EC 2C", &LnpSites::kMpInputScreenBuild },
		{ "input icons tick", 0x00764CB0, "55 8B EC 83 E4 F8 56 57 8B F1 E8", &LnpSites::kMpInputIconsTick },
		{ "row activate", 0x0066E940, "55 8B EC 83 E4 F8 83 EC 3C", &LnpSites::kMpInputRowActivate },
		{ "screen back", 0x0066EB20, "55 8B EC 83 E4 F8 83 EC 24", &LnpSites::kMpInputScreenBack },
		{ "cable swap", 0x0066F5E0, "55 8B EC 83 EC 10 53 56 57", &LnpSites::kMpInputSwapCables },
		{ "find component", 0x005C8C40, "55 8B EC 83 EC 08 53 56 8B F0", &LnpSites::kMpInputFindComponent },
		{ "slider set value", 0x005C3FB0, "55 8B EC 83 E4 C0 83 EC 3C", &LnpSites::kMpInputSliderSetValue },
		{ "slider redraw", 0x005C3CD0, "55 8B EC 83 E4 C0 83 EC 34 53 8B 5D 08", &LnpSites::kMpInputSliderRedraw },
		{ "swap shared-mode gate", 0x0066F5F0, "0F 84 8C 02 00 00", &LnpSites::kMpInputSwapGate },
		{ "swap row shared-mode gate", 0x0066B4A0, "74 2E 8B 47 04", &LnpSites::kMpInputSwapRowGate },
		{ "picker slot lookup", 0x007C35E0, "83 F9 05 74 11 33 C0 39 0C 85", &LnpSites::kMpInputPickerSlotLookup },
		{ "picker slot site", 0x0062137D, "0F 85 74 00 00 00 33 C9", &LnpSites::kMpInputPickerSlotSite },
		{ "picker filter player", 0x0062174B, "33 C0 8D 7C 24 60 C6 44 24 44 04", &LnpSites::kMpInputPickerFilterPlayer },
		{ "picker meter", 0x00621D6E, "33 C9 E8 8B 7B EC FF D9 7C 24 44 0F B7 44 24 44", &LnpSites::kMpInputPickerMeter },
		{ "picker close slot", 0x011B2E80 + 30 * 4, "F0 85 6A 00", &LnpSites::kMpInputPickerCloseSlot },
		{ "picker assign id", 0x00620E7A, "00 00 00 00 83 F8 FF", &LnpSites::kMpInputPickerAssignId },
		{ "picker release id", 0x00620E67, "00 74 09 40 83 F8 0A", &LnpSites::kMpInputPickerReleaseId },
		{ "picker mode player", 0x00620410, "00 C6 86 20 03 00 00", &LnpSites::kMpInputPickerModePlayer },
		{ "show dialog", 0x005CD890, "55 8B EC A1 2C F6 35 01 53 8B 5D 08", &LnpSites::kMpInputShowDialog },
		{ "picker name", 0x011B0D54, "41 76 61 69 6C 61 62 6C 65 49 6E 70 75 74 73 00", &LnpSites::kMpInputPickerName },
		{ "player 2 reset", 0x0066FA80, "55 8B EC 83 EC 0C 8B 15 CC 04 36 01 53 56 57 B8 01 00 00 00", &LnpSites::kMpInputPlayerTwoReset },
		{ "song screen disconnected test", 0x00642079, "E8 42 20 22 00 88 44 24 47", &LnpSites::kMpInputSongDisconnectedCall },
		{ "connect service", 0x0086411A, "83 3D 90 4E 37 01 00", &LnpSites::kMpInputConnectServiceRef },
	} };

	// Compared against a menu component's type chain to recognise a slider. Data, so no byte check;
	// a wrong value only means no slider is recognised and the mod stays inert.
	constexpr uintptr_t kSliderTypeSeptember = 0x012EFFE4;
	constexpr uint32_t kSliderTypeLnpRva = 0x00EF0FE4;

	std::array<uintptr_t, SiteCount> g_at{};
	uintptr_t g_sliderType = 0;
	bool g_lnp = false;
	bool g_resolved = false;
	bool g_sharedReset = false;

	bool ResolveSites() {
		g_lnp = GameVersion::IsLearnAndPlay();
		if (!g_lnp && !GameVersion::IsSeptember2022()) {
			LOG_INFO("(MP INPUT) Not installed: unsupported game build" << std::endl);
			return false;
		}

		for (size_t i = 0; i < SiteCount; ++i) {
			const SiteSpec& spec = kSites[i];
			bool ok = false;
			if (g_lnp) {
				g_at[i] = LnpSites::At(*spec.lnp);
				ok = LnpSites::Matches(*spec.lnp);
			} else {
				g_at[i] = spec.septemberVa;
				// On September the five-byte reset hook covers the force branch.
				// Learn & Play keeps the native branch and uses the normal patch below.
				if (i == ForceGate && BothPlayersDisconnected::OwnsPlayerTwoReset()) {
					g_sharedReset = true;
					continue;
				}
				std::vector<unsigned char> expected;
				ok = LnpSites::Expand(spec.septemberBytes, 0, expected) && MemUtil::MatchesBytes(g_at[i], expected);
			}
			if (!ok) {
				LOG_WARNING("(MP INPUT) Not installed: \"" << spec.name << "\" bytes did not match at 0x"
					<< std::hex << g_at[i] << std::dec << std::endl);
				return false;
			}
		}

		g_sliderType = g_lnp ? LnpSites::At(kSliderTypeLnpRva) : kSliderTypeSeptember;
		return true;
	}

	// ---- Byte patches ------------------------------------------------------------------------------

	// One patch site. Captures what was really there before the first write, so a restore can never
	// invent bytes.
	struct PatchSite {
		std::vector<unsigned char> original;
		bool applied = false;

		bool Apply(uintptr_t address, const std::vector<unsigned char>& bytes) {
			if (!address || bytes.empty())
				return false;
			if (applied)
				return true;
			if (original.size() != bytes.size()) {
				original.resize(bytes.size());
				std::memcpy(original.data(), reinterpret_cast<const void*>(address), bytes.size());
			}
			if (!MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), bytes.data(), bytes.size()))
				return false;
			applied = true;
			return true;
		}

		bool Restore(uintptr_t address) {
			if (!applied)
				return true;
			if (!MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), original.data(), original.size()))
				return false;
			applied = false;
			return true;
		}
	};

	struct PatchRequest {
		PatchSite* site;
		uintptr_t address;
		std::vector<unsigned char> bytes;
	};

	// All or nothing: a failure rolls back what this call already applied.
	bool ApplyGroup(std::vector<PatchRequest>& group) {
		for (size_t i = 0; i < group.size(); ++i) {
			if (!group[i].site->Apply(group[i].address, group[i].bytes)) {
				for (size_t undo = 0; undo < i; ++undo)
					group[undo].site->Restore(group[undo].address);
				return false;
			}
		}
		return true;
	}

	bool RestoreGroup(std::vector<PatchRequest>& group) {
		bool all = true;
		for (auto& request : group)
			all = request.site->Restore(request.address) && all;
		return all;
	}

	std::vector<unsigned char> Bytes(const char* text) {
		std::vector<unsigned char> out;
		LnpSites::Expand(text, 0, out);
		return out;
	}

	PatchSite g_forceGate;
	PatchSite g_swapGate;
	PatchSite g_swapRowGate;
	PatchSite g_pickerAssign;
	PatchSite g_pickerRelease;
	PatchSite g_pickerMode;
	PatchSite g_pickerLookup;
	PatchSite g_pickerSlot;
	PatchSite g_pickerFilter;
	PatchSite g_pickerMeter;

	bool g_forceSuppressed = false;
	bool g_swapUnrestricted = false;
	bool g_pickerRetargeted = false;

	std::vector<PatchRequest> SwapGateGroup() {
		// The two builds compiled the shared-mode test differently: 2022 skips with a JZ (removed),
		// L&P compares BL,AL (made BL,BL so the test always passes). Only the "same mode" half is
		// patched; the "mode is set" test stays, because past it the game uses a profile pointer that
		// an unset mode means is null.
		return {
			{ &g_swapGate, g_at[SwapSharedModeGate], Bytes(g_lnp ? "3A DB" : "90 90 90 90 90 90") },
			{ &g_swapRowGate, g_at[SwapRowSharedModeGate], Bytes(g_lnp ? "3A DB" : "90 90") },
		};
	}

	std::vector<PatchRequest> PickerGroup() {
		return {
			// Accept path. The assign and release ids are player INPUT ids (player 2 = 2); the mode
			// write takes a player NUMBER (player 2 = 1).
			{ &g_pickerAssign, g_at[PickerAssignId], Bytes("02 00 00 00") },
			{ &g_pickerRelease, g_at[PickerReleaseId], Bytes("02") },
			{ &g_pickerMode, g_at[PickerModePlayer], Bytes("01") },
			// List build, or the picker would list player 1's devices while assigning to player 2.
			// MOV ECX,2 over the helper's prologue; it has exactly two callers, both in the list build.
			{ &g_pickerLookup, g_at[PickerSlotLookup], Bytes("B9 02 00 00 00") },
			// Shorten the JNZ to rel8 (same target) to free room for XOR ECX,ECX + INC + INC.
			{ &g_pickerSlot, g_at[PickerSlotSite], Bytes("75 78 90 90 33 C9 41 41") },
			// 2022 rewrites an 11-byte window to fit an INC (the store is re-addressed via EDI);
			// L&P is a plain PUSH 0 -> PUSH 1.
			{ &g_pickerFilter, g_at[PickerFilterPlayer],
				Bytes(g_lnp ? "6A 01" : "33 C0 40 8D 7C 24 60 C6 47 E4 04") },
			// XOR ECX,ECX -> PUSH 2 / POP ECX; the CALL moves one byte, so its rel32 drops by one,
			// and MOVZX EAX,word -> MOV EAX,dword gives that byte back.
			{ &g_pickerMeter, g_at[PickerMeterSite],
				Bytes(g_lnp ? "6A 02 59 E8 DF 7A EC FF D9 7C 24 5C 8B 44 24 5C"
					: "6A 02 59 E8 8A 7B EC FF D9 7C 24 44 8B 44 24 44") },
		};
	}

	void SetForceSuppressed(bool suppressed) {
		if (g_forceSuppressed == suppressed)
			return;
		bool ok = true;
		if (g_sharedReset) {
			ok = BothPlayersDisconnected::OwnsPlayerTwoReset();
			if (ok)
				BothPlayersDisconnected::SuppressPlayerTwoReset(suppressed);
		} else {
			ok = suppressed ? g_forceGate.Apply(g_at[ForceGate], Bytes("EB")) : g_forceGate.Restore(g_at[ForceGate]);
		}
		if (ok) {
			g_forceSuppressed = suppressed;
			LOG_INFO("(MP INPUT) Player 2 cable force " << (suppressed ? "suppressed" : "restored") << std::endl);
		} else {
			LOG_ERROR("(MP INPUT) Could not " << (suppressed ? "suppress" : "restore") << " the player 2 cable force" << std::endl);
		}
	}

	void SetSwapUnrestricted(bool unrestricted) {
		if (g_swapUnrestricted == unrestricted)
			return;
		auto group = SwapGateGroup();
		if (unrestricted ? ApplyGroup(group) : RestoreGroup(group)) {
			g_swapUnrestricted = unrestricted;
			LOG_INFO("(MP INPUT) Cable swap mixed-mode restriction " << (unrestricted ? "lifted" : "restored") << std::endl);
		} else {
			LOG_ERROR("(MP INPUT) Could not change the cable swap restriction" << std::endl);
		}
	}

	void RestorePicker() {
		if (!g_pickerRetargeted)
			return;
		// The slot helper is shared; leaving it patched would make later device lookups resolve player 2.
		auto group = PickerGroup();
		if (!RestoreGroup(group))
			LOG_ERROR("(MP INPUT) Device picker targeting not fully restored" << std::endl);
		g_pickerRetargeted = false;
	}

	// ---- Game calls --------------------------------------------------------------------------------

	unsigned char GetPlayerMode(unsigned int player) {
		const uintptr_t target = g_at[GetMode];
		unsigned char result = MPI::Unset;
		if (g_lnp) {
			__asm {
				push player
				call target
				add esp, 4
				mov result, al
			}
		} else {
			__asm {
				mov eax, player
				call target
				mov result, al
			}
		}
		return result;
	}

	bool SetPlayerMode(unsigned int player, unsigned char mode) {
		if (mode >= MPI::Unset)
			return false;
		const uintptr_t target = g_at[SetMode];
		unsigned char result = 0;
		__asm {
			mov eax, player
			mov cl, mode
			call target
			mov result, al
		}
		return result != 0;
	}

	// The game's own multiplayer-entry step for player 2: stores player 2's mode (put back by the game
	// when the screen is left) and sets player 2 to 0. Does nothing when player 2 is already on 0.
	// Its gate is our force gate, so it is run with that gate restored.
	void RunPlayerTwoReset() {
		using ResetFn = bool(__cdecl*)();
		reinterpret_cast<ResetFn>(g_at[PlayerTwoReset])();
	}

	// The game's own multiplayer test, as the "any player disconnected" test uses it.
	bool IsMultiplayerSession() {
		void* const* singleton = *reinterpret_cast<void* const* const*>(g_at[ConnectServiceRef] + 2);
		void* service = singleton ? *singleton : nullptr;
		if (!service)
			return false;
		using TestFn = bool(__thiscall*)(void* self, int which);
		const auto test = reinterpret_cast<TestFn>((*reinterpret_cast<void***>(service))[0x78 / 4]);
		return test(service, 1);
	}

	// The engine's 0x18-byte string: 16-byte inline buffer (or heap pointer), finish, end of storage.
	// Inline exactly when end of storage == object + 0x10. Only used for names that fit inline, so
	// these never allocate and need no destructor.
	struct EngineName {
		char storage[0x18]{};

		explicit EngineName(const char* text) {
			const size_t length = std::strlen(text);
			if (length > 15)
				return;
			std::memcpy(storage, text, length);
			*reinterpret_cast<char**>(storage + 0x10) = storage + length;
			*reinterpret_cast<char**>(storage + 0x14) = storage + 0x10;
		}
	};

	const char* EngineNameText(const void* name) {
		const char* object = static_cast<const char*>(name);
		if (!object)
			return nullptr;
		const bool inlineBuffer = *reinterpret_cast<const char* const*>(object + 0x14) == object + 0x10;
		return inlineBuffer ? object : *reinterpret_cast<const char* const*>(object);
	}

	bool ContainsNoCase(const char* haystack, const char* needle) {
		if (!haystack || !needle)
			return false;
		const size_t length = std::strlen(needle);
		for (const char* at = haystack; *at; ++at)
			if (_strnicmp(at, needle, length) == 0)
				return true;
		return false;
	}

	void* FindComponentByName(void* screen, const void* name) {
		const uintptr_t target = g_at[FindComponent];
		void* result = nullptr;
		__asm {
			push screen
			mov eax, name
			call target
			mov result, eax
		}
		return result;
	}

	bool IsSlider(void* component) {
		if (!component)
			return false;
		// Virtual slot 2 returns the component's type record; walk its base chain.
		void* record = nullptr;
		__asm {
			mov ecx, component
			mov eax, [ecx]
			mov edx, [eax + 8]
			call edx
			mov record, eax
		}
		for (int depth = 0; record && depth < 16; ++depth) {
			if (reinterpret_cast<uintptr_t>(record) == g_sliderType)
				return true;
			record = *reinterpret_cast<void**>(static_cast<char*>(record) + 4);
		}
		return false;
	}

	// Slider layout.
	constexpr unsigned int kSliderValue = 0x88;     // float
	constexpr unsigned int kSliderCallback = 0xB8;  // cdecl(slider, userData)
	constexpr unsigned int kSliderUserData = 0xBC;

	// Screen layout.
	constexpr unsigned int kScreenFocusedRow = 0x1FC;  // engine string: id of the row just activated
	constexpr unsigned int kScreenRowsBegin = 0x220;   // vector of engine strings: row ids
	constexpr unsigned int kScreenRowsEnd = 0x224;
	constexpr unsigned int kEngineStringSize = 0x18;

	// Input icon panel: its tick repaints only while this cached byte differs from the live input.
	constexpr unsigned int kIconsCachedInput = 0x1E0;
	constexpr unsigned int kIconsState = 0x10C;
	constexpr unsigned int kIconsStateIdle = 0x12;
	constexpr unsigned int kIconsStateChanged = 0xF;

	using SliderCallback = void(__cdecl*)(void* slider, void* userData);

	void* g_slider[2]{};
	SliderCallback g_stockCallback[2]{};
	void* g_stockUserData[2]{};
	unsigned char g_lastMode[2] = { MPI::Unset, MPI::Unset };
	bool g_suppressWrite = false;
	bool g_rowsPresent = false;
	// True until the screen is first claimed, and again after each exit through its back action.
	bool g_freshVisit = true;
	// False after OnDisabled: every hook falls straight through to stock.
	bool g_active = false;
	volatile bool g_iconsStale = false;

	void SetSliderValue(void* slider, int value) {
		const uintptr_t setValue = g_at[SliderSetValue];
		const uintptr_t redraw = g_at[SliderRedraw];
		const float asFloat = static_cast<float>(value);

		// The redraw fires the slider callback (ours). It must still run - chaining to the stock
		// callback is what relabels the row - but must not turn our own move into a mode write.
		const bool was = g_suppressWrite;
		g_suppressWrite = true;
		__asm {
			push 1
			push asFloat
			mov edi, slider
			call setValue
		}
		__asm {
			push slider
			call redraw
		}
		g_suppressWrite = was;
	}

	// Only the input icons describe the input mode, and they belong to the icon panel. The screen's
	// own per-player refresh must not be re-run here: it moves every stock slider in that half, whose
	// callbacks rewrite the player's guitar options (including the shared route) and flag the guitar
	// for a rebuild on the next confirm press - a rebuild stock never makes at this point.
	void MarkInputChanged() {
		g_iconsStale = true;
	}

	void __cdecl OnModeSliderChanged(void* slider, void* userData) {
		if (!slider)
			return;
		const unsigned int player = static_cast<unsigned int>(reinterpret_cast<uintptr_t>(userData));
		if (player > 1)
			return;
		const int value = static_cast<int>(*reinterpret_cast<float*>(static_cast<char*>(slider) + kSliderValue));

		// The stock handler turns the value into the row's label; it ignores rows with no profile field.
		if (g_stockCallback[player])
			g_stockCallback[player](slider, g_stockUserData[player]);

		if (g_suppressWrite || value < MPI::RealToneCable || value > MPI::DirectConnect)
			return;
		// The screen re-drives its sliders with the value they already hold; those are not changes.
		if (g_lastMode[player] == static_cast<unsigned char>(value))
			return;

		const bool written = SetPlayerMode(player, static_cast<unsigned char>(value));
		g_lastMode[player] = static_cast<unsigned char>(value);
		MarkInputChanged();
		LOG_INFO("(MP INPUT) P" << (player + 1) << " input mode -> " << value << (written ? "" : " (rejected)") << std::endl);
	}

	void SyncSlidersToModes() {
		for (unsigned int player = 0; player < 2; ++player) {
			if (g_slider[player]) {
				unsigned char mode = GetPlayerMode(player);
				if (mode > MPI::DirectConnect)
					mode = MPI::RealToneCable;
				SetSliderValue(g_slider[player], mode);
				g_lastMode[player] = mode;
			}
			MarkInputChanged();
		}
	}

	void ForgetScreen() {
		for (int i = 0; i < 2; ++i) {
			g_slider[i] = nullptr;
			g_stockCallback[i] = nullptr;
			g_stockUserData[i] = nullptr;
			g_lastMode[i] = MPI::Unset;
		}
	}

	bool HookPickerClose();
	bool g_pickerCloseHooked = false;

	// Find the asset's rows, take over the two sliders, seed them from the stored modes, and only
	// with the complete set present change any game behaviour.
	void ClaimRows(void* screen) {
		ForgetScreen();
		if (!screen)
			return;

		const char* rows = *reinterpret_cast<const char**>(static_cast<char*>(screen) + kScreenRowsBegin);
		const char* rowsEnd = *reinterpret_cast<const char**>(static_cast<char*>(screen) + kScreenRowsEnd);
		if (!rows || rowsEnd <= rows)
			return;

		bool pickerRow[2]{};
		for (const char* row = rows; row < rowsEnd; row += kEngineStringSize) {
			const char* name = EngineNameText(row);
			if (!name)
				continue;
			if (ContainsNoCase(name, "AvailableInputsP1")) { pickerRow[0] = true; continue; }
			if (ContainsNoCase(name, "AvailableInputsP2")) { pickerRow[1] = true; continue; }

			unsigned int player;
			if (ContainsNoCase(name, "InputModeP1"))
				player = MPI::PlayerOne;
			else if (ContainsNoCase(name, "InputModeP2"))
				player = MPI::PlayerTwo;
			else
				continue;

			// The screen's own string object: these ids are too long for an inline name.
			void* component = FindComponentByName(screen, row);
			if (!IsSlider(component))
				continue;

			g_slider[player] = component;
			char* base = static_cast<char*>(component);
			g_stockCallback[player] = *reinterpret_cast<SliderCallback*>(base + kSliderCallback);
			g_stockUserData[player] = *reinterpret_cast<void**>(base + kSliderUserData);
			*reinterpret_cast<uintptr_t*>(base + kSliderCallback) = reinterpret_cast<uintptr_t>(&OnModeSliderChanged);
			*reinterpret_cast<uintptr_t*>(base + kSliderUserData) = player;

			unsigned char mode = GetPlayerMode(player);
			if (mode > MPI::DirectConnect)
				mode = MPI::RealToneCable; // what the game falls back to; shown, not written
			SetSliderValue(component, mode);
			g_lastMode[player] = mode;
		}

		const bool complete = g_slider[0] && g_slider[1] && pickerRow[0] && pickerRow[1];
		if (!complete) {
			// Half a set would suppress player 2's force - also its only initialiser - with no slider
			// to give player 2 a mode, stranding it on unset where no device is eligible.
			if (g_slider[0] || g_slider[1] || pickerRow[0] || pickerRow[1])
				LOG_ERROR("(MP INPUT) Incomplete row set (sliders " << (g_slider[0] != nullptr) << "/" << (g_slider[1] != nullptr)
					<< ", buttons " << pickerRow[0] << "/" << pickerRow[1] << "); staying inert" << std::endl);
			// Give back any slider we took so the stock callback still owns it.
			for (int i = 0; i < 2; ++i) {
				if (g_slider[i]) {
					char* base = static_cast<char*>(g_slider[i]);
					*reinterpret_cast<uintptr_t*>(base + kSliderCallback) = reinterpret_cast<uintptr_t>(g_stockCallback[i]);
					*reinterpret_cast<void**>(base + kSliderUserData) = g_stockUserData[i];
				}
			}
			ForgetScreen();
			return;
		}

		if (!g_rowsPresent) {
			g_rowsPresent = true;
			LOG_INFO("(MP INPUT) Multiplayer input rows found; per-player input mode enabled" << std::endl);
		}

		// A new visit starts player 2 on 0, exactly as stock: player 2's profile otherwise keeps its own
		// single-player mode, which the game restores into it on every exit and may be disconnected.
		// Whether stock already ran the reset this visit depends on the gate's state at the time, so
		// run it here; it is a no-op when player 2 is already on 0. Rebuilds within a visit (returning
		// from a song) keep the player's choice.
		if (g_freshVisit) {
			g_freshVisit = false;
			SetForceSuppressed(false);
			if (!g_forceSuppressed) {
				RunPlayerTwoReset();
				unsigned char mode = GetPlayerMode(MPI::PlayerTwo);
				if (mode > MPI::DirectConnect)
					mode = MPI::RealToneCable;
				SetSliderValue(g_slider[MPI::PlayerTwo], mode);
				g_lastMode[MPI::PlayerTwo] = mode;
				MarkInputChanged();
			}
		}
		SetForceSuppressed(true);
		SetSwapUnrestricted(true);
		if (!g_pickerCloseHooked) {
			g_pickerCloseHooked = HookPickerClose();
			if (!g_pickerCloseHooked)
				LOG_WARNING("(MP INPUT) Device picker close hook failed; player 2 targeting is dropped on leaving the screen instead" << std::endl);
		}
	}

	void ShowPicker() {
		const uintptr_t show = g_at[ShowDialog];
		EngineName name(reinterpret_cast<const char*>(g_at[PickerName])); // 15 chars: inline
		const void* namePtr = name.storage;
		void* listener = nullptr;
		void** outSlot = &listener;
		__asm {
			push 0
			push outSlot
			mov edi, namePtr
			call show
			add esp, 8
		}
		// The listener comes back with a reference we own; the dialog manager holds its own.
		if (listener) {
			auto* refs = reinterpret_cast<volatile LONG*>(static_cast<char*>(listener) + 4);
			if (InterlockedDecrement(refs) == 0) {
				using Destroy = void(__thiscall*)(void*);
				reinterpret_cast<Destroy>((*reinterpret_cast<void***>(listener))[1])(listener);
			}
		}
	}

	void OpenPicker(unsigned int player) {
		RestorePicker();
		if (player == MPI::PlayerTwo) {
			auto group = PickerGroup();
			// All seven or none: a half-retargeted picker lists one player's devices and assigns the
			// choice to the other.
			if (!ApplyGroup(group)) {
				LOG_ERROR("(MP INPUT) Could not retarget the device picker to player 2" << std::endl);
				return;
			}
			g_pickerRetargeted = true;
		}
		ShowPicker();
	}

	// ---- Hooks -------------------------------------------------------------------------------------
	// Every hook hands back what the original returned: several of these return values in EAX that
	// their callers use, even where they look like void.

	using ScreenBuildFn = void* (__thiscall*)(void* screen, void* token);
	using ScreenFn = uintptr_t(__thiscall*)(void* screen);
	using SwapFn = uintptr_t(__stdcall*)(void* screen);
	using CloseFn = uintptr_t(__thiscall*)(void* dialog, unsigned int reason);

	ScreenBuildFn g_origBuild = nullptr;
	ScreenFn g_origActivate = nullptr;
	ScreenFn g_origBack = nullptr;
	ScreenFn g_origIconsTick = nullptr;
	SwapFn g_origSwap = nullptr;
	CloseFn g_origClose = nullptr;

	void* __fastcall ScreenBuildHook(void* screen, void*, void* token) {
		void* result = g_origBuild(screen, token);
		if (!g_active)
			return result;
		RestorePicker();
		ClaimRows(screen);
		return result;
	}

	uintptr_t __fastcall RowActivateHook(void* screen, void*) {
		if (g_active && screen && g_slider[0] && g_slider[1]) {
			const char* row = EngineNameText(static_cast<char*>(screen) + kScreenFocusedRow);
			if (ContainsNoCase(row, "AvailableInputsP1")) { OpenPicker(MPI::PlayerOne); return 0; }
			if (ContainsNoCase(row, "AvailableInputsP2")) { OpenPicker(MPI::PlayerTwo); return 0; }
		}
		return g_origActivate(screen);
	}

	uintptr_t __fastcall ScreenBackHook(void* screen, void*) {
		RestorePicker();
		ForgetScreen();
		// The force and swap gates stay: they belong to the asset being installed, not to this screen
		// being open. The next visit runs the player 2 reset itself (see ClaimRows).
		const uintptr_t result = g_origBack(screen);
		g_freshVisit = true;
		return result;
	}

	// The song screen shows a "disconnected mode" note when any player is disconnected. Its
	// multiplayer layout has no room for it and draws it over the arrangement headers, and stock
	// never lets a multiplayer player be disconnected; with per-player modes one can be, so the note
	// is left out in multiplayer. Single player is untouched.
	using DisconnectedTestFn = bool(__cdecl*)();
	DisconnectedTestFn g_origDisconnectedTest = nullptr;
	PatchSite g_songDisconnectedCall;

	bool __cdecl SongScreenDisconnectedTest() {
		if (g_active && IsMultiplayerSession())
			return false;
		return g_origDisconnectedTest();
	}

	bool HookSongDisconnectedTest() {
		const uintptr_t site = g_at[SongDisconnectedCall];
		const int32_t originalRel = *reinterpret_cast<const int32_t*>(site + 1);
		g_origDisconnectedTest = reinterpret_cast<DisconnectedTestFn>(site + 5 + originalRel);
		const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&SongScreenDisconnectedTest) - (site + 5));
		std::vector<unsigned char> call(5);
		call[0] = 0xE8;
		std::memcpy(&call[1], &rel, sizeof(rel));
		return g_songDisconnectedCall.Apply(site, call);
	}

	// Runs every frame the icon panel ticks: keep it free on the ordinary path. The panel pointer is
	// the one the game is passing right now and is never stored.
	//
	// Nothing in the game ever rewrites the panel's cached input byte after construction, so the
	// mismatch we create must last for exactly this one call: left in place, the panel repaints every
	// time it goes idle, which flickers the whole input legend.
	uintptr_t __fastcall IconsTickHook(void* panel, void*) {
		if (!g_iconsStale || !panel)
			return g_origIconsTick(panel);

		auto* base = static_cast<unsigned char*>(panel);
		auto* state = reinterpret_cast<unsigned int*>(base + kIconsState);
		// The repaint only happens when the panel is idle; poking at any other time does nothing.
		if (*state != kIconsStateIdle)
			return g_origIconsTick(panel);

		unsigned char& cached = base[kIconsCachedInput];
		const unsigned char saved = cached;
		cached = static_cast<unsigned char>(~saved); // differs from whatever it compares against
		const uintptr_t result = g_origIconsTick(panel);
		cached = saved;
		// The repaint marks the panel changed; if something else left it non-idle first, try next tick.
		if (*state == kIconsStateChanged)
			g_iconsStale = false;
		return result;
	}

	uintptr_t __stdcall SwapCablesHook(void* screen) {
		const uintptr_t result = g_origSwap(screen);
		if (!g_active || !g_rowsPresent)
			return result;
		// The devices swapped; the modes have to travel with them.
		const unsigned char one = GetPlayerMode(MPI::PlayerOne);
		const unsigned char two = GetPlayerMode(MPI::PlayerTwo);
		if (one <= MPI::DirectConnect && two <= MPI::DirectConnect && one != two) {
			SetPlayerMode(MPI::PlayerOne, two);
			SetPlayerMode(MPI::PlayerTwo, one);
		}
		SyncSlidersToModes();
		return result;
	}

	uintptr_t __fastcall PickerCloseHook(void* dialog, void*, unsigned int reason) {
		RestorePicker();
		return g_origClose(dialog, reason);
	}

	bool HookPickerClose() {
		auto* slot = reinterpret_cast<uintptr_t*>(g_at[PickerCloseSlot]);
		g_origClose = reinterpret_cast<CloseFn>(*slot);
		const uintptr_t replacement = reinterpret_cast<uintptr_t>(&PickerCloseHook);
		if (!MemUtil::PatchAdr(reinterpret_cast<LPVOID>(slot), &replacement, sizeof(replacement))) {
			g_origClose = nullptr;
			return false;
		}
		return true;
	}

	void UnhookPickerClose() {
		if (!g_pickerCloseHooked || !g_origClose)
			return;
		const uintptr_t original = reinterpret_cast<uintptr_t>(g_origClose);
		if (MemUtil::PatchAdr(reinterpret_cast<LPVOID>(g_at[PickerCloseSlot]), &original, sizeof(original)))
			g_pickerCloseHooked = false;
	}

	template <typename Fn>
	bool Hook(SiteId site, void* hook, Fn& original) {
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		uintptr_t trampoline = 0;
		// Six bytes: every hooked prologue starts PUSH EBP / MOV EBP,ESP / AND-or-SUB ESP,imm8, with no
		// relative operands.
		MemUtil::TrampHook(reinterpret_cast<PBYTE>(g_at[site]), static_cast<PBYTE>(hook), 6, &result, &trampoline);
		if (result != MemUtil::PatchResult::Installed) {
			LOG_ERROR("(MP INPUT) Hook failed: " << kSites[site].name << std::endl);
			return false;
		}
		original = reinterpret_cast<Fn>(trampoline);
		return true;
	}

	bool g_hooked = false;
}

void MultiplayerInputModeMod::OnEnabled(ModContext&) {
	if (g_hooked) {
		g_active = true;
		if (!HookSongDisconnectedTest())
			LOG_WARNING("(MP INPUT) Song screen disconnected note not suppressed in multiplayer" << std::endl);
		return;
	}
	if (!g_resolved) {
		if (!ResolveSites())
			return;
		g_resolved = true;
	}

	// The build hook is the one that matters: without it nothing else can ever act, so it goes
	// first and a failure there leaves the game untouched.
	if (!Hook(ScreenBuild, reinterpret_cast<void*>(&ScreenBuildHook), g_origBuild))
		return;
	Hook(RowActivate, reinterpret_cast<void*>(&RowActivateHook), g_origActivate);
	Hook(ScreenBack, reinterpret_cast<void*>(&ScreenBackHook), g_origBack);
	Hook(IconsTick, reinterpret_cast<void*>(&IconsTickHook), g_origIconsTick);
	Hook(SwapCables, reinterpret_cast<void*>(&SwapCablesHook), g_origSwap);
	if (!HookSongDisconnectedTest())
		LOG_WARNING("(MP INPUT) Song screen disconnected note not suppressed in multiplayer" << std::endl);
	g_hooked = true;
	g_active = true;
	LOG_INFO("(MP INPUT) Installed on " << (g_lnp ? "Learn & Play" : "Sept 2022") << std::endl);
}

void MultiplayerInputModeMod::OnDisabled(ModContext&) {
	// Trampolines stay in place and fall through to stock; every byte patch and the vtable slot go
	// back. Called at shutdown, so leave the game exactly as found.
	g_active = false;
	ForgetScreen();
	RestorePicker();
	SetSwapUnrestricted(false);
	SetForceSuppressed(false);
	UnhookPickerClose();
	if (!g_songDisconnectedCall.Restore(g_at[SongDisconnectedCall]))
		LOG_ERROR("(MP INPUT) Could not restore the song screen disconnected test" << std::endl);
}

static Framework::ModRegistrar<MultiplayerInputModeMod> _multiplayerInputModeReg;
