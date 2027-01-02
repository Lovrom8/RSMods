#include "../stdafx.h"
#include "MidiMod.hpp"
#include "Midi.hpp"
#include "RiffRepeater.hpp"
#include "../SongTuning.hpp"
#include "../SongSession.hpp"

#include <atomic>
#include <cmath>

using Framework::SettingDefs;
using Framework::SettingDef;
using Framework::Toggle;
using Framework::Numeric;
using Framework::Enum;
using Framework::String;
using Framework::ModContext;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Settings::When;
namespace Setting = Settings::Setting;

namespace {
	// Values are Midi::supportedPedals' index + 1; 0 is no pedal.
	std::vector<SettingDef::ValueLabel> TuningPedalLabels() {
		return {
			{ 0, "None" },
			{ 1, "Digitech Whammy DT" },
			{ 2, "Digitech Whammy Bass" },
			{ 5, "Digitech Whammy 4" },
			{ 3, "Digitech Whammy 5" },
			{ 4, "Software Pedal" },
		};
	}

	constexpr int kMinTuningOffset = -3;
	constexpr int kMaxTuningOffset = 12;
	constexpr auto kP2Channel = "MidiChannelP2";

	std::string PlayerKey(std::string_view key, unsigned seat) {
		std::string result(key);
		if (seat == 1)
			result += "P2";
		return result;
	}

	// The offset is semitones below E Standard. Named as the HUD names it, so the picker and the game agree.
	std::vector<SettingDef::ValueLabel> TuningOffsetLabels() {
		std::vector<SettingDef::ValueLabel> labels;
		for (int offset = kMinTuningOffset; offset <= kMaxTuningOffset; ++offset)
			labels.push_back({ offset, Midi::GetTuningOffsetName(offset) });

		return labels;
	}
}

