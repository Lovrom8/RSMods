#include "../stdafx.h"
#include "UplayLoginMod.hpp"
#include "EnumerationDrain.hpp"
#include "InputGainMod.hpp"
#include "../GameState.hpp"
#include "../SettingEdits.hpp"
#include "../LnpSiteCheck.hpp"
#include <atomic>

using Framework::Enum;
using Framework::SettingDefs;
namespace Setting = Settings::Setting;

using MemUtil::TryRead;

namespace {
	// Login dialog slots: +0x18 Tick, +0x110 cancel; cancel pops the dialog stage.
	uintptr_t dialogVtable = 0x011C2F00;
	uintptr_t dialogTickSlot = dialogVtable + 0x18;
	uintptr_t dialogTick = 0x0074D250;
	uintptr_t dialogCancelSlot = dialogVtable + 0x110;
	uintptr_t dialogCancel = 0x006A9080;
	uintptr_t transitionBeginSlot = dialogVtable + 0x6C;
	uintptr_t transitionBegin = 0x006A85B0;
	constexpr unsigned char transitionBeginBytes[] = {
		0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x8D, 0x45,
		0xF8, 0x50, 0x81, 0xC1, 0xC0, 0x02, 0x00, 0x00
	};

	// Input-ready state is 0x12; action 3 awaits confirmation, listener +0x23 records cancellation.
	constexpr uintptr_t off_inputEnabled = 0x0C;
	constexpr uintptr_t off_state = 0x10C;
	constexpr int stateInputReady = 0x12;
	constexpr uintptr_t off_pendingAction = 0x2FC;
	constexpr int actionSkipConfirm = 3;
	constexpr uintptr_t off_confirmListener = 0x318;
	constexpr uintptr_t off_listenerCancelReceived = 0x23;

	// Native skip cancels the dialog, then invokes profile-service slot +0x64 with (0, 0).
	// Connect service in ECX; plain ret.
	uintptr_t connectSingleton = 0;
	uintptr_t connectVtable = 0;
	uintptr_t connectSkip = 0x008B8E10;
	constexpr unsigned char connectSkipBytes[] = { 0x8B, 0x01, 0x8B, 0x90, 0x00, 0x02, 0x00, 0x00, 0xFF, 0xD2 };

	constexpr const char* settingAsk = "ask";
	constexpr const char* settingSkip = "skip";

	using TickFn = int(__thiscall*)(void* dialog);
	using CancelFn = void(__thiscall*)(void* dialog);
	using SkipFn = void(__thiscall*)(void* connect);
	using TransitionBeginFn = void(__thiscall*)(void* dialog, void* args);
	uintptr_t transitionBeginTrampoline = 0;

	// Re-arm once the dialog transitions in for a new sign-in pass.
	bool skipped = false;
	std::atomic<bool> skippedThisSession{ false };
	uintptr_t downloadLatestMetadata = 0x008C4AB0;
	constexpr unsigned char downloadEntryBytes[] = { 0x51, 0x83, 0x7E, 0x04, 0x03 };
	uintptr_t downloadNoop = 0x008C4B0C;
	constexpr unsigned char downloadNoopBytes[] = { 0xC6, 0x44, 0x37, 0x0A, 0x01, 0x59, 0xC3 };
	uintptr_t downloadTrampoline = 0;
	uintptr_t downloadNoopJump = downloadNoop;

	bool __cdecl SkipMetadataForSession() {
		if (!skippedThisSession.load(std::memory_order_acquire)) {
			return false;
		}
		return true;
	}

	// Metadata entry ABI: coordinator ESI, index EDI, no stack arguments.
	// The no-download branch completes the index and restores ECX.
	__declspec(naked) void DownloadLatestMetadataHook() {
		__asm {
			push ecx
			call SkipMetadataForSession
			test al, al
			jnz noDownload
			pop ecx
			jmp dword ptr [downloadTrampoline]
		noDownload:
			jmp dword ptr [downloadNoopJump]
		}
	}

	bool SkipUplay() {
		return Settings::ReturnSettingValue(Setting::UplayLogin) != settingAsk;
	}

