#include "../stdafx.h"
#include "DisconnectedTunerMod.hpp"
#include "../EngineString.hpp"
#include "../GameJson.hpp"
#include "../TuningPromptPolicy.hpp"

#include <atomic>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::GameVersion::Site;

namespace {
	constexpr char kEnabled[] = "DisconnectedTunerEnabled";
	constexpr char kTag[] = "DISCONNECTED TUNER";

	// Game functions the hooks call or check.
	// No arguments; returns whether every player in the session is set to Disconnected.
	constexpr Site kAllDisconnected{ "all players disconnected", 0x00863FD0, 0x464050 };
	// EAX = player; returns AL = whether the player's next song needs the pre-song tuner. False when disconnected.
	constexpr Site kNeedsTuner{ "needs tuner", 0x00645640, 0x2464B0 };
	// EAX = player, EDI = out reference; the player's tuning for the song about to start.
	constexpr Site kCurrentTuning{ "current tuning", 0x005B6340, 0x1B7880 };
	// The player's instrument class: the player is on the stack in one build and in ECX in the other.
	constexpr Site kInstrument{ "instrument", 0x00594190, 0x195620 };
	// EAX = stage id string, ECX = out controller id string, [ESP+4] = out alias string; returns 1 on success.
	constexpr Site kResolveStage{ "resolve stage", 0x005D1E90, 0x1D3070 };
	// Takes the tuner on the stack and pops it; starts the tuner at its capo step.
	constexpr Site kStartCapoStep{ "start capo step", 0x005AFCF0, 0x1B1210 };

	// Prologue bytes that pin down the calls above. The current-tuning bytes include its call to the instrument lookup.
	constexpr std::uint8_t kCurrentTuningSeptember[]{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14, 0x56, 0x8B, 0xF0, 0x56, 0xE8,
		0x41, 0xDE, 0xFD, 0xFF };
	constexpr std::uint8_t kCurrentTuningLearnAndPlay[]{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14, 0x56, 0x8B, 0xF0, 0x8B, 0xCE,
		0xE8, 0x90, 0xDD, 0xFD, 0xFF };
	constexpr std::uint8_t kResolveStagePrologue[]{ 0x55, 0x8B, 0xEC, 0x53, 0x8B, 0x5D, 0x08, 0x56, 0x8D, 0x50, 0x10,
		0x8B, 0xF1 };
	constexpr std::uint8_t kStartCapoStepPrologue[]{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x68 };

	// Calls to the "needs tuner" check: Learn a Song's song options and Nonstop Play's start. September's Nonstop Play
	// inlines the first player's check, which is covered by kNonstopFirstPlayer below.
	constexpr Site kNeedsTunerCalls[]{
		{ "song options first player", 0x00643D1E, 0x244A61 },
		{ "song options second player", 0x00643DDA, 0x244B1D },
		{ "nonstop first player", 0, 0x273C0D },
		{ "nonstop second player", 0x00672FDC, 0x273D19 },
	};
	// Calls to the disconnected check that decide whether the tuning dialog opens.
	constexpr Site kDialogGateCalls[]{
		{ "tuning dialog", 0x00629E5E, 0x22AB2E },
		{ "nonstop dialog gate", 0x0067317E, 0x273EAE },
	};

	// Jump sites. Each replays the bytes it replaces and returns to the instruction after them.
	struct JumpSite {
		Site site;
		std::array<std::uint8_t, 9> bytes;
		std::size_t length;
	};
	// September's Nonstop Play, where its inlined first-player check has stored its answer at [EBP-0x65].
	constexpr JumpSite kNonstopFirstPlayer{ { "nonstop first player result", 0x00672ED7, 0 },
		{ 0x32, 0xDB, 0x83, 0x3D, 0x90, 0x4E, 0x37, 0x01, 0x00 }, 9 };
	// Learn a Song's song options, when the tuning dialog was confirmed. EBX = the menu.
	constexpr JumpSite kSongOptionsAnswer{ { "song options answer", 0x0063E5E7, 0x23F377 },
		{ 0x8B, 0xB3, 0xB8, 0x04, 0x00, 0x00 }, 6 };
	// Nonstop Play, when the tuning dialog was confirmed. EBX = the menu.
	constexpr JumpSite kNonstopAnswer{ { "nonstop answer", 0x00672BDE, 0x2739DE },
		{ 0xC6, 0x83, 0x38, 0x05, 0x00, 0x00, 0x01 }, 7 };
	// The tuner records a player as done (finished or skipped). EAX = player.
	constexpr JumpSite kTunerDone{ { "tuner done", 0x0042A000, 0x2A2C0 },
		{ 0x55, 0x8B, 0xEC, 0x51, 0x53 }, 5 };
	// The tuner picks its first step. ESI = the tuner.
	constexpr JumpSite kTunerFirstStep{ { "tuner first step", 0x005AE964, 0x1AFE84 },
		{ 0x8B, 0x46, 0x14, 0x83, 0xE8, 0x00 }, 6 };
	// The single-player and two-player tuners' calibration entries; both take the menu on the stack and pop it.
	constexpr JumpSite kCalibrate{ { "tuner calibrate", 0x0073FB00, 0x340550 },
		{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x48 }, 6 };
	constexpr JumpSite kCalibrateTwoPlayer{ { "two-player tuner calibrate", 0x00744200, 0x344C60 },
		{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x48 }, 6 };