SettingDefs MidiMod::Settings() const {
	SettingDefs defs{
		Toggle(Setting::AutoTuneForSong, "AutoTuneForSong", "Auto Tune For Song")
			.Hint("If you have a drop tuning pedal with a MIDI port, we will attempt to automatically tune.")
			.Heading(Framework::SettingHeading::Tuning),
		String(Setting::AutoTuneForSongDevice, "Auto Tune MIDI Output Device")
			.Hint("Select the MIDI device that goes to your drop tuning pedal.\nWe will send a signal to the pedal to try to automatically tune it.")
			.Ini("Toggle Switches", "AutoTuneForSongDevice")
			.ChoicesSource("MidiOutDevices")
			.WithVisibleWhen(Setting::AutoTuneForSong),
		String(Setting::MidiInDevice, "MIDI Input Device")
			.Hint("MIDI input device to listen to for tuning changes.")
			.Ini("Toggle Switches", "MidiInDevice")
			.ChoicesSource("MidiInDevices")
			.WithVisibleWhen(Setting::AutoTuneForSong),
		Enum(Setting::AutoTuneForSongWhen, "Auto Tune When")
			.Hint("Whether to auto-tune manually or automatically via the in-game tuner.")
			.Ini("Toggle Switches", "AutoTuneForSongWhen")
			.Choices({ "manual", "tuner" }, "manual")
			.WithVisibleWhen(Setting::AutoTuneForSong),
		Numeric(Setting::TuningPedal, "Tuning Pedal")
			.Hint("Which drop-tuning pedal you are using.")
			.Ini("Mod Settings", "TuningPedal")
			.Default("0")
			.Range(0, 5)
			.ValueLabels(TuningPedalLabels())
			.WithVisibleWhen(Setting::AutoTuneForSong),
		Numeric(Setting::TuningOffset, "Tuning Offset")
			.Hint("What tuning is your guitar / bass set to?\nWe can adjust how we auto tune based on what you specify here.\nThis value can be changed in game by setting the \"Change Tuning Offset\" keybind.\nPress the keybind to go down in tuning; hold Shift (or Control) while pressing it to go up.")
			.Ini("Mod Settings", "TuningOffset")
			.Default("0")
			.Range(kMinTuningOffset, kMaxTuningOffset)
			.ValueLabels(TuningOffsetLabels())
			.WithVisibleWhen(Setting::AutoTuneForSong),
		Toggle(Setting::ChordsMode, "ChordsMode", "Chords Mode")
			.Hint("Only for the Whammy 5 and the Whammy Bass: are you using the pedal in Chords Mode or Classic Mode?\nClassic Mode = unchecked, Chords Mode = checked.")
			.WithVisibleWhen(Setting::AutoTuneForSong),
		String(Setting::AutoTuneForSoftwareSemitoneSettings, "Software Semitone Settings")
			.Hint("How the Software Pedal sends drop-tuning changes: \"value at song end, PC or CC, channel from 0[, controller]\".")
			.Ini("Toggle Switches", "AutoTuneForSoftwareSemitoneSettings")
			.WithVisibleWhen(Setting::AutoTuneForSong)
			.EditedBy("SoftwarePedal"),
		String(Setting::AutoTuneForSoftwareSemitoneTriggers, "Software Semitone Triggers")
			.Hint("The value the Software Pedal sends for each pitch shift: \"shift value\" pairs, e.g. \"-2 30, -1 40\".")
			.Ini("Toggle Switches", "AutoTuneForSoftwareSemitoneTriggers")
			.WithVisibleWhen(Setting::AutoTuneForSong)
			.EditedBy("SoftwarePedal"),
		String(Setting::AutoTuneForSoftwareTrueTuningSettings, "Software True Tuning Settings")
			.Hint("How the Software Pedal sends true-tuning changes: \"value at song end, PC or CC, channel from 0[, controller]\".")
			.Ini("Toggle Switches", "AutoTuneForSoftwareTrueTuningSettings")
			.WithVisibleWhen(Setting::AutoTuneForSong)
			.EditedBy("SoftwarePedal"),
		String(Setting::AutoTuneForSoftwareTrueTuningTriggers, "Software True Tuning Triggers")
			.Hint("The value the Software Pedal sends for each song A pitch in whole Hz: \"hz value\" pairs, e.g. \"432 20\".")
			.Ini("Toggle Switches", "AutoTuneForSoftwareTrueTuningTriggers")
			.WithVisibleWhen(Setting::AutoTuneForSong)
			.EditedBy("SoftwarePedal"),
		SettingDef{
			"MidiCustomEditor",
			{ "Mod Settings", "MidiCustomEditor" },
			Framework::SettingType::String,
			"",
			"MIDI Setup",
			"Open the custom MIDI and pedal setup editor",
		}.WithEditor("Midi"),
		Framework::KeyBind(Setting::Key::TuningOffset, "Change Tuning Offset", "O"),
		Framework::KeyBind(Setting::Key::ManualMidiAutoTune, "Tune MIDI Pedal", ""),
	};
	const auto firstCount = defs.size();
	defs.reserve(firstCount * 2 + 2);
	for (size_t i = 0; i < firstCount; ++i) {
		auto second = defs[i];
		second.key += "P2";
		second.ini.name += "P2";
		second.label += " (Player 2)";
		if (second.visibleWhen)
			second.visibleWhen->key += "P2";
		if (second.key == "AutoTuneForSongP2") {
			second.hint = "Auto-tune Player 2 in local multiplayer.";
			second.def = "off";
		}
		if (second.type == Framework::SettingType::Key) {
			second.def.clear();
			second.listedUnder = "AutoTuneForSongP2";
		}
		if (second.editor == "Midi") {
			defs.push_back(std::move(second).WithEditor("MidiP2"));
			continue;
		}
		defs.push_back(std::move(second));
	}
	defs.push_back(Numeric(kP2Channel, "Hardware MIDI Channel (Player 2)")
		.Hint("From 0 to 15. Set the hardware pedal to receive on this channel. Software pedals use their mapping channels.")
		.Ini("Mod Settings", kP2Channel)
		.Default("0")
		.Range(0, 15)
		.WithVisibleWhen("AutoTuneForSongP2"));
	defs.push_back(Toggle("AutoTuneSkipDropTuner", "Skip Tuner for Standard & Drop")
		.Default("off")
		.Hint("Skips the pre-song tuner when moving between standard or drop tunings (including the first song after launch). Useful with a D-Tuna or Tone Vise.\nRequires \"Auto Tune When\" to be set to Tuner.")
		.WithVisibleWhen(Setting::AutoTuneForSong));
	return defs;
}

namespace {
	std::atomic<bool> gateActive = false;
	std::atomic<bool> skipDropTunings = false;
	std::atomic<bool> skippedTunerNeededLog = false;
	std::atomic<int> gateOffset = 0;
	std::atomic<unsigned> gateShifts = 0;
	std::atomic<bool> multiplayerFlow = false;

	// The game's functions, through their Detours trampolines.
	uintptr_t tuningDifferenceCheck = 0, referencePitchDifferenceCheck = 0, tunerNeeded = 0;
	uintptr_t tuningCompletedCheck = 0;
	MemUtil::PreparedPatchSet scoreAttackTunerSkip;

