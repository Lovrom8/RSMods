#include "../stdafx.h"
#include "NativeBegin.hpp"
#include "BootIntro.hpp"
#include "ProfileAutoLoadMod.hpp"
#include "../GameState.hpp"

namespace {
	// Title Tick is slot +0x18. State 0x11 is loaded but hidden, 0x12 input-ready after the transition.
	// Begin at 0x11 so the title never has to appear.
	uintptr_t titleVtable = 0;
	uintptr_t titleTickSlot = 0;
	uintptr_t titleTick = 0;
	constexpr uintptr_t off_inputEnabled = 0x0C;
	constexpr uintptr_t off_state = 0x10C;
	constexpr int stateLoadedHidden = 0x11;
	constexpr int stateInputReady = 0x12;

	// Connect +0x7C takes player and input-user indices; keyboard uses input user 0.
	// Native profile-service checks may refuse Begin.
	uintptr_t connectSingleton = 0;
	uintptr_t connectVtable = 0;
	uintptr_t connectBeginSlot = 0;
	uintptr_t connectBegin = 0;

	using TickFn = int(__thiscall*)(void* title);
	using BeginFn = bool(__thiscall*)(void* connect, unsigned int player, unsigned int inputUser);

	bool accepted = false;
	// Retry a refused Begin only after a new readiness edge: becoming ready, or moving from hidden to input-ready.
	bool wasReady = false;
	int readyState = 0;

	template <typename T>
	bool Read(uintptr_t address, T& value) {
		if (!address || MemUtil::IsBadReadPtr(reinterpret_cast<void*>(address)))
			return false;
		value = *reinterpret_cast<const T*>(address);
		return true;
	}

	void TryBegin(uintptr_t title) {
		uintptr_t vtable = 0;
		int state = 0;
		unsigned char input = 0;
		// Learn & Play leaves the title scene standing when Begin starts before the title is input-ready,
		// so wait for 0x12 there. 2022 does the same when the stock profile selector follows, so it begins
		// from the hidden title only when Profile Auto Load will complete sign-in.
		const bool hiddenAllowed = GameVersion::IsSeptember2022()
			&& Settings::IsOn(Settings::Setting::ProfileAutoLoad)
			&& MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::ProfileAutoLoad);
		const bool ready = Read(title, vtable) && vtable == titleVtable
			&& Read(title + off_state, state) && (state == stateInputReady || (state == stateLoadedHidden && hiddenAllowed))
			&& Read(title + off_inputEnabled, input) && input != 0;
		const bool edge = ready && state != readyState;
		wasReady = ready;
		readyState = ready ? state : 0;
		if (!edge)
			return;

		uintptr_t connect = 0, connectTable = 0, begin = 0;
		if (!Read(connectSingleton, connect) || !Read(connect, connectTable) || connectTable != connectVtable
			|| !Read(connectBeginSlot, begin) || begin != connectBegin) {
			LOG_WARNING("(NATIVE BEGIN) Connect service not as expected, leaving the title to the player" << std::endl);
			accepted = true;
			return;
		}