	// Override only RendezVous.SkipLogin when skipping; other bool queries remain native.
	// Getter ABI: (const string* key, bool default), ret 8.
	uintptr_t configBoolSlot = 0;
	uintptr_t configBool = 0;
	constexpr char skipLoginKey[] = "RendezVous.SkipLogin";
	using ConfigBoolFn = bool(__thiscall*)(void* gameInterface, const void* key, bool fallback);

	// STLport string: data +0, end +0x10, storage end +0x14; inline storage ends at +0x10.
	bool KeyIs(const void* key, const char* expected, size_t length) {
		const uintptr_t self = reinterpret_cast<uintptr_t>(key);
		uintptr_t heap = 0, finish = 0, storageEnd = 0;
		if (!TryRead(self, heap) || !TryRead(self + 0x10, finish) || !TryRead(self + 0x14, storageEnd))
			return false;
		const uintptr_t start = storageEnd == self + 0x10 ? self : heap;
		if (finish < start || finish - start != length || MemUtil::IsBadReadPtr(reinterpret_cast<void*>(start)))
			return false;
		return memcmp(reinterpret_cast<const void*>(start), expected, length) == 0;
	}

	bool __fastcall ConfigBoolHook(void* gameInterface, void*, const void* key, bool fallback) {
		if (KeyIs(key, skipLoginKey, sizeof(skipLoginKey) - 1)) {
			const bool skip = SkipUplay();
			if (!skip) {
				const bool nativeSkip = reinterpret_cast<ConfigBoolFn>(configBool)(gameInterface, key, fallback);
				skippedThisSession.store(nativeSkip, std::memory_order_release);
				return nativeSkip;
			}
			skippedThisSession.store(true, std::memory_order_release);
			static bool logged = false;
			if (!logged) {
				logged = true;
				LOG_INFO("(UPLAY) RendezVous.SkipLogin answered true (Uplay skipped)" << std::endl);
			}
			return true;
		}
		return reinterpret_cast<ConfigBoolFn>(configBool)(gameInterface, key, fallback);
	}

	// Cancel ConnectingToRDV only during saved-credentials login; dialog id is at +0x2C0.
	uintptr_t listVtable = 0x011BBF88;
	uintptr_t listTickSlot = listVtable + 0x18;
	uintptr_t listTick = 0x005DB180;
	uintptr_t listCancelSlot = listVtable + 0x110;
	uintptr_t listTransitionBeginSlot = listVtable + 0x6C;
	constexpr uintptr_t off_dialogId = 0x2C0;
	constexpr char connectingId[] = "ConnectingToRDV";
	constexpr char loadingProfileId[] = "RS2LoadingProfile";
	uintptr_t hideDialog = 0x005A32C0;
	constexpr unsigned char hideDialogBytes[] = {
		0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08, 0x8B, 0x0D, 0x2C,
		0xF6, 0x35, 0x01, 0x8B, 0x51, 0x10, 0x50, 0x52, 0xE8,
		0xFA, 0xA1, 0x03, 0x00, 0x5D, 0xC2, 0x04, 0x00
	};
	uintptr_t uiDialogManagerHide = 0x005DD4D0;
	constexpr unsigned char uiDialogManagerHideBytes[] = {
		0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC,
		0x24, 0xA1, 0x40, 0xB2, 0x25, 0x01, 0x33, 0xC4
	};
	using HideDialogFn = void(__stdcall*)(const void* id);
	bool hideLoadingDialogReady = false;
	// The startup profile is in; later loads (a second player in multiplayer) keep the stock dialog.
	bool startupProfileLoaded = false;

	// Connect +0xC holds the profile service; slot +0x64 skips login, +0xCC holds substate.
	// Substate 3 denotes saved-credentials login.
	constexpr uintptr_t off_profileService = 0x0C;
	constexpr uintptr_t win32SkipSlot = 0x64;
	uintptr_t win32Skip = 0x008CB580;
	constexpr uintptr_t off_win32Substate = 0xCC;
	constexpr int substateSavedLogin = 3;

	// Re-arm once the dialog transitions in for a new sign-in pass.
	bool connectingCancelled = false;

	bool SavedLoginPending() {
		uintptr_t connect = 0, connectTable = 0, service = 0, serviceTable = 0, skip = 0;
		int substate = 0;
		return TryRead(connectSingleton, connect) && TryRead(connect, connectTable) && connectTable == connectVtable
			&& TryRead(connect + off_profileService, service) && TryRead(service, serviceTable)
			&& TryRead(serviceTable + win32SkipSlot, skip) && skip == win32Skip
			&& TryRead(service + off_win32Substate, substate) && substate == substateSavedLogin;
	}