	using SongTuning::GameTuning;
	using SongTuning::ReadTuning;
	using SongTuning::kOctaveDownCents;

	bool IsOctaveReference(double cents) {
		return cents == 0.0 || cents == kOctaveDownCents;
	}

	MidiTuning::Tuning AsTuning(const GameTuning& tuning) {
		return { tuning.offsets, tuning.capo, IsOctaveReference(tuning.cents) };
	}

	bool ReadMove(unsigned player, GameTuning* previous, GameTuning* current) {
		if (!gateActive || player != 0 || multiplayerFlow || GameState::IsMultiplayer())
			return false;

		return ReadTuning(player, false, current) && ReadTuning(player, true, previous);
	}

	// Preserve the native result if the previous tuning is unknown or needs a manual change.
	bool __cdecl PedalPlaysTuningChange(unsigned player) {
		GameTuning previous, current;
		if (!ReadMove(player, &previous, &current))
			return false;

		return MidiTuning::PlaysTuningChange(skipDropTunings.load(std::memory_order_relaxed), AsTuning(previous),
			AsTuning(current), SongTuning::IsOnBassPath(), gateOffset.load(), gateShifts.load());
	}

	__declspec(naked) void TuningDifferenceCheck() {
		__asm {
			push ecx
			call dword ptr [tuningDifferenceCheck]
			pop ecx
			test al, al
			jz done
			push ecx
			call PedalPlaysTuningChange
			add esp, 4
			xor al, 1
		done:
			ret
		}
	}

	__declspec(naked) void ReferencePitchDifferenceCheck() {
		__asm {
			push eax
			call dword ptr [referencePitchDifferenceCheck]
			pop ecx
			test al, al
			jz done
			push ecx
			call PedalPlaysTuningChange
			add esp, 4
			xor al, 1
		done:
			ret
		}
	}

	bool __cdecl PedalSkipsTunerNeeded(unsigned player) {
		if (!skipDropTunings.load(std::memory_order_relaxed))
			return false;

		GameTuning previous, current;
		if (!ReadMove(player, &previous, &current))
			return false;

		if (!MidiTuning::SkipsPreSongTuner(true, AsTuning(previous), AsTuning(current), SongTuning::IsOnBassPath(),
			gateOffset.load(), gateShifts.load()))
			return false;

		skippedTunerNeededLog.store(true, std::memory_order_relaxed);
		return true;
	}

	__declspec(naked) void TunerNeeded() {
		__asm {
			push eax
			call dword ptr [tunerNeeded]
			pop ecx
			test al, al
			jz done
			push ecx
			call PedalSkipsTunerNeeded
			add esp, 4
			xor al, 1
			movzx eax, al
		done:
			ret
		}
	}

	bool MatchesTunerNeededPrologue(uintptr_t addr) {
		if (GameVersion::IsLearnAndPlay()) {
			static constexpr unsigned char prefix[] = { 0x56, 0x8B, 0xF0, 0x56, 0xE8 };
			static constexpr unsigned char suffix[] = { 0x83, 0xC4, 0x04, 0x3C, 0x02 };
			return MemUtil::MatchesBytes(addr, prefix) && MemUtil::MatchesBytes(addr + 9, suffix);
		}
		if (GameVersion::IsSeptember2022()) {
			static constexpr unsigned char prefix[] = { 0x56, 0x8B, 0xF0, 0xE8 };
			static constexpr unsigned char suffix[] = { 0x3C, 0x02 };
			return MemUtil::MatchesBytes(addr, prefix) && MemUtil::MatchesBytes(addr + 8, suffix);
		}
		return false;
	}

	// Score Attack checks the tuning inline instead of calling TunerNeeded. Its call to the game's tuning-completed
	// check, with the player in ESI, answers "completed" when the tuner would be skipped anyway.
	__declspec(naked) void ScoreAttackTuningCompleted() {
		__asm {
			push esi
			call dword ptr [tuningCompletedCheck]
			pop ecx
			test al, al
			jnz done
			push ecx
			call PedalSkipsTunerNeeded
			add esp, 4
		done:
			ret
		}
	}