		accepted = reinterpret_cast<BeginFn>(begin)(reinterpret_cast<void*>(connect), 0, 0);
		if (accepted)
			LOG_INFO("(NATIVE BEGIN) Sign-in started from the " << (state == stateLoadedHidden ? "hidden " : "") << "title" << std::endl);
		else
			LOG_INFO("(NATIVE BEGIN) Sign-in refused, waiting for the title to be ready again" << std::endl);
	}

	// Skip the four-second autosave warning after flushing pending profile writes through the native save path.
	// Independent of the Uplay Login choice, which only decides the Ubisoft dialogs.
	// SaveProfile takes the manager on stack, ret 4; SignInFlowComplete has no arguments.
	uintptr_t armWarning = 0;
	constexpr unsigned char armWarningBytes[] = { 0xC6, 0x43, 0x18, 0x01, 0xEB, 0x57 };
	uintptr_t gameService = 0;
	constexpr uintptr_t off_saveManager = 0x30;
	constexpr uintptr_t off_flushGate = 0x0C;
	uintptr_t saveProfile = 0;
	constexpr unsigned char saveProfileBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x8B, 0x45, 0x08 };

	using SaveProfileFn = void(__stdcall*)(void* manager);

	uintptr_t signInFlowCompleteCall = 0;
	uintptr_t handlerTailJump = 0;
	uintptr_t getInputMode = 0;
	uintptr_t setInputMode = 0;
	uintptr_t defaultInputMode = 0;
	uintptr_t profileContinuation = 0;
	bool inputModeOnStack = false;

	uintptr_t pickerCompletionCall = 0;
	uintptr_t pickerCompletionReturn = 0;
	uintptr_t pickerCompletionTail = 0;
	bool titleOwnsProfileCompletion = false;

	bool SkipPickerCompletion() {
		return NativeBegin::TitleOwnsProfileCompletion(GameState::BootComplete.load(), titleOwnsProfileCompletion);
	}

	// Skip the picker copy only after the title has a selected profile to complete.
	__declspec(naked) void PickerCompletionThunk() {
		__asm {
			pushfd
			pushad
			call SkipPickerCompletion
			test al, al
			jz nativeCompletion
			popad
			popfd
			jmp dword ptr [pickerCompletionTail]
		nativeCompletion:
			popad
			popfd
			push dword ptr [pickerCompletionReturn]
			jmp dword ptr [pickerCompletionCall]
		}
	}

	unsigned char PrimaryInputMode() {
		unsigned char mode = 4;
		if (inputModeOnStack)
			mode = reinterpret_cast<unsigned char(__cdecl*)(unsigned int)>(getInputMode)(0);
		else {
			__asm {
				xor eax, eax
				call dword ptr [getInputMode]
				mov mode, al
			}
		}
		return mode;
	}

	// The picker continuation does not run the title's splash-release step.
	void ReleaseTitleSplash() {
		uintptr_t service = 0, context = 0, click = 0, vtable = 0;
		unsigned char released = 0;
		unsigned short flags = 0;
		static bool skipLogged = false;
		if (!MemUtil::TryRead(gameService, service) || !service
			|| !MemUtil::TryRead(service + 0x28, context) || !context
			|| !MemUtil::TryRead(context + 0x20C, released)
			|| !MemUtil::TryRead(context + 0xCC, click)) {
			if (!skipLogged)
				LOG_WARNING("(PROFILE) Title splash state could not be read; release left to the game" << std::endl);
			skipLogged = true;
			return;
		}
		if (released) {
			if (!skipLogged)
				LOG_INFO("(PROFILE) Title splash already released" << std::endl);
			skipLogged = true;
			return;
		}
		if (click && (!MemUtil::TryRead(click, vtable)
			|| vtable != Offsets::startupPreLoadClickVtable.Get()
			|| !MemUtil::TryRead(click + 0x08, flags))) {
			LOG_WARNING("(PROFILE) Title splash identity could not be verified" << std::endl);
			return;
		}
		const unsigned short clearedFlags = flags & 0xFFFE;
		const unsigned char done = 1;
		std::array<MemUtil::PreparedPatchRequest, 2> requests{};
		size_t count = 0;
		if (click) {
			auto& request = requests[count++];
			request.address = reinterpret_cast<void*>(click + 0x08);
			request.kind = MemUtil::PreparedPatchKind::Bytes;
			request.expectedBytes = { reinterpret_cast<const unsigned char*>(&flags), sizeof(flags) };
			request.replacementBytes = { reinterpret_cast<const unsigned char*>(&clearedFlags), sizeof(clearedFlags) };
			request.length = sizeof(flags);
		}
		auto& request = requests[count++];
		request.address = reinterpret_cast<void*>(context + 0x20C);
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = { &released, sizeof(released) };
		request.replacementBytes = { &done, sizeof(done) };
		request.length = sizeof(done);
		MemUtil::PreparedPatchSet update;
		if (!update.Prepare(std::span<const MemUtil::PreparedPatchRequest>(requests.data(), count))) {
			update.Report("(PROFILE) Title splash release");
			return;
		}
		const auto result = update.Commit();
		update.Report("(PROFILE) Title splash release");
		if (result == MemUtil::PatchResult::Installed)
			LOG_INFO("(PROFILE) Native title splash released before profile continuation" << std::endl);
	}

	void SaveBeforeMenu();

	uintptr_t resetGuitarInput = 0;
	uintptr_t assignPlayerInput = 0;

	// What stock sign-in runs for a profile whose input mode is already set: rebuild player 0's guitar input
	// (EDI = 0, usercall) and its input assignment (stdcall, player). SetInputMode runs the same pair after
	// clearing the previous tuning, so the first tuner of every session became the precision one.
	void ResetPrimaryInput() {
		__asm {
			push edi
			xor edi, edi
			call dword ptr [resetGuitarInput]
			push 0
			call dword ptr [assignPlayerInput]
			pop edi
		}
	}

	void __cdecl CompleteProfileSignIn() {
		titleOwnsProfileCompletion = ProfileAutoLoadMod::HasSelectedProfile();
		if (!titleOwnsProfileCompletion) {
			LOG_INFO("(NATIVE BEGIN) No local profile selected; leaving completion to the stock profile selector" << std::endl);
			return;
		}

		SaveBeforeMenu();
		const unsigned char mode = PrimaryInputMode();
		// Sign-in is complete here. Use this profile, never a transient cached mode.
		if (mode < 4) {
			ResetPrimaryInput();
		}
		else {
			reinterpret_cast<bool(__cdecl*)()>(defaultInputMode)();
			// Mode 4 is never a valid input; only an unfinished profile may keep it until setup picks one.
			if (PrimaryInputMode() >= 4)
				LOG_ERROR("(NATIVE BEGIN) Input mode still unknown after the stock default; first-run input selection has to set it" << std::endl);
		}
		LOG_INFO("(NATIVE BEGIN) Loaded profile input mode=" << static_cast<unsigned int>(mode)
			<< "; continuing through stock first-run/menu selection" << std::endl);
		// The title always requests MainMenu. The picker checks FinishedFE and opens setup.
		ReleaseTitleSplash();
		reinterpret_cast<void(__cdecl*)()>(profileContinuation)();
	}


	void SaveBeforeMenu() {
		uintptr_t service = 0, manager = 0;
		if (Read(gameService, service) && Read(service + off_saveManager, manager) && manager) {
			*reinterpret_cast<unsigned char*>(manager + off_flushGate) = 1;
			reinterpret_cast<SaveProfileFn>(saveProfile)(reinterpret_cast<void*>(manager));
		}
		LOG_INFO("(NATIVE BEGIN) Autosave warning skipped, profile continuation requested" << std::endl);
	}

	__declspec(naked) void SignInCompleteThunk() {
		__asm {
			call dword ptr [signInFlowCompleteCall]
			jmp dword ptr [handlerTailJump]
		}
	}

	int __fastcall TitleTick(void* title, void*) {
		if (!accepted)
			TryBegin(reinterpret_cast<uintptr_t>(title));
		const int result = reinterpret_cast<TickFn>(titleTick)(title);
		// Release the splash only after the title leaves its loaded-hidden state.
		int shownState = 0;
		if (wasReady && Read(reinterpret_cast<uintptr_t>(title) + off_state, shownState) && shownState > stateLoadedHidden)
			BootIntro::ReleaseSplash();
		if (!accepted)
			TryBegin(reinterpret_cast<uintptr_t>(title));
		return result;
	}
}