	// The tuning dialog's name and text are pushed as (end, start) pointer pairs. These point them at a yes/no dialog
	// the game already has and at our question.
	constexpr char kDialogName[] = "RS2FirstTimeInputModeCalibrationInvite";
	constexpr char kQuestion[] = "Do you want to tune your instrument for this song? Choose Not now if it is already in tune.";
	constexpr char kCapoQuestion[] = "Do you want to tune your instrument and put on the capo for this song? Choose Not now if "
		"it is already set.";
	constexpr char kTwoPlayerQuestion[] = "Do you want to tune your instruments for this song? Choose Not now if they are "
		"already in tune.";

	enum class Text { Name, Question, CapoQuestion, TwoPlayerQuestion };
	struct TextPush {
		Site site;
		Site original;
		Text text;
		bool end;
	};
	constexpr TextPush kTextPushes[]{
		{ { "two-player text end", 0x00629F1B, 0x22ABEB }, { "", 0x011B34CD, 0xDB4D3D }, Text::TwoPlayerQuestion, true },
		{ { "two-player text start", 0x00629F23, 0x22ABF3 }, { "", 0x011B33C0, 0xDB4C30 }, Text::TwoPlayerQuestion, false },
		{ { "two-player name end", 0x00629FF1, 0x22ACC1 }, { "", 0x011B34ED, 0xDB4D5D }, Text::Name, true },
		{ { "two-player name start", 0x00629FFC, 0x22ACCC }, { "", 0x011B34D0, 0xDB4D40 }, Text::Name, false },
		{ { "capo text end", 0x0062A0FB, 0x22ADCB }, { "", 0x011B3600, 0xDB4E70 }, Text::CapoQuestion, true },
		{ { "capo text start", 0x0062A106, 0x22ADD6 }, { "", 0x011B34F0, 0xDB4D60 }, Text::CapoQuestion, false },
		{ { "text end", 0x0062A197, 0x22AE67 }, { "", 0x011B36ED, 0xDB4F5D }, Text::Question, true },
		{ { "text start", 0x0062A19C, 0x22AE6C }, { "", 0x011B3608, 0xDB4E78 }, Text::Question, false },
		{ { "name end", 0x0062A245, 0x22AF15 }, { "", 0x011B370B, 0xDB4F7B }, Text::Name, true },
		{ { "name start", 0x0062A24D, 0x22AF1D }, { "", 0x011B36F0, 0xDB4F60 }, Text::Name, false },
	};

	std::string_view TextFor(Text text) {
		switch (text) {
		case Text::Name: return kDialogName;
		case Text::Question: return kQuestion;
		case Text::CapoQuestion: return kCapoQuestion;
		default: return kTwoPlayerQuestion;
		}
	}

	// Menu fields.
	constexpr std::uintptr_t kSongOptionsDialog = 0x4B8;
	constexpr std::uintptr_t kSongOptionsControllerId = 0x3AC;
	constexpr std::uintptr_t kSongOptionsStageAlias = 0x3C4;
	constexpr std::uintptr_t kNonstopDialog = 0x534;
	constexpr std::uintptr_t kDialogResult = 0x28;
	constexpr std::uintptr_t kTunerCapoFret = 0x68;
	constexpr int kNonstopNeedsTunerSlot = -0x65;
	constexpr std::uintptr_t kSlotRelease = 4;

	// The Learn a Song stages a "Not now" plays instead of the tuner.
	constexpr char kSongStage[] = "LearnASong_Game";
	constexpr char kTwoPlayerSongStage[] = "Split_Game";