	bool MatchesTuningCompletedCheck(uintptr_t addr) {
		if (GameVersion::IsLearnAndPlay()) {
			static constexpr unsigned char bytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x8B, 0xCE, 0xE8, 0xD3, 0xCD,
				0xFD, 0xFF, 0x89, 0x45, 0xF4 };
			return MemUtil::MatchesBytes(addr, bytes);
		}
		if (GameVersion::IsSeptember2022()) {
			static constexpr unsigned char bytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x56, 0xE8, 0x84, 0xCE, 0xFD,
				0xFF, 0x83, 0xC4, 0x04, 0x89, 0x45, 0xF4 };
			return MemUtil::MatchesBytes(addr, bytes);
		}
		return false;
	}

	// The call site byte-checks its whole call, so a mismatch writes nothing.
	void InstallScoreAttackTunerSkip() {
		const uintptr_t completed = Offsets::func_tuningCompletedCheck.GetValue();
		const uintptr_t site = Offsets::ptr_scoreAttackTuningCompletedCall.GetValue();
		if (!completed || !site) {
			LOG_WARNING("(MIDI) Score Attack tuner skip not installed: offsets not ported for this version" << std::endl);
			return;
		}
		if (!MatchesTuningCompletedCheck(completed)) {
			LOG_WARNING("(MIDI) Score Attack tuner skip not installed: unexpected bytes at the tuning-completed check" << std::endl);
			return;
		}

		tuningCompletedCheck = completed;
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(site);
		request.kind = MemUtil::PreparedPatchKind::Call;
		request.expectedTarget = completed;
		request.replacementTarget = reinterpret_cast<uintptr_t>(&ScoreAttackTuningCompleted);
		request.length = 5;

		if (scoreAttackTunerSkip.Prepare({ &request, 1 }))
			scoreAttackTunerSkip.Commit();
		scoreAttackTunerSkip.Report("(MIDI) Score Attack tuner skip");
	}

	// Stays in place once installed; with the gate off it answers exactly as the game would.
	void InstallTunerGate() {
		static bool attempted = false;
		if (std::exchange(attempted, true))
			return;

		const uintptr_t tuningChanged = Offsets::func_tuningDifferenceCheck.GetValue();
		const uintptr_t centsChanged = Offsets::func_referencePitchDifferenceCheck.GetValue();
		const uintptr_t current = Offsets::func_currentTuningGetter.GetValue();
		const uintptr_t previous = Offsets::func_previousTuningGetter.GetValue();
		if (!tuningChanged || !centsChanged || !current || !previous) {
			LOG_WARNING("(MIDI) Tuner skip not installed: offsets not ported for this version" << std::endl);
			return;
		}

		static constexpr unsigned char tuningChangedPrologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x2C, 0xA1 };
		static constexpr unsigned char centsChangedPrologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x56, 0x57 };
		using SongTuning::currentPrologue;
		static constexpr unsigned char previousPrologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x53, 0x56, 0x57, 0x8B, 0xF8 };
		if (!MemUtil::MatchesBytes(tuningChanged, tuningChangedPrologue) || !MemUtil::MatchesBytes(centsChanged, centsChangedPrologue) ||
			!MemUtil::MatchesBytes(current, currentPrologue) || !MemUtil::MatchesBytes(previous, previousPrologue)) {
			LOG_WARNING("(MIDI) Tuner skip not installed: unexpected bytes in the game's tuning checks" << std::endl);
			return;
		}

		// Both start PUSH EBP / MOV EBP,ESP / SUB ESP,imm8.
		constexpr size_t kStolenBytes = 6;
		const bool tuningHooked = MemUtil::InstallHook(tuningChanged, &TuningDifferenceCheck, kStolenBytes, tuningDifferenceCheck)
			== MemUtil::PatchResult::Installed;
		const bool centsHooked = tuningHooked
			&& MemUtil::InstallHook(centsChanged, &ReferencePitchDifferenceCheck, kStolenBytes, referencePitchDifferenceCheck)
				== MemUtil::PatchResult::Installed;
		if (!centsHooked) {
			LOG_ERROR("(MIDI) Tuner skip not installed: hooking the game's tuning checks failed" << std::endl);
			return;
		}

		LOG_INFO("(MIDI) Tuner skip installed" << std::endl);
		InstallScoreAttackTunerSkip();

		const uintptr_t tunerNeededAddr = Offsets::func_tunerNeeded.GetValue();
		if (!tunerNeededAddr) {
			LOG_WARNING("(MIDI) First-song tuner skip not installed: offset not ported for this version" << std::endl);
			return;
		}
		if (!MatchesTunerNeededPrologue(tunerNeededAddr)) {
			LOG_WARNING("(MIDI) First-song tuner skip not installed: unexpected bytes at the tuner-needed check" << std::endl);
			return;
		}

		// The size of the jump. The installer extends it to the end of the call it lands in.
		constexpr size_t kJumpLength = 5;
		const auto tunerNeededHook = MemUtil::InstallHook(tunerNeededAddr, &TunerNeeded, kJumpLength, tunerNeeded);
		if (tunerNeededHook != MemUtil::PatchResult::Installed) {
			LOG_WARNING("(MIDI) First-song tuner skip not installed: hooking the tuner-needed check failed" << std::endl);
			return;
		}
		LOG_INFO("(MIDI) First-song tuner skip installed" << std::endl);
	}
}