	using PlatformTickFn = uintptr_t(__thiscall*)(void*);
	using FlowUpdateFn = void(__thiscall*)(void*);
	using ProfileLoadedFn = void(__thiscall*)(void*, uintptr_t);
	PlatformTickFn sourceTick = nullptr;
	FlowUpdateFn sourceFlow = nullptr;
	ProfileLoadedFn sourceLoaded = nullptr;
	std::atomic<ULONGLONG> sourceSignInStarted{ 0 };
	ULONGLONG sourceHoldStarted = 0;
	bool sourceHoldTimedOut = false;
	constexpr ULONGLONG kSourceHoldTimeoutMs = 4000;

	bool SourceSkipEnabled() {
		return SkipUplay();
	}

	uintptr_t __fastcall SourceTick(void* service, void*) {
		const uintptr_t self = reinterpret_cast<uintptr_t>(service);
		uint32_t state = 0, platformState = 0;
		uintptr_t listener = 0;
		// Restrict source bypass to boot sign-in; later profile flows retain native dialogs.
		if (SourceSkipEnabled() && !GameState::BootComplete
			&& TryRead(self + 0x2C, state) && state == 1
			&& TryRead(self + off_win32Substate, platformState) && platformState == 0
			&& TryRead(self + 0x40, listener) && listener == 0) {
			// Set native skip substate 4 before substate 0 can read credentials or create dialogs.
			*reinterpret_cast<uint32_t*>(self + off_win32Substate) = 4;
			skippedThisSession.store(true, std::memory_order_release);
			sourceSignInStarted.store(GetTickCount64(), std::memory_order_release);
			sourceHoldStarted = 0;
			sourceHoldTimedOut = false;
			LOG_INFO("(UPLAY) Source sign-in bypassed saved credentials and login dialogs" << std::endl);
		}
		return sourceTick(service);
	}

	void __fastcall SourceFlow(void* service, void*) {
		const uintptr_t self = reinterpret_cast<uintptr_t>(service);
		uint32_t state = 0;
		unsigned char shown = 0;
		// Bypass state 18 only inside boot sign-in; other flows require its panel.
		const ULONGLONG signInStarted = sourceSignInStarted.load(std::memory_order_acquire);
		if (SourceSkipEnabled() && signInStarted != 0 && TryRead(self + 0x2C, state) && state == 18
			&& TryRead(self + 0x70, shown) && shown == 0) {
			if (EnumerationDrain::IsBootNonSongInstallPending()) {
				const ULONGLONG now = GetTickCount64();
				if (sourceHoldStarted == 0) {
					sourceHoldStarted = now;
					LOG_INFO("(UPLAY) Profile load held until boot non-song DLC packages finish installing" << std::endl);
				}
				if (now - sourceHoldStarted < kSourceHoldTimeoutMs)
					return;

				if (!sourceHoldTimedOut) {
					sourceHoldTimedOut = true;
					LOG_WARNING("(UPLAY) Profile load hold timed out after " << now - sourceHoldStarted
						<< " ms; continuing with profile load" << std::endl);
				}
			}
			if (sourceHoldStarted != 0) {
				if (!sourceHoldTimedOut)
					LOG_INFO("(UPLAY) Profile load released after " << GetTickCount64() - sourceHoldStarted << " ms" << std::endl);
				sourceHoldStarted = 0;
				sourceHoldTimedOut = false;
			}
			// State 19 starts native profile loading; state 18 only displays its waiting panel.
			*reinterpret_cast<uint32_t*>(self + 0x2C) = 19;
			LOG_INFO("(UPLAY) Source profile load bypassed loading-dialog creation and display timers" << std::endl);
		}
		else if (signInStarted != 0 && TryRead(self + 0x2C, state) && state == 0) {
			sourceSignInStarted.store(0, std::memory_order_release);
			sourceHoldStarted = 0;
			sourceHoldTimedOut = false;
		}
		sourceFlow(service);
	}