	// Filled at install and read by the hooks, which all run on the game's UI thread.
	struct Addresses {
		std::uintptr_t allDisconnected = 0;
		std::uintptr_t needsTuner = 0;
		std::uintptr_t currentTuning = 0;
		std::uintptr_t instrument = 0;
		std::uintptr_t resolveStage = 0;
		std::uintptr_t startCapoStep = 0;
		std::uintptr_t nonstopFirstPlayerResume = 0;
		std::uintptr_t songOptionsAnswerResume = 0;
		std::uintptr_t nonstopAnswerResume = 0;
		std::uintptr_t tunerDoneResume = 0;
		std::uintptr_t tunerFirstStepResume = 0;
		std::uintptr_t calibrateResume = 0;
		std::uintptr_t calibrateTwoPlayerResume = 0;
		// September only: the session object the replaced compare reads.
		std::uintptr_t sessionSlot = 0x01374E90;
	};
	Addresses addresses{};
	std::atomic<bool> active = false;
	TuningPromptPolicy::PromptState prompt{};

	// Game calls. Each register-convention call goes through a small thunk; a fault in the game's code reads as "no".
	__declspec(naked) void __cdecl CallCurrentTuning(std::uintptr_t /*function*/, int /*player*/, std::uintptr_t* /*out*/) {
		__asm {
			push ebx
			push esi
			push edi
			mov eax, [esp + 20]
			mov edi, [esp + 24]
			call dword ptr [esp + 16]
			pop edi
			pop esi
			pop ebx
			ret
		}
	}

	// Passing the player both on the stack and in ECX works for either build; the caller cleans up in both.
	__declspec(naked) int __cdecl CallInstrument(std::uintptr_t /*function*/, int /*player*/) {
		__asm {
			mov ecx, [esp + 8]
			push ecx
			call dword ptr [esp + 8]
			add esp, 4
			ret
		}
	}

	__declspec(naked) int __cdecl CallResolveStage(std::uintptr_t /*function*/, const EngineString* /*stage*/,
		std::uintptr_t /*controllerId*/, std::uintptr_t /*alias*/) {
		__asm {
			push ebx
			push esi
			push edi
			mov eax, [esp + 20]
			mov ecx, [esp + 24]
			push dword ptr [esp + 28]
			call dword ptr [esp + 20]
			pop edi
			pop esi
			pop ebx
			ret
		}
	}

	using NoArgumentFn = int(__cdecl*)();
	using ReleaseFn = void(__fastcall*)(std::uintptr_t self, void* edx);