bool MidiMod::MultiplayerHere() const {
	const auto& menu = GameState::currentMenu;
	if (GameState::Menus::IsInMultiplayerTunerMenus())
		return true;

	if (MidiRouting::IsSplitGame(menu) || menu == "SessionMode_PauseGameMP" || menu == "SplitDuet_Pause" || menu == "SplitH2H_Pause")
		return true;

	if (Contains(menu, GameState::sessionModes))
		return multiplayer || GameState::IsMultiplayer();

	if (Contains(menu, GameState::songModes)) {
		if (GameState::IsMultiplayer())
			return true;
		// The next setlist chart may not have built its session yet.
		return multiplayer && menu.starts_with("NonStopPlay_") && !SongSession::GetActiveGamePointer();
	}

	return multiplayer && MidiRouting::IsLaunchTransition(menu);
}

bool MidiMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::AutoTuneForSong) || (c.IsOn("AutoTuneForSongP2") && MultiplayerHere());
}

bool MidiMod::SeatAvailable(unsigned seat) const {
	return MidiRouting::SeatAvailable(seat, seats[0].enabled, seats[1].enabled, multiplayer);
}

std::vector<std::string_view> MidiMod::ClaimsExclusive() const {
	return { "tuning-controller" };
}

void MidiMod::OnInitialize(ModContext& c) {
	for (unsigned seat = 0; seat < seats.size(); ++seat) {
		c.Commands().BindSetting(
			PlayerKey(Setting::Key::TuningOffset, seat), KeyEdge::Up, Availability::Active,
			[this, seat](ModContext&, const KeyEvent& event) {
				auto& offset = seats[seat].pedal.tuningOffset;
				offset += (event.shift || event.control) ? -1 : 1;
				offset = std::clamp(offset, kMinTuningOffset, kMaxTuningOffset);
				RefreshGate();
				LOG_INFO("(MIDI) Player " << seat + 1 << " tuning offset: " << offset << std::endl);
			},
			[this, seat](const ModContext&, const KeyEvent&) {
				return SeatAvailable(seat) && (seat == 0 || MultiplayerHere());
			});

		c.Commands().BindSetting(
			PlayerKey(Setting::Key::ManualMidiAutoTune, seat), KeyEdge::Up, Availability::Active,
			[this, seat](ModContext&, const KeyEvent&) {
				seats[seat].attempt.manualRequested = true;
			},
			[this, seat](const ModContext&, const KeyEvent&) {
				const bool canRequest = GameState::Menus::IsInTuningMenus() ||
					(seat == 1 && MidiRouting::IsPlayingSong(GameState::currentMenu));
				const bool hasOutput = seat == 0 || (MultiplayerHere() && !sharedChannel);
				return SeatAvailable(seat) && hasOutput && !seats[seat].automatic && canRequest;
			});
	}

	c.Menu().Register("midi", "MIDI", 10, [this] { DrawMenu(); });
}

void MidiMod::OnSettingsChanged(ModContext& c) {
	if (!active)
		return;
	if (c.IsOn(Setting::AutoTuneForSong))
		InstallTunerGate();

	Midi::RequestDeviceScan();

	for (unsigned index = 0; index < seats.size(); ++index) {
		auto& seat = seats[index];
		const auto key = [index](std::string_view name) { return PlayerKey(name, index); };
		const Midi::Setup setup{
			c.Value(key(Setting::AutoTuneForSongDevice)),
			c.Value(key(Setting::MidiInDevice)),
			c.IsOn(key(Setting::ChordsMode)),
			c.Int(key(Setting::TuningPedal)),
			index == 1 ? c.Int(kP2Channel) : 0,
			c.Value(key(Setting::AutoTuneForSoftwareSemitoneSettings)),
			c.Value(key(Setting::AutoTuneForSoftwareSemitoneTriggers)),
			c.Value(key(Setting::AutoTuneForSoftwareTrueTuningSettings)),
			c.Value(key(Setting::AutoTuneForSoftwareTrueTuningTriggers)),
		};

		const bool enabled = c.IsOn(key(Setting::AutoTuneForSong));
		if (setup != seat.setup || enabled != seat.enabled) {
			FinishSong(seat);
			seat.setup = setup;
			seat.pedal = Midi::Player{};
			seat.pedal.seat = static_cast<int>(index);
		}
		seat.enabled = enabled;
		seat.automatic = c.When(key(Setting::AutoTuneForSongWhen)) == When::Tuner;
		seat.pedal.tuningOffset = c.Int(key(Setting::TuningOffset));
		seat.showOffset = Settings::GetKeyBind(key(Setting::Key::TuningOffset)) != 0;
	}

	skipDropTunings = c.IsOn("AutoTuneSkipDropTuner");
	ApplyDeviceSnapshot();
}