void NativeBegin::InstallProfileCompletion() {
	if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay()) {
		LOG_WARNING("(PROFILE) Completion unchanged: unsupported executable" << std::endl);
		return;
	}
	armWarning = Offsets::startupArmWarning;
	gameService = Offsets::startupGameService;
	saveProfile = Offsets::startupSaveProfile;
	signInFlowCompleteCall = Offsets::startupSignInFlowComplete;
	handlerTailJump = Offsets::startupHandlerTail;
	getInputMode = Offsets::startupGetInputMode;
	setInputMode = Offsets::startupSetInputMode;
	defaultInputMode = Offsets::startupDefaultInputMode;
	profileContinuation = Offsets::startupProfileContinuation;
	inputModeOnStack = GameVersion::IsLearnAndPlay();
	constexpr unsigned char completeBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20 };
	const unsigned char getBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC,
		static_cast<unsigned char>(inputModeOnStack ? 0x08 : 0x0C) };
	constexpr unsigned char setBytes[] = { 0x51, 0x56, 0x8B, 0xF0, 0x32, 0xC0, 0x57, 0x80, 0xF9, 0x04 };
	constexpr unsigned char defaultBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x53, 0x57 };
	constexpr unsigned char continuationBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x74 };
	// SetInputMode ends with the input rebuild stock sign-in runs; take both callees from it.
	// Relative calls, so each build's bytes are exact wherever Learn & Play is loaded.
	constexpr unsigned char setTail2022[] = { 0xF7, 0xDE, 0x1B, 0xF6, 0x83, 0xE6, 0x02, 0x8B, 0xFE,
		0xE8, 0xB6, 0xD6, 0xF5, 0xFF, 0x56, 0xE8, 0xB0, 0xD7, 0xF5, 0xFF, 0xB0, 0x01, 0x5F, 0x5E, 0x59, 0xC3 };
	constexpr unsigned char setTailLnp[] = { 0xF7, 0xDE, 0x1B, 0xF6, 0x83, 0xE6, 0x02, 0x8B, 0xFE,
		0xE8, 0x66, 0xE3, 0xF5, 0xFF, 0x56, 0xE8, 0x60, 0xE4, 0xF5, 0xFF, 0xB0, 0x01, 0x5F, 0x5E, 0x59, 0xC3 };
	constexpr uintptr_t setTailOffset = 0x2C;
	constexpr unsigned char resetBytes[] = { 0x53, 0x56, 0x85, 0xFF, 0x0F, 0x84, 0xAF, 0x00, 0x00, 0x00, 0x83, 0xFF, 0x02 };
	constexpr unsigned char assignBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x53, 0x56, 0x57 };
	int resetOffset = 0, assignOffset = 0;
	if (setInputMode && MemUtil::MatchesBytes(setInputMode + setTailOffset, GameVersion::IsLearnAndPlay() ? setTailLnp : setTail2022)
		&& MemUtil::TryRead(setInputMode + setTailOffset + 10, resetOffset)
		&& MemUtil::TryRead(setInputMode + setTailOffset + 16, assignOffset)) {
		resetGuitarInput = setInputMode + setTailOffset + 14 + resetOffset;
		assignPlayerInput = setInputMode + setTailOffset + 20 + assignOffset;
	}
	if (!MemUtil::MatchesBytes(resetGuitarInput, resetBytes) || !MemUtil::MatchesBytes(assignPlayerInput, assignBytes))
		resetGuitarInput = assignPlayerInput = 0;
	constexpr unsigned char splashReleaseBytes[] = {
		0x8B, 0x40, 0x28, 0x80, 0xB8, 0x0C, 0x02, 0x00, 0x00, 0x00, 0x75, 0x13,
		0x8B, 0x88, 0xCC, 0x00, 0x00, 0x00, 0x85, 0xC9, 0x74, 0x09, 0xBA, 0xFE,
		0xFF, 0x00, 0x00, 0x66, 0x21, 0x51, 0x08, 0x88, 0x98, 0x0C, 0x02, 0x00, 0x00
	};
	const auto splashRelease = GameVersion::CheckedSite("PROFILE",
		{ "native title splash release", 0x0073CF23, 0x0033D973 },
		splashReleaseBytes, nullptr, sizeof(splashReleaseBytes));
	if (!splashRelease || !getInputMode || !setInputMode || !resetGuitarInput || !defaultInputMode || !profileContinuation
		|| !MemUtil::MatchesBytes(signInFlowCompleteCall, completeBytes)
		|| !MemUtil::MatchesBytes(getInputMode, getBytes)
		|| !MemUtil::MatchesBytes(setInputMode, setBytes)
		|| !MemUtil::MatchesBytes(defaultInputMode, defaultBytes)
		|| !MemUtil::MatchesBytes(profileContinuation, continuationBytes)) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(PROFILE) Completion off: input or title splash sites unavailable or mismatched" << std::endl);
		return;
	}
	if (!MemUtil::MatchesBytes(armWarning, armWarningBytes)
		|| !MemUtil::MatchesBytes(saveProfile, saveProfileBytes)) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(PROFILE) Completion unchanged: autosave sites did not match" << std::endl);
		return;
	}
	constexpr unsigned char pickerBytes2022[] = { 0x33, 0xFF, 0xE8, 0x77, 0x9D, 0x1D, 0x00 };
	constexpr unsigned char pickerBytesLnp[] = { 0x33, 0xFF, 0xE8, 0x57, 0x90, 0x1D, 0x00 };
	constexpr unsigned char pickerTailBytes[] = { 0x8B, 0x4D, 0x10, 0x85, 0xC9, 0x74, 0x07 };
	const auto pickerCompletion = GameVersion::CheckedSite("PROFILE",
		{ "profile picker completion", 0x0068A0E2, 0x0028AE72 },
		GameVersion::IsLearnAndPlay() ? pickerBytesLnp : pickerBytes2022, nullptr, sizeof(pickerBytes2022));
	pickerCompletionTail = GameVersion::CheckedSite("PROFILE",
		{ "profile picker completion tail", 0x0068A1C2, 0x0028AF52 },
		pickerTailBytes, nullptr, sizeof(pickerTailBytes));
	if (!pickerCompletion || !pickerCompletionTail) {
		MemUtil::FailBootPatchBundle();
		return;
	}

	// The hooked relative call is replayed from the thunk.
	int callOffset = 0;
	if (!MemUtil::TryRead(pickerCompletion + 3, callOffset)) {
		MemUtil::FailBootPatchBundle();
		return;
	}
	pickerCompletionReturn = pickerCompletion + sizeof(pickerBytes2022);
	pickerCompletionCall = pickerCompletionReturn + callOffset;
	MemUtil::PlaceHook(reinterpret_cast<void*>(pickerCompletion + 2),
		reinterpret_cast<void*>(&PickerCompletionThunk), sizeof(pickerBytes2022) - 2);
	MemUtil::PlaceHook(reinterpret_cast<void*>(signInFlowCompleteCall),
		reinterpret_cast<void*>(&CompleteProfileSignIn), sizeof(completeBytes));
	MemUtil::PlaceHook(reinterpret_cast<void*>(armWarning),
		reinterpret_cast<void*>(&SignInCompleteThunk), sizeof(armWarningBytes));
	LOG_INFO("(PROFILE) Profile completion staged independently of Ultrafast Load" << std::endl);
}