	void __fastcall SourceLoaded(void* gameInterface, void*, uintptr_t profile) {
		const ULONGLONG started = sourceSignInStarted.exchange(0, std::memory_order_acq_rel);
		if (started != 0)
			LOG_INFO("(UPLAY) Profile loaded after source sign-in " << GetTickCount64() - started << " ms" << std::endl);
		sourceHoldStarted = 0;
		sourceHoldTimedOut = false;
		startupProfileLoaded = true;
		// The options are loaded. Check them before the game notifies its audio listeners.
		InputGainMod::OnProfileLoaded();
		sourceLoaded(gameInterface, profile);
	}

	void InstallSourceFlow() {
		const uintptr_t slots[] = { Offsets::startupProfileTickSlot, Offsets::startupProfileFlowSlot, Offsets::startupProfileLoadedSlot };
		const uintptr_t originals[] = { Offsets::startupProfileTick, Offsets::startupProfileFlow, Offsets::startupProfileLoaded };
		const unsigned char tickBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
		const unsigned char flowBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xC0 };
		const unsigned char loadedBody[] = { 0x53, 0x8B, 0x5D, 0x08, 0x56, 0x57, 0x53 };
		for (size_t i = 0; i < std::size(slots); ++i) {
			uintptr_t value = 0;
			if (!slots[i] || !originals[i] || !TryRead(slots[i], value) || value != originals[i]) {
				MemUtil::FailBootPatchBundle();
				LOG_WARNING("(UPLAY) Source sign-in hooks not installed: vtable mismatch" << std::endl);
				return;
			}
		}
		if (!MemUtil::MatchesBytes(originals[0], tickBytes) || !MemUtil::MatchesBytes(originals[1], flowBytes)
			|| !MemUtil::MatchesBytes(originals[2] + 0x10, loadedBody)) {
			MemUtil::FailBootPatchBundle();
			LOG_WARNING("(UPLAY) Source sign-in hooks not installed: native byte mismatch" << std::endl);
			return;
		}
		sourceTick = reinterpret_cast<PlatformTickFn>(originals[0]);
		sourceFlow = reinterpret_cast<FlowUpdateFn>(originals[1]);
		sourceLoaded = reinterpret_cast<ProfileLoadedFn>(originals[2]);
		const uintptr_t hooks[] = { reinterpret_cast<uintptr_t>(&SourceTick), reinterpret_cast<uintptr_t>(&SourceFlow), reinterpret_cast<uintptr_t>(&SourceLoaded) };
		for (size_t i = 0; i < std::size(slots); ++i) {
			LOG_INFO("(UPLAY) Source hook original 0x" << std::hex << slots[i] << " = 0x" << originals[i] << std::dec << std::endl);
			if (MemUtil::PatchAdr(reinterpret_cast<void*>(slots[i]), &hooks[i], sizeof(hooks[i]))) continue;
			for (size_t n = 0; n <= i; ++n)
				if (!MemUtil::PatchAdr(reinterpret_cast<void*>(slots[n]), &originals[n], sizeof(originals[n])))
					LOG_ERROR("(UPLAY) Source hook rollback failed" << std::endl);
			return;
		}
		LOG_INFO("(UPLAY) Source sign-in hooks installed; Uplay Login set to Ask keeps the dialog path" << std::endl);
	}

	void TryCancelConnecting(uintptr_t dialog) {
		uintptr_t vtable = 0;
		int state = 0;
		unsigned char input = 0;
		if (!TryRead(dialog, vtable) || vtable != listVtable
			|| !TryRead(dialog + off_state, state) || state != stateInputReady
			|| !TryRead(dialog + off_inputEnabled, input) || input == 0
			|| !KeyIs(reinterpret_cast<const void*>(dialog + off_dialogId), connectingId, sizeof(connectingId) - 1)
			|| !SavedLoginPending())
			return;

		connectingCancelled = true;
		// Cancellation pops the dialog; do not access it afterward.
		reinterpret_cast<CancelFn>(dialogCancel)(reinterpret_cast<void*>(dialog));
		LOG_INFO("(UPLAY) Cancelled the saved-credentials login, as the player skips Uplay" << std::endl);
	}

	int __fastcall ListTick(void* dialog, void*) {
		const int result = reinterpret_cast<TickFn>(listTick)(dialog);
		if (!connectingCancelled && SkipUplay())
			TryCancelConnecting(reinterpret_cast<uintptr_t>(dialog));
		return result;
	}

	// Apply saved choices before rendering the first dialog frame.
	void __fastcall TransitionInBegin(void* dialog, void*, void* args) {
		const uintptr_t self = reinterpret_cast<uintptr_t>(dialog);
		uintptr_t vtable = 0;
		if (TryRead(self, vtable)) {
			// Hide this dialog id before transition because state 18 does not consume its listener.
			if (hideLoadingDialogReady && !startupProfileLoaded && vtable == listVtable
				&& KeyIs(reinterpret_cast<const void*>(self + off_dialogId), loadingProfileId,
					sizeof(loadingProfileId) - 1)) {
				reinterpret_cast<HideDialogFn>(hideDialog)(reinterpret_cast<const void*>(self + off_dialogId));
				LOG_INFO("(UPLAY) Hid the profile-loading dialog without resolving a listener" << std::endl);
				return;
			}
			// Each dialog appearance starts a new sign-in pass; re-arm skips.
			if (vtable == dialogVtable) {
				skipped = false;
				if (!SkipUplay())
					skippedThisSession.store(false, std::memory_order_release);
			} else if (vtable == listVtable
				&& KeyIs(reinterpret_cast<const void*>(self + off_dialogId), connectingId, sizeof(connectingId) - 1))
				connectingCancelled = false;
		}
		if (SkipUplay() && TryRead(self, vtable)) {
			if (vtable == listVtable && !connectingCancelled
				&& KeyIs(reinterpret_cast<const void*>(self + off_dialogId), connectingId, sizeof(connectingId) - 1)
				&& SavedLoginPending()) {
				connectingCancelled = true;
				reinterpret_cast<CancelFn>(dialogCancel)(dialog);
				LOG_INFO("(UPLAY) Cancelled saved-credential login before its dialog appeared" << std::endl);
				return;
			}
			if (vtable == dialogVtable && !skipped) {
				uintptr_t connect = 0, connectTable = 0;
				if (TryRead(connectSingleton, connect) && TryRead(connect, connectTable) && connectTable == connectVtable) {
					skipped = true;
					reinterpret_cast<CancelFn>(dialogCancel)(dialog);
					reinterpret_cast<SkipFn>(connectSkip)(reinterpret_cast<void*>(connect));
					skippedThisSession.store(true, std::memory_order_release);
					LOG_INFO("(UPLAY) Skipped the remembered Uplay login before its dialog appeared" << std::endl);
					return;
				}
			}
		}
		reinterpret_cast<TransitionBeginFn>(transitionBeginTrampoline)(dialog, args);
	}

	void NoteSkipChoice(uintptr_t dialog) {
		static bool noted = false;
		int action = 0;
		uintptr_t listener = 0;
		unsigned char cancelReceived = 0;
		if (noted || !TryRead(dialog + off_pendingAction, action) || action != actionSkipConfirm
			|| !TryRead(dialog + off_confirmListener, listener) || !listener || !TryRead(listener + off_listenerCancelReceived, cancelReceived) || !cancelReceived)
			return;
		noted = true;
		if (Settings::ReturnSettingValue(Setting::UplayLogin) != settingAsk)
			return;
		SettingEdits::Apply({ Setting::UplayLogin, "Mod Settings", "UplayLogin", settingSkip, "Uplay Login", false });
		skippedThisSession.store(true, std::memory_order_release);
		LOG_INFO("(UPLAY) The player skipped the Uplay login; later launches skip it" << std::endl);
	}

	void TrySkip(uintptr_t dialog) {
		uintptr_t vtable = 0, listener = 0;
		int state = 0, action = 0;
		unsigned char input = 0;
		const bool idle = TryRead(dialog, vtable) && vtable == dialogVtable
			&& TryRead(dialog + off_state, state) && state == stateInputReady
			&& TryRead(dialog + off_inputEnabled, input) && input != 0
			&& TryRead(dialog + off_pendingAction, action) && action == 0
			&& TryRead(dialog + off_confirmListener, listener) && listener == 0;
		if (!idle)
			return;

		uintptr_t connect = 0, connectTable = 0;
		if (!TryRead(connectSingleton, connect) || !TryRead(connect, connectTable) || connectTable != connectVtable)
			return;

		skipped = true;
		// Cancellation pops the dialog; do not access it afterward.
		reinterpret_cast<CancelFn>(dialogCancel)(reinterpret_cast<void*>(dialog));
		reinterpret_cast<SkipFn>(connectSkip)(reinterpret_cast<void*>(connect));
		skippedThisSession.store(true, std::memory_order_release);
		LOG_INFO("(UPLAY) Skipped the Uplay login, as the player chose before" << std::endl);
	}

	int __fastcall DialogTick(void* dialog, void*) {
		const uintptr_t self = reinterpret_cast<uintptr_t>(dialog);
		NoteSkipChoice(self);
		const int result = reinterpret_cast<TickFn>(dialogTick)(dialog);
		if (!skipped && SkipUplay())
			TrySkip(self);
		return result;
	}
}