void MidiMod::ApplyDeviceSnapshot() {
	appliedDeviceGen = Midi::GetDeviceSnapshotGeneration();
	debugDevices.store(Midi::GetOutputDevices());

	for (unsigned index = 0; index < seats.size(); ++index) {
		auto& seat = seats[index];
		const int savedOffset = seat.pedal.tuningOffset;
		Midi::Player configured;
		Midi::Configure(configured, seat.setup, index == 0);
		configured.seat = static_cast<int>(index);
		configured.tuningOffset = savedOffset;

		const bool outputChanged = configured.output != seat.pedal.output || configured.outputName != seat.pedal.outputName;
		if (outputChanged || !seat.pedal.pedal.autoTuneFunction) {
			FinishSong(seat);
			seat.pedal = std::move(configured);
		}
		seat.inputPort = Midi::FindInput(seat.setup.input, index == 0);
	}

	const bool overlap = seats[0].enabled && Midi::OutputsOverlap(seats[0].pedal, seats[1].pedal);
	if (overlap && seats[1].enabled) {
		FinishSong(seats[1]);
		if (!sharedChannel)
			LOG_WARNING("(MIDI) Player 2 output overlaps Player 1. Choose a different port or MIDI channel." << std::endl);
	}
	sharedChannel = overlap && seats[1].enabled;
	RefreshGate();
}

void MidiMod::RefreshGate() {
	const auto& first = seats[0];
	unsigned shifts = 0;
	for (int shift = -12; shift <= 12; ++shift)
		if (Midi::CanSendShift(first.pedal, shift))
			shifts |= 1u << (shift + 12);
	gateOffset = first.pedal.tuningOffset;
	gateShifts = shifts;
	gateActive = active && first.enabled && first.automatic && first.pedal.output >= 0 && first.pedal.pedal.supportsDropTuning;
}

void MidiMod::OnEnabled(ModContext& c) {
	multiplayerFlow = MidiTuning::IsMultiplayerFlow(GameState::currentMenu, false);
	active = true;
	OnSettingsChanged(c);
}

namespace {
	// The same conditions as the RR Speed Change key.
	bool ControllerSetsSpeed(const ModContext& c) {
		const bool enabled = c.IsOn(Setting::MidiSongSpeed) && c.IsOn(Setting::RRSpeedAboveOneHundred);
		const bool inSong = c.phase == Framework::GamePhase::Song && GameState::Menus::IsInModesWithAllowedFastRiffRepeater();
		return enabled && inSong && RiffRepeater::loggedCurrentSongID;
	}
}