	bool AllDisconnected() {
		__try {
			return (reinterpret_cast<NoArgumentFn>(addresses.allDisconnected)() & 0xFF) != 0;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	std::uintptr_t CurrentTuning(int player) {
		std::uintptr_t tuning = 0;
		__try {
			CallCurrentTuning(addresses.currentTuning, player, &tuning);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return 0;
		}
		return tuning;
	}

	int Instrument(int player) {
		__try {
			return CallInstrument(addresses.instrument, player) & 0xFF;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return -1;
		}
	}

	void Release(std::uintptr_t object) {
		const auto release = reinterpret_cast<ReleaseFn>(GameJson::Slot(object, kSlotRelease));
		if (!release)
			return;
		__try {
			release(object, nullptr);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	bool ReadKey(int player, TuningPromptPolicy::TuningKey& key) {
		const std::uintptr_t tuning = CurrentTuning(player);
		if (!tuning)
			return false;

		const bool read = GameJson::ReadStringOffsets(tuning, key.offsets);
		GameJson::ReadInt(tuning, "CapoFret", key.capo);
		GameJson::ReadInt(tuning, "CentOffset", key.cents);
		Release(tuning);
		key.instrument = Instrument(player);
		return read;
	}

	// The "needs tuner" answer for a player, or -1 to let the game answer.
	int __cdecl NeedsTunerAnswer(int player) {
		if (!active.load(std::memory_order_acquire) || player < 0 || player > 1 || !AllDisconnected())
			return -1;

		TuningPromptPolicy::TuningKey key{};
		if (!ReadKey(player, key)) {
			prompt.NotAsking(static_cast<std::size_t>(player));
			return -1;
		}
		return prompt.Observe(static_cast<std::size_t>(player), key) ? 1 : 0;
	}

	// The tuning dialog opens only for a player who hasn't handled the song's tuning.
	int __cdecl DialogAllowed() {
		return !active.load(std::memory_order_acquire) || prompt.AnyPending() ? 1 : 0;
	}

	void __stdcall NonstopFirstPlayer(std::uintptr_t ebp) {
		const int answer = NeedsTunerAnswer(0);
		if (answer >= 0)
			*reinterpret_cast<std::uint8_t*>(ebp + kNonstopNeedsTunerSlot) = static_cast<std::uint8_t>(answer);
	}

	// The dialog's chosen item: 0 = "Yes", 1 = "Not now", -1 = unreadable.
	int DialogChoice(std::uintptr_t dialog) {
		const std::uintptr_t result = dialog + kDialogResult;
		EngineString text{};
		if (!dialog || !MemUtil::TryRead(result, text))
			return -1;

		const bool inline_ = text.endOfStorage == reinterpret_cast<char*>(result + offsetof(EngineString, finish));
		const std::uintptr_t start = inline_ ? result : reinterpret_cast<std::uintptr_t>(text.data);
		const std::uintptr_t end = reinterpret_cast<std::uintptr_t>(text.finish);
		char first = 0;
		if (!start || end != start + 1 || !MemUtil::TryRead(start, first))
			return -1;
		return first == '0' ? 0 : first == '1' ? 1 : -1;
	}

	// A stage id the stage lookup can read: its text lives outside the object, like a long string's.
	EngineString stageId{};

	void PlayWithoutTuner(std::uintptr_t menu) {
		const std::string_view stage = prompt.SecondPlayerChecked() ? kTwoPlayerSongStage : kSongStage;
		stageId.data = const_cast<char*>(stage.data());
		stageId.finish = stageId.data + stage.size();
		stageId.endOfStorage = stageId.finish + 1;
		__try {
			CallResolveStage(addresses.resolveStage, &stageId, menu + kSongOptionsControllerId,
				menu + kSongOptionsStageAlias);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	bool Answer(std::uintptr_t dialog) {
		if (!active.load(std::memory_order_acquire) || !prompt.AnyPending())
			return false;

		switch (DialogChoice(dialog)) {
		case 0:
			prompt.Accept();
			return false;
		case 1:
			prompt.Decline();
			return true;
		default:
			return false;
		}
	}

	void __stdcall SongOptionsAnswered(std::uintptr_t menu) {
		std::uintptr_t dialog = 0;
		if (MemUtil::TryRead(menu + kSongOptionsDialog, dialog) && Answer(dialog))
			PlayWithoutTuner(menu);
	}

	// Nonstop Play starts again after the dialog and asks the "needs tuner" check again, which now has the answer.
	void __stdcall NonstopAnswered(std::uintptr_t menu) {
		std::uintptr_t dialog = 0;
		if (MemUtil::TryRead(menu + kNonstopDialog, dialog))
			Answer(dialog);
	}

	void __stdcall TunerDone(int player) {
		if (active.load(std::memory_order_acquire) && player >= 0 && player <= 1)
			prompt.TunerFinished(static_cast<std::size_t>(player));
	}

	int __stdcall StartAtCapoStep(std::uintptr_t tuner) {
		int capo = 0;
		return active.load(std::memory_order_acquire) && MemUtil::TryRead(tuner + kTunerCapoFret, capo) && capo > 0
			&& AllDisconnected() ? 1 : 0;
	}

	int __cdecl BlockCalibration() {
		return active.load(std::memory_order_acquire) && AllDisconnected() ? 1 : 0;
	}

	// Replaces calls to the "needs tuner" check. EAX = player, AL = answer.
	__declspec(naked) void NeedsTunerStub() {
		__asm {
			push edx
			push ecx
			push eax
			call NeedsTunerAnswer
			cmp eax, -1
			je original
			add esp, 4
			pop ecx
			pop edx
			ret
		original:
			pop eax
			pop ecx
			pop edx
			jmp dword ptr [addresses.needsTuner]
		}
	}

	// Replaces calls to the disconnected check in front of the tuning dialog.
	__declspec(naked) void DialogGateStub() {
		__asm {
			call dword ptr [addresses.allDisconnected]
			test al, al
			jz done
			call DialogAllowed
		done:
			ret
		}
	}

	__declspec(naked) void NonstopFirstPlayerStub() {
		__asm {
			pushad
			push ebp
			call NonstopFirstPlayer
			popad
			xor bl, bl
			push eax
			mov eax, [addresses.sessionSlot]
			cmp dword ptr [eax], 0
			pop eax
			jmp dword ptr [addresses.nonstopFirstPlayerResume]
		}
	}

	__declspec(naked) void SongOptionsAnswerStub() {
		__asm {
			pushad
			push ebx
			call SongOptionsAnswered
			popad
			mov esi, [ebx + 0x4B8]
			jmp dword ptr [addresses.songOptionsAnswerResume]
		}
	}

	__declspec(naked) void NonstopAnswerStub() {
		__asm {
			pushad
			push ebx
			call NonstopAnswered
			popad
			mov byte ptr [ebx + 0x538], 1
			jmp dword ptr [addresses.nonstopAnswerResume]
		}
	}

	__declspec(naked) void TunerDoneStub() {
		__asm {
			pushad
			push eax
			call TunerDone
			popad
			push ebp
			mov ebp, esp
			push ecx
			push ebx
			jmp dword ptr [addresses.tunerDoneResume]
		}
	}

	// At the capo step the tuner starts like the game's own move there after the first pass; the function then
	// returns the way its other branches do.
	__declspec(naked) void TunerFirstStepStub() {
		__asm {
			pushad
			push esi
			call StartAtCapoStep
			mov [esp + 28], eax
			popad
			test eax, eax
			jz normal
			push esi
			call dword ptr [addresses.startCapoStep]
			pop esi
			ret
		normal:
			mov eax, [esi + 0x14]
			sub eax, 0
			jmp dword ptr [addresses.tunerFirstStepResume]
		}
	}

	__declspec(naked) void CalibrateStub() {
		__asm {
			push ecx
			push edx
			push eax
			call BlockCalibration
			test eax, eax
			pop eax
			pop edx
			pop ecx
			jz run
			ret 4
		run:
			push ebp
			mov ebp, esp
			sub esp, 0x48
			jmp dword ptr [addresses.calibrateResume]
		}
	}

	__declspec(naked) void CalibrateTwoPlayerStub() {
		__asm {
			push ecx
			push edx
			push eax
			call BlockCalibration
			test eax, eax
			pop eax
			pop edx
			pop ecx
			jz run
			ret 4
		run:
			push ebp
			mov ebp, esp
			sub esp, 0x48
			jmp dword ptr [addresses.calibrateTwoPlayerResume]
		}
	}

	std::uintptr_t Checked(const Site& site, std::span<const std::uint8_t> bytes) {
		std::array<std::uint8_t, 24> mask{};
		mask.fill(0xFF);
		return GameVersion::CheckedSite(kTag, site, bytes.data(), mask.data(), bytes.size());
	}

	std::uintptr_t Required(std::uintptr_t address, const char* what) {
		if (!address)
			throw std::runtime_error(std::string("Disconnected tuner: ") + what + " did not match this game version");
		return address;
	}

	// Storage for the expected and replacement bytes of the text pushes, kept alive through Prepare.
	struct PushBytes {
		std::array<std::uint8_t, 5> expected{};
		std::array<std::uint8_t, 5> replacement{};
	};
	std::array<PushBytes, std::size(kTextPushes)> pushBytes{};

	std::unique_ptr<MemUtil::PreparedPatchSet> patches;

	void ResolveFunctions() {
		addresses.allDisconnected = Required(GameVersion::Resolve(kAllDisconnected), kAllDisconnected.name);
		addresses.needsTuner = Required(GameVersion::Resolve(kNeedsTuner), kNeedsTuner.name);

		const bool learnAndPlay = GameVersion::IsLearnAndPlay();
		addresses.currentTuning = Required(learnAndPlay
			? Checked(kCurrentTuning, kCurrentTuningLearnAndPlay) : Checked(kCurrentTuning, kCurrentTuningSeptember),
			kCurrentTuning.name);
		addresses.instrument = Required(GameVersion::Resolve(kInstrument), kInstrument.name);
		addresses.resolveStage = Required(Checked(kResolveStage, kResolveStagePrologue), kResolveStage.name);
		addresses.startCapoStep = Required(Checked(kStartCapoStep, kStartCapoStepPrologue), kStartCapoStep.name);
	}

	MemUtil::PreparedPatchRequest CallRequest(const Site& site, std::uintptr_t expected, void (*stub)()) {
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(site));
		request.kind = MemUtil::PreparedPatchKind::Call;
		request.expectedTarget = expected;
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(stub);
		request.length = 5;
		return request;
	}

	MemUtil::PreparedPatchRequest JumpRequest(const JumpSite& site, void (*stub)(), std::uintptr_t& resume) {
		const std::uintptr_t address = GameVersion::Resolve(site.site);
		resume = address ? address + site.length : 0;

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(address);
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = std::span<const std::uint8_t>(site.bytes.data(), site.length);
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(stub);
		request.length = site.length;
		return request;
	}

	MemUtil::PreparedPatchRequest PushRequest(std::size_t index) {
		const TextPush& push = kTextPushes[index];
		const std::string_view text = TextFor(push.text);
		const auto expected = static_cast<std::uint32_t>(GameVersion::Resolve(push.original));
		const auto replacement = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(text.data())
			+ (push.end ? text.size() : 0));

		PushBytes& bytes = pushBytes[index];
		bytes.expected[0] = 0x68;
		std::memcpy(bytes.expected.data() + 1, &expected, sizeof(expected));
		bytes.replacement[0] = 0x68;
		std::memcpy(bytes.replacement.data() + 1, &replacement, sizeof(replacement));

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(push.site));
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = bytes.expected;
		request.replacementBytes = bytes.replacement;
		request.length = bytes.replacement.size();
		return request;
	}

	void Install() {
		ResolveFunctions();

		std::vector<MemUtil::PreparedPatchRequest> requests;
		for (const Site& site : kNeedsTunerCalls) {
			if (GameVersion::Resolve(site))
				requests.push_back(CallRequest(site, addresses.needsTuner, &NeedsTunerStub));
		}
		for (const Site& site : kDialogGateCalls)
			requests.push_back(CallRequest(site, addresses.allDisconnected, &DialogGateStub));
		if (!GameVersion::IsLearnAndPlay())
			requests.push_back(JumpRequest(kNonstopFirstPlayer, &NonstopFirstPlayerStub, addresses.nonstopFirstPlayerResume));
		requests.push_back(JumpRequest(kSongOptionsAnswer, &SongOptionsAnswerStub, addresses.songOptionsAnswerResume));
		requests.push_back(JumpRequest(kNonstopAnswer, &NonstopAnswerStub, addresses.nonstopAnswerResume));
		requests.push_back(JumpRequest(kTunerDone, &TunerDoneStub, addresses.tunerDoneResume));
		requests.push_back(JumpRequest(kTunerFirstStep, &TunerFirstStepStub, addresses.tunerFirstStepResume));
		requests.push_back(JumpRequest(kCalibrate, &CalibrateStub, addresses.calibrateResume));
		requests.push_back(JumpRequest(kCalibrateTwoPlayer, &CalibrateTwoPlayerStub, addresses.calibrateTwoPlayerResume));
		for (std::size_t i = 0; i < std::size(kTextPushes); ++i)
			requests.push_back(PushRequest(i));

		for (const auto& request : requests) {
			if (!request.address)
				throw std::runtime_error("Disconnected tuner is not mapped for this game version");
		}

		prompt.Reset();
		auto prepared = std::make_unique<MemUtil::PreparedPatchSet>();
		active.store(true, std::memory_order_release);
		if (!prepared->Prepare(requests) || prepared->Commit() != MemUtil::PatchResult::Installed) {
			active.store(false, std::memory_order_release);
			prepared->Report("(DISCONNECTED TUNER) Install");
			throw std::runtime_error("Disconnected tuner could not be installed");
		}

		patches = std::move(prepared);
		LOG_INFO("(" << kTag << ") Installed at " << requests.size() << " sites" << std::endl);
	}

	void Restore() {
		if (!patches)
			return;

		active.store(false, std::memory_order_release);
		const auto result = patches->Rollback();
		if (result != MemUtil::PatchResult::Original) {
			patches->Report("(DISCONNECTED TUNER) Restore");
			return;
		}
		patches.reset();
		prompt.Reset();
		LOG_INFO("(" << kTag << ") Restored" << std::endl);
	}
}

SettingDefs DisconnectedTunerMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Ask to Tune in Disconnected Mode")
			.Default("off")
			.Hint("When playing in Disconnected mode, asks whether you want to tune before a song in a new tuning "
				"instead of always skipping the tuner. Answering \"Not now\", or leaving the tuner, isn't asked again "
				"for that tuning until the game restarts. Calibration is blocked in the tuner while disconnected.")
			.Heading(Framework::SettingHeading::Tuning),
	};
}

bool DisconnectedTunerMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void DisconnectedTunerMod::OnEnabled(ModContext&) {
	Install();
}

void DisconnectedTunerMod::OnDisabled(ModContext&) {
	Restore();
}

static Framework::ModRegistrar<DisconnectedTunerMod> _disconnectedTunerModReg;