void NativeBegin::Install() {
	if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay()) {
		LOG_WARNING("(NATIVE BEGIN) Not installed: the executable is not a supported build" << std::endl);
		return;
	}
	LOG_INFO("(NATIVE BEGIN) Begin starts from the "
		<< (GameVersion::IsSeptember2022() ? "hidden title (0x11) or the input-ready title (0x12)" : "input-ready title (0x12) only")
		<< std::endl);
	titleVtable = Offsets::startupTitleVtable;
	titleTickSlot = titleVtable + 0x18;
	titleTick = Offsets::startupTitleTick;
	connectSingleton = Offsets::startupConnectSingleton;
	connectVtable = Offsets::startupConnectVtable;
	connectBeginSlot = connectVtable + 0x7C;
	connectBegin = Offsets::startupConnectBegin;
	uintptr_t tick = 0;
	if (!Read(titleTickSlot, tick) || tick != titleTick || !MemUtil::MatchesBytes(connectBeginSlot, std::span<const unsigned char>(
		reinterpret_cast<const unsigned char*>(&connectBegin), sizeof(connectBegin)))) {
		MemUtil::FailBootPatchBundle();
		LOG_WARNING("(NATIVE BEGIN) Not installed: the title's Tick or the connect service did not match" << std::endl);
		return;
	}
	const uintptr_t hook = reinterpret_cast<uintptr_t>(&TitleTick);
	MemUtil::PatchAdr(reinterpret_cast<LPVOID>(titleTickSlot), &hook, sizeof(hook));
	LOG_INFO("(NATIVE BEGIN) Automatic Begin staged" << std::endl);
}