void MidiMod::OnTick(ModContext& c) {
	if (c.phase == Framework::GamePhase::Loading)
		return;

	if (skippedTunerNeededLog.exchange(false, std::memory_order_relaxed))
		LOG_INFO("(MIDI) Skipped pre-song tuner for Standard/Drop tuning" << std::endl);

	const auto& menu = GameState::currentMenu;
	if (Midi::GetDeviceSnapshotGeneration() != appliedDeviceGen)
		ApplyDeviceSnapshot();
	multiplayer = MultiplayerHere();
	multiplayerFlow = MidiTuning::IsMultiplayerFlow(menu, multiplayerFlow.load());
	UpdateInputs();
	Midi::ProcessMidiInputEvents(ControllerSetsSpeed(c));
	for (unsigned index = 0; index < seats.size(); ++index) {
		const auto generation = seats[index].pedal.attemptGeneration;
		if (Midi::ConsumeOutputFailure(static_cast<int>(index), generation) && seats[index].pedal.tuned) {
			auto& pedal = seats[index].pedal;
			pedal.tuned = false;
			pedal.sentSemitoneInThisSong = false;
			pedal.sentTrueTuningInThisSong = false;
			pedal.lastPC = 666;
			pedal.lastCC = 0;
			pedal.lastDropPC = 0;
			LOG_WARNING("(MIDI) Player " << index + 1 << " output send failed on worker; resetting tuned state" << std::endl);
		}
	}
	SendDebugMessages();

	const bool tuner = GameState::Menus::IsInPreSongTuner();
	const bool playing = MidiRouting::IsPlayingSong(menu);
	if (menu.starts_with("NonStopPlay_"))
		nonstop = true;
	else if (menu == "LearnASong_Game" || menu == "ScoreAttack_Game" ||
		(c.phase != Framework::GamePhase::Song && !tuner && !MidiRouting::IsLaunchTransition(menu)))
		nonstop = false;
	for (unsigned index = 0; index < seats.size(); ++index) {
		auto& seat = seats[index];
		if (!SeatAvailable(index) || (index == 1 && sharedChannel)) {
			FinishSong(seat);
			continue;
		}

		if (tuner) {
			if (!wasInTuner && seat.song.chart) {
				const bool manualRequested = seat.attempt.manualRequested;
				FinishSong(seat);
				seat.attempt.manualRequested = manualRequested;
			}
			AutoTuneInTuner(c, index);
		}
		else if (playing) {
			if (seat.attempt.tunerUntil && !seat.pedal.tuned)
				seat.attempt.tunerFailed = true;
			seat.attempt.tunerUntil.reset();
			AutoTuneInSong(c, index);
		}
		else if (c.phase != Framework::GamePhase::Song && menu != "SessionMode_PauseGameMP" && !Contains(menu, GameState::sessionModes)
			&& !MidiRouting::IsLaunchTransition(menu)) {
			FinishSong(seat);
		}
	}

	wasInTuner = tuner || (wasInTuner && MidiRouting::IsLaunchTransition(menu));
	PublishHud(c);
}

void MidiMod::AutoTuneInTuner(ModContext& c, unsigned index) {
	auto& seat = seats[index];
	// Session Mode has no song chart to process a manual request later.
	const bool manualSession = seat.attempt.manualRequested && GameState::currentMenu.starts_with("SessionMode_");
	if ((!seat.automatic && !manualSession) || seat.pedal.tuned || seat.attempt.tunerFailed
		|| Midi::HasPendingRevert(static_cast<int>(index)))
		return;
	if (seat.pedal.output < 0 || !seat.pedal.pedal.supportsDropTuning) {
		if (index == 0 && !multiplayer)
			Midi::appliedTunerAutoTune = true;
		return;
	}

	const auto now = Clock::now();
	if (!seat.attempt.tunerUntil)
		seat.attempt.tunerUntil = now + TuningReadTime;

	if (Midi::TryTuningInTuner(seat.pedal, index, multiplayer)) {
		seat.attempt.tunerUntil.reset();
	}
	else if (now < *seat.attempt.tunerUntil) {
		c.RequestFastTick();
		return;
	}
	else {
		seat.attempt.tunerUntil.reset();
		seat.attempt.tunerFailed = true;
		LOG_WARNING("(MIDI) Player " << index + 1 << " tuner arrangement unavailable" << std::endl);
	}

	if (index == 0 && !multiplayer)
		Midi::appliedTunerAutoTune = true;
}

void MidiMod::AutoTuneInSong(ModContext& c, unsigned index) {
	auto& seat = seats[index];
	MidiRouting::SongIdentity current;
	current.player = SongSession::GetCurrentPlayerPointer(index);
	current.chart = SongSession::GetChart(index);
	if (!current.player || !current.chart)
		return;

	float seconds = 0.f;
	if (SongSession::TryGetSongTimeForPlayer(current.player, seconds))
		current.seconds = seconds;

	if (current.ChangedFrom(seat.song, nonstop)) {
		const bool manualRequested = seat.attempt.manualRequested;
		FinishSong(seat);
		seat.attempt.manualRequested = manualRequested;
	}
	seat.song = current;

	auto& attempt = seat.attempt;
	const bool requested = seat.automatic ? MidiTuning::AllowSongFallback(attempt.tunerFailed) : attempt.manualRequested;
	if (!requested || attempt.songAttempted || seat.pedal.tuned || seat.pedal.output < 0
		|| Midi::HasPendingRevert(static_cast<int>(index)))
		return;

	const auto now = Clock::now();
	if (!attempt.songAt)
		attempt.songAt = now + SongTuningSettleTime;

	if (now < *attempt.songAt)
		return;
	if (!Midi::AutomateTuning(seat.pedal, index, multiplayer)) {
		if (now < *attempt.songAt + TuningReadTime) {
			c.RequestFastTick();
			return;
		}
		LOG_WARNING("(MIDI) Player " << index + 1 << " song arrangement unavailable" << std::endl);
	}
	attempt.songAttempted = true;
	attempt.manualRequested = false;
}