SettingDefs UplayLoginMod::Settings() const {
	return {
		Enum(Setting::UplayLogin, "Uplay Login")
			.Hint("Skip goes straight to your profile at startup, without the Uplay sign-in, which no longer works.\n"
				"Set it to Ask if you see problems signing in; Ask shows Rocksmith's own login.")
			.Ini("Mod Settings", "UplayLogin")
			.Choices({ settingAsk, settingSkip }, settingSkip)
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool UplayLoginMod::IsSourceProfileLoading() {
	return sourceSignInStarted.load(std::memory_order_acquire) != 0;
}

void UplayLoginMod::NoteMainMenu() {
	sourceSignInStarted.store(0, std::memory_order_release);
}

namespace {
	// Validate relocated slots and native spans before staging any dialog hooks.
	bool MapLnp() {
		uintptr_t config = 0;
		const uintptr_t gameService = Offsets::startupGameService;
		unsigned char configBytes[] = { 0x55, 0x8B, 0xEC, 0x51, 0xA1, 0, 0, 0, 0 };
		memcpy(configBytes + 5, &gameService, sizeof(gameService));
		if (!TryRead(configBoolSlot, config) || config != configBool || !MemUtil::MatchesBytes(configBool, configBytes))
			return false;
		using namespace LnpSites;
		if (!MatchesAll({ kUplayDialogCancel, kUplayDialogIdRead, kUplayDialogTickSlot, kUplayDialogTransitionSlot,
			kUplayDialogCancelSlot, kUplayDialogTick, kUplayTransitionBegin, kUplayListTickSlot, kUplayListTransitionSlot,
			kUplayListCancelSlot, kUplayListTick, kUplayConnectSkip, kUplayProfileServiceSlot, kUplayProfileServiceGetter,
			kUplayHideDialog, kUplayDialogManagerHide, kUplayWin32Skip }))
			return false;
		dialogVtable = At(kUplayDialogTickSlot) - 0x18;
		dialogTickSlot = At(kUplayDialogTickSlot);
		dialogTick = At(kUplayDialogTick);
		dialogCancelSlot = At(kUplayDialogCancelSlot);
		dialogCancel = At(kUplayDialogCancel);
		transitionBeginSlot = At(kUplayDialogTransitionSlot);
		transitionBegin = At(kUplayTransitionBegin);
		listVtable = At(kUplayListTickSlot) - 0x18;
		listTickSlot = At(kUplayListTickSlot);
		listTick = At(kUplayListTick);
		listCancelSlot = At(kUplayListCancelSlot);
		listTransitionBeginSlot = At(kUplayListTransitionSlot);
		connectSkip = At(kUplayConnectSkip);
		hideDialog = At(kUplayHideDialog);
		uiDialogManagerHide = At(kUplayDialogManagerHide);
		win32Skip = At(kUplayWin32Skip);
		return true;
	}
}

void UplayLoginMod::InstallMetadataGuard() {
	const bool lnp = GameVersion::IsLearnAndPlay();
	if (!lnp && !GameVersion::IsSeptember2022())
		return;
	const bool matches = lnp
		? LnpSites::MatchesAll({ LnpSites::kRdvMetadataEntry, LnpSites::kRdvMetadataNoop })
		: MemUtil::MatchesBytes(downloadLatestMetadata, downloadEntryBytes) && MemUtil::MatchesBytes(downloadNoop, downloadNoopBytes);
	if (matches) {
		if (lnp) {
			downloadLatestMetadata = LnpSites::At(LnpSites::kRdvMetadataEntry);
			downloadNoop = LnpSites::At(LnpSites::kRdvMetadataNoop);
			downloadNoopJump = downloadNoop;
		}
		const auto result = MemUtil::InstallHook(downloadLatestMetadata, &DownloadLatestMetadataHook,
			sizeof(downloadEntryBytes), downloadTrampoline);
		if (result == MemUtil::PatchResult::Installed)
			LOG_INFO("(UPLAY) RDV metadata guard installed" << std::endl);
		else if (result == MemUtil::PatchResult::RollbackIncomplete)
			LOG_ERROR("(UPLAY) RDV metadata guard rollback incomplete; the hook may stay live" << std::endl);
		else
			LOG_WARNING("(UPLAY) RDV metadata guard hook failed; native metadata path retained" << std::endl);
	} else {
		LOG_WARNING("(UPLAY) RDV metadata guard bytes did not match; native metadata path retained" << std::endl);
	}
}

void UplayLoginMod::Install() {
	connectSingleton = Offsets::startupConnectSingleton;
	connectVtable = Offsets::startupConnectVtable;
	configBoolSlot = Offsets::startupConfigBoolSlot;
	configBool = Offsets::startupConfigBool;
	const bool lnp = GameVersion::IsLearnAndPlay();
	if (lnp && !MapLnp()) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(UPLAY) Learn & Play: dialog, list or connect bytes did not match; not installed" << std::endl);
		return;
	}
	if (!lnp && !GameVersion::IsSeptember2022()) {
		LOG_WARNING("(UPLAY) Not installed: the executable is not a supported build" << std::endl);
		return;
	}
	uintptr_t tick = 0, cancel = 0, config = 0, listTickNow = 0, listCancel = 0;
	uintptr_t dialogTransition = 0, listTransition = 0;
	if (!TryRead(dialogTickSlot, tick) || tick != dialogTick || !TryRead(dialogCancelSlot, cancel) || cancel != dialogCancel
		|| !MemUtil::MatchesBytes(connectSkip, connectSkipBytes) || !TryRead(configBoolSlot, config) || config != configBool
		|| !TryRead(listTickSlot, listTickNow) || listTickNow != listTick || !TryRead(listCancelSlot, listCancel) || listCancel != dialogCancel) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(UPLAY) Not installed: this isn't the Sept 2022 build" << std::endl);
		return;
	}
	if (!TryRead(transitionBeginSlot, dialogTransition) || dialogTransition != transitionBegin
		|| !TryRead(listTransitionBeginSlot, listTransition) || listTransition != transitionBegin
		|| !MemUtil::MatchesBytes(transitionBegin, transitionBeginBytes)) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(UPLAY) Early dialog skip not installed: transition callback did not match" << std::endl);
		return;
	}
	hideLoadingDialogReady = lnp || (MemUtil::MatchesBytes(hideDialog, hideDialogBytes)
		&& MemUtil::MatchesBytes(uiDialogManagerHide, uiDialogManagerHideBytes));
	if (!hideLoadingDialogReady) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(UPLAY) Profile-loading dialog left visible: native hide bytes did not match" << std::endl);
	}
	const auto transitionHook = MemUtil::InstallHook(transitionBegin, &TransitionInBegin,
		sizeof(transitionBeginBytes), transitionBeginTrampoline);
	if (transitionHook != MemUtil::PatchResult::Installed) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(UPLAY) Early dialog skip not installed: transition hook failed" << std::endl);
		return;
	}
	const uintptr_t hook = reinterpret_cast<uintptr_t>(&DialogTick);
	MemUtil::PatchAdr(reinterpret_cast<LPVOID>(dialogTickSlot), &hook, sizeof(hook));
	const uintptr_t configHook = reinterpret_cast<uintptr_t>(&ConfigBoolHook);
	MemUtil::PatchAdr(reinterpret_cast<LPVOID>(configBoolSlot), &configHook, sizeof(configHook));
	const uintptr_t listHook = reinterpret_cast<uintptr_t>(&ListTick);
	MemUtil::PatchAdr(reinterpret_cast<LPVOID>(listTickSlot), &listHook, sizeof(listHook));
	LOG_INFO("(UPLAY) Installed" << (lnp ? " on Learn & Play" : "") << std::endl);
	InstallSourceFlow();
}

static Framework::ModRegistrar<UplayLoginMod> _uplayLoginReg;