void MidiMod::FinishSong(Seat& seat) {
	Midi::RevertAutomatedTuning(seat.pedal);
	if (seat.pedal.tuned) {
		const int seatIndex = seat.pedal.seat;
		const int offset = seat.pedal.tuningOffset;
		Midi::RetireFailedRevert(seat.pedal);
		seat.pedal = Midi::Player{};
		Midi::Configure(seat.pedal, seat.setup, seatIndex == 0);
		seat.pedal.seat = seatIndex;
		seat.pedal.tuningOffset = offset;
	}

	seat.attempt = {};
	seat.song = {};
}

void MidiMod::OnDisabled(ModContext&) {
	active = false;
	gateActive = false;
	skipDropTunings = false;
	skippedTunerNeededLog = false;
	multiplayer = false;
	wasInTuner = false;
	nonstop = false;
	for (auto& seat : seats)
		FinishSong(seat);
	StopMidiIn();
	Midi::CloseOutputs();
}

void MidiMod::OnShutdown(ModContext&) {
	desiredInputs = { -1, -1 };
	Midi::Shutdown();
}

void MidiMod::UpdateInputs() {
	const int first = SeatAvailable(0) ? seats[0].inputPort : -1;
	int second = SeatAvailable(1) ? seats[1].inputPort : -1;
	if (first == second)
		second = -1;

	const std::array desired{ first, second };
	if (desiredInputs == desired)
		return;

	desiredInputs = desired;
	Midi::SetDesiredInputPorts(desired);
}

void MidiMod::StopMidiIn() {
	desiredInputs = { -1, -1 };
	Midi::SetDesiredInputPorts(desiredInputs);
	Midi::ClearMidiInputEvents();
}

void MidiMod::PublishHud(ModContext& c) {
	const bool tuner = GameState::Menus::IsInTuningMenus();
	for (unsigned index = 0; index < seats.size(); ++index) {
		Framework::HudText snapshot;
		snapshot.visible = tuner && SeatAvailable(index) && seats[index].showOffset;
		if (snapshot.visible) {
			snapshot.text = index == 0 && !multiplayer ? "Auto Tune For: " : index == 0 ? "P1 Auto Tune For: " : "P2 Auto Tune For: ";
			snapshot.text += Midi::GetTuningOffsetName(seats[index].pedal.tuningOffset);
		}
		const auto id = index == 0 ? "autotune-tuning" : "autotune-tuning-p2";
		c.Hud().Set(id, { Framework::HudAnchor::TopTuning, static_cast<int>(index) }, std::move(snapshot));
	}
}

void MidiMod::SendDebugMessages() {
	const int program = debugProgram.exchange(-1);
	const int control = debugControl.exchange(-1);
	if (!seats[0].enabled || (program < 0 && control < 0))
		return;

	Midi::Player probe;
	probe.pedal = seats[0].pedal.pedal;
	if (program >= 0) {
		probe.output = program >> 7;
		Midi::SendProgramChange(probe, Midi::AsMidiByte(program & 127));
	}
	if (control >= 0) {
		probe.output = control >> 7;
		Midi::SendControlChange(probe, Midi::AsMidiByte(control & 127));
	}
}

void MidiMod::DrawMenu() {
	static int device = 0;
	static int program = 0;
	static int control = 0;
	const auto devices = debugDevices.load();
	if (!devices || devices->empty())
		return;

	if (static_cast<size_t>(device) >= devices->size())
		device = 0;
	if (ImGui::BeginCombo("MIDI devices", (*devices)[device].szPname)) {
		for (size_t i = 0; i < devices->size(); ++i) {
			if (ImGui::Selectable((*devices)[i].szPname, device == static_cast<int>(i)))
				device = static_cast<int>(i);
		}
		ImGui::EndCombo();
	}

	ImGui::SliderInt("Program Change", &program, 0, 127);
	ImGui::SliderInt("Control Change", &control, 0, 127);
	if (ImGui::Button("Send PC MIDI Message"))
		debugProgram.store((device << 7) | program);
	if (ImGui::Button("Send CC MIDI Message"))
		debugControl.store((device << 7) | control);
}

static Framework::ModRegistrar<MidiMod> _midiReg;
