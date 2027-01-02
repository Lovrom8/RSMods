#include "../stdafx.h"
#include "RiffRepeaterMod.hpp"
#include "../SongSession.hpp"
#include "../SongTimer.hpp"
#include "../SitePatchGroup.hpp"
#include "../VersioningStruct.h"
#include "ScoreAttackSpeedPolicy.hpp"
#include "VolumeControl.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <stdexcept>

using Framework::ModContext;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::GamePhase;
using Framework::HudText;
using Framework::HudAnchor;
using Framework::SettingDefs;
using Framework::Toggle;
using Framework::Numeric;
namespace Setting = Settings::Setting;

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;

	constexpr char kScoreAttackSpeedIntegrity[] = "RiffRepeaterScoreAttackSpeedIntegrity";
	constexpr std::uintptr_t kScoreAttackEligibilityOffset = 0x18B;
	constexpr auto kScoreAttackFinishBytes = MakeBytes(0x53, 0xE8, 0xEA, 0x18, 0x00, 0x00, 0x8B, 0x53, 0x10);

	std::atomic<bool> scoreAttackSpeedIntegrityEnabled{ true };
	std::atomic<bool> speedIntegrityLogPending{};
	PatchedSiteGroup scoreAttackFinishPatch("RIFF REPEATER");
	PatchedSiteGroup learnASongMasteryPatch("RIFF REPEATER");
	PatchedSiteGroup learnASongRestartPatch("RIFF REPEATER");

	bool IsLearnASongIntegrityMode() {
		return ScoreAttackSpeedPolicy::IsLearnASongRunMenu(GameState::currentMenu) &&
			GameState::Menus::IsInLearnASongModes();
	}

	void __cdecl InvalidateScoreAttackRun(std::uintptr_t scoringComponent) noexcept {
		const bool enabled = scoreAttackSpeedIntegrityEnabled.load(std::memory_order_relaxed);
		const bool speedChanged = RiffRepeater::HasSpeedIntegritySpeedChange();
		if (!enabled || !speedChanged)
			return;

		auto* eligible = reinterpret_cast<volatile std::uint8_t*>(scoringComponent + kScoreAttackEligibilityOffset);
		*eligible = 0;
		speedIntegrityLogPending.store(true, std::memory_order_relaxed);
	}

	bool __cdecl ShouldSkipLearnASongMastery(std::uintptr_t masteryComponent) noexcept {
		const bool enabled = scoreAttackSpeedIntegrityEnabled.load(std::memory_order_relaxed);
		if (!enabled)
			return false;

		const bool speedChanged = RiffRepeater::HasSpeedIntegritySpeedChange();
		const bool keepsEarlierSections = RiffRepeater::NeedsFullReplayAfterRestart()
			&& !SongSession::ScoredOnlySinceRestart(masteryComponent);
		if (!speedChanged && !keepsEarlierSections)
			return false;

		speedIntegrityLogPending.store(true, std::memory_order_relaxed);
		return true;
	}

	void __declspec(naked) ScoreAttackFinishHook() {
		__asm {
			pushfd
			pushad
			push ebx
			call InvalidateScoreAttackRun
			add esp, 4
			popad
			popfd
			push offset Offsets::ptr_scoreAttackSongEnd
			jmp MemUtil::JumpToVersioned
		}
	}

	void __declspec(naked) LearnASongMasteryHook() {
		__asm {
			pushfd
			pushad
			push esi
			call ShouldSkipLearnASongMastery
			add esp, 4
			test al, al
			jnz skipMastery
			popad
			popfd
			push esi
			mov ecx, offset Offsets::ptr_learnASongMasteryWriter
			call VersioningStruct<uintptr_t>::GetValue
			call eax
			push offset Offsets::ptr_learnASongMasteryResume
			jmp MemUtil::JumpToVersioned
		skipMastery:
			popad
			popfd
			push offset Offsets::ptr_learnASongMasteryResume
			jmp MemUtil::JumpToVersioned
		}
	}

	void __fastcall LearnASongRestartHook(void* pauseMenu, void* edx) {
		const auto restart = reinterpret_cast<void(__fastcall*)(void*, void*)>(Offsets::ptr_learnASongRestart.GetValue());
		restart(pauseMenu, edx);
		RiffRepeater::RestartSpeedIntegrityRun();
	}

	std::array<std::uint8_t, 9> ScoreAttackFinishReplacement(std::uintptr_t address) {
		auto replacement = kScoreAttackFinishBytes;
		const auto hookAddress = reinterpret_cast<std::uintptr_t>(&ScoreAttackFinishHook);
		const auto displacement = static_cast<std::uint32_t>(hookAddress - (address + 6));
		for (std::size_t index = 0; index < sizeof(displacement); ++index)
			replacement[index + 2] = static_cast<std::uint8_t>(displacement >> (index * 8));

		return replacement;
	}

	std::array<std::uint8_t, 8> LearnASongMasteryReplacement(std::uintptr_t address, std::array<std::uint8_t, 8> replacement) {
		const auto hookAddress = reinterpret_cast<std::uintptr_t>(&LearnASongMasteryHook);
		const auto displacement = static_cast<std::uint32_t>(hookAddress - (address + 5));
		replacement[0] = 0xE9;
		for (std::size_t index = 0; index < sizeof(displacement); ++index)
			replacement[index + 1] = static_cast<std::uint8_t>(displacement >> (index * 8));
		replacement[5] = 0x90;

		return replacement;
	}

	std::array<std::uint8_t, 9> LearnASongRestartReplacement(std::uintptr_t address, std::array<std::uint8_t, 9> replacement) {
		const auto hookAddress = reinterpret_cast<std::uintptr_t>(&LearnASongRestartHook);
		const auto displacement = static_cast<std::uint32_t>(hookAddress - (address + replacement.size()));
		for (std::size_t index = 0; index < sizeof(displacement); ++index)
			replacement[index + 5] = static_cast<std::uint8_t>(displacement >> (index * 8));

		return replacement;
	}

	// Installed during mod startup, before the game can enter a Score Attack run.
	void InstallScoreAttackFinishHook() {
		const std::uintptr_t address = Offsets::ptr_scoreAttackEligibilityCall.GetValue();
		if (!address) {
			LOG_WARNING("(RIFF REPEATER) Score Attack speed protection is not mapped on this executable" << std::endl);
			return;
		}

		const VersionedPattern<9> expected{
			ExactPattern(kScoreAttackFinishBytes),
			ExactPattern(kScoreAttackFinishBytes)
		};
		const auto site = MakeSite("Score Attack eligibility call", address, expected,
			ScoreAttackFinishReplacement(address));
		scoreAttackFinishPatch.Install("Score Attack speed protection", ReadSite, site);
	}

	// The original mov at +6 stays intact for both hook paths.
	bool InstallLearnASongMasteryHook() {
		const bool knownWriter = MatchesTable(Offsets::ptr_learnASongMasteryWriter.GetValue(),
			SeptSites::kLearnASongMasteryWriter, LnpSites::kLearnASongMasteryWriter);
		if (!knownWriter) {
			LOG_WARNING("(RIFF REPEATER) The Learn a Song mastery code did not match; slowed songs will save their percentage" << std::endl);
			return false;
		}

		const std::uintptr_t address = Offsets::ptr_learnASongMasteryCall.GetValue();
		const auto expected = TablePattern<8>(SeptSites::kLearnASongMasteryCall, LnpSites::kLearnASongMasteryCall);
		const auto site = MakeSite("Learn a Song mastery writer", address, expected,
			LearnASongMasteryReplacement(address, expected.september2022.bytes));

		return learnASongMasteryPatch.Install("Learn a Song mastery protection", ReadSite, site) == MemUtil::PatchResult::Installed;
	}

	bool InstallLearnASongRestartHook() {
		const bool knownRestart = MatchesTable(Offsets::ptr_learnASongRestart.GetValue(),
			SeptSites::kLearnASongRestart, LnpSites::kLearnASongRestart);
		const std::uintptr_t address = Offsets::ptr_learnASongRestartCall.GetValue();
		const auto expected = TablePattern<9>(SeptSites::kLearnASongRestartCall, LnpSites::kLearnASongRestartCall);
		const auto site = MakeSite("Learn a Song restart call", address, expected,
			LearnASongRestartReplacement(address, expected.september2022.bytes));
		const bool installed = knownRestart
			&& learnASongRestartPatch.Install("Learn a Song restart detection", ReadSite, site) == MemUtil::PatchResult::Installed;
		if (!installed)
			LOG_WARNING("(RIFF REPEATER) Song restarts can't be detected; a slowed song won't save its percentage after a restart" << std::endl);

		return installed;
	}
}

SettingDefs RiffRepeaterMod::Settings() const {
	return {
		Toggle(Setting::LinearRiffRepeater, "LinearRiffRepeater", "Linear Riff Repeater")
			.Hint("Raises the Riff Repeater speed by a fixed amount each pass instead of scaling it.")
			.Heading(Framework::SettingHeading::Practice),
		Toggle(Setting::AllowRewind, "AllowRewind", "Allow Rewind")
			.Hint("Enables rewinding the current song with the Rewind keybind.")
			.Heading(Framework::SettingHeading::Practice),
		Numeric(Setting::RewindBy, "Rewind By (seconds)")
			.Hint("How many seconds the Rewind key jumps back.")
			.Ini("Mod Settings", "RewindBy")
			.Default("5000")
			.Range(0, 90000)
			.Scale(0.001)
			.WithVisibleWhen(Setting::AllowRewind),
		Numeric(Setting::RewindLeadup, "Rewind Leadup (seconds)")
			.Hint("Extra seconds replayed before the rewind point so you can prepare.")
			.Ini("Mod Settings", "RewindLeadup")
			.Default("2000")
			.Range(0, 90000)
			.Scale(0.001)
			.WithVisibleWhen(Setting::AllowRewind),
		Toggle(Setting::AllowLooping, "AllowLooping", "Allow Looping")
			.Hint("Enables setting loop start and end points with keybinds.")
			.Heading(Framework::SettingHeading::Practice),
		Numeric(Setting::LoopingLeadUp, "Looping Leadup (seconds)")
			.Hint("Extra seconds replayed before the loop start so you can prepare.")
			.Ini("Mod Settings", "LoopingLeadUp")
			.Default("0")
			.Range(0, 5000)
			.Scale(0.001)
			.WithVisibleWhen(Setting::AllowLooping),
		Toggle(Setting::LoopingAlternateMute, "LoopingAlternateMute", "Mute Every Other Loop")
			.Hint("Mutes the song on every other pass of the loop, so you can hear yourself play without it.")
			.WithVisibleWhen(Setting::AllowLooping),
		Toggle(Setting::RRSpeedAboveOneHundred, "RRSpeedAboveOneHundred", "Riff Repeater Speed Above 100%")
			.Hint("Allow you to play a song faster than 100% speed in Riff Repeater.")
			.Heading(Framework::SettingHeading::Practice),
		Toggle(kScoreAttackSpeedIntegrity, "ScoreAttackSpeedIntegrity", "Score Attack Speed Integrity")
			.Default("on")
			.Hint("Score Attack runs where you changed the song speed don't save a high score or post to the leaderboard. Learn a Song mastery is not saved after a speed change. Badges and some stats may still update.")
			.Heading(Framework::SettingHeading::Practice)
			.ListedUnder(Setting::RRSpeedAboveOneHundred),
		Numeric(Setting::RRSpeedInterval, "RR Speed Interval")
			.Hint("Note this interval is what the internal value is set to.\nFor the most control, set the interval to 2.")
			.Ini("Mod Settings", "RRSpeedInterval")
			.Default("2")
			.Range(-50, 50)
			.WithVisibleWhen(Setting::RRSpeedAboveOneHundred),
		Toggle(Setting::MidiSongSpeed, "MidiSongSpeed", "MIDI Song Speed Control")
			.Hint("Sets the song speed from an expression pedal or knob on your MIDI Input Device, in the Auto Tune For Song settings.\nThe speed is twice the value it sends, so 50 is 100%. Any control change message on MIDI channel 1 changes the speed.")
			.WithVisibleWhen(Setting::RRSpeedAboveOneHundred),
		Framework::KeyBind(Setting::Key::RRSpeed, "RR Speed Change", "R").ListedUnder(Setting::RRSpeedAboveOneHundred),
		Framework::KeyBind(Setting::Key::LoopStart, "Start Loop", "Y").ListedUnder(Setting::AllowLooping),
		Framework::KeyBind(Setting::Key::LoopEnd, "End Loop", "U").ListedUnder(Setting::AllowLooping),
		Framework::KeyBind(Setting::Key::Rewind, "Rewind Song", "Z").ListedUnder(Setting::AllowRewind),
	};
}

void RiffRepeaterMod::OnInitialize(ModContext& c) {
	if (linearPatchFaulted_ || linearPatchUnavailable_)
		throw std::runtime_error("linear-speed patch is unavailable or indeterminate");

	scoreAttackSpeedIntegrityEnabled.store(c.IsOn(kScoreAttackSpeedIntegrity), std::memory_order_relaxed);

	c.Commands().BindSetting(
		Setting::Key::Rewind,
		KeyEdge::Up,
		Availability::Active,
		[this](ModContext& context, const KeyEvent&) { Rewind(context); },
		[](const ModContext& context, const KeyEvent&) {
			return context.phase == GamePhase::Song && context.IsOn(Setting::AllowRewind) &&
				GameState::Menus::IsInLASPlayingModes();
		});

	c.Commands().BindSetting(
		Setting::Key::LoopStart,
		KeyEdge::Down,
		Availability::Active,
		[this](ModContext&, const KeyEvent& event) { SetLoopStart(event); },
		[](const ModContext& context, const KeyEvent&) {
			return context.phase == GamePhase::Song && context.IsOn(Setting::AllowLooping) &&
				GameState::Menus::IsInModesWithAllowedFastRiffRepeater();
		},
		"Loop Start Point Set");

	c.Commands().BindSetting(
		Setting::Key::LoopEnd,
		KeyEdge::Down,
		Availability::Active,
		[this](ModContext&, const KeyEvent& event) { SetLoopEnd(event); },
		[](const ModContext& context, const KeyEvent&) {
			return context.phase == GamePhase::Song && context.IsOn(Setting::AllowLooping) &&
				GameState::Menus::IsInModesWithAllowedFastRiffRepeater();
		},
		"Loop End Point Set");

	c.Commands().BindSetting(
		Setting::Key::RRSpeed,
		KeyEdge::Down,
		Availability::Active,
		[](ModContext& context, const KeyEvent& event) { ChangeSpeed(context, event); },
		[this](const ModContext& context, const KeyEvent&) {
			return context.phase == GamePhase::Song && context.IsOn(Setting::RRSpeedAboveOneHundred) &&
				GameState::Menus::IsInModesWithAllowedFastRiffRepeater() &&
				RiffRepeater::loggedCurrentSongID && songKey_ == GameState::GetSongKey();
		});

	InstallScoreAttackFinishHook();
	const bool masteryProtected = InstallLearnASongMasteryHook();
	const bool restartsDetected = InstallLearnASongRestartHook();
	learnASongHooksInstalled_ = masteryProtected && restartsDetected;
}

void RiffRepeaterMod::OnSettingsChanged(ModContext& c) {
	scoreAttackSpeedIntegrityEnabled.store(c.IsOn(kScoreAttackSpeedIntegrity), std::memory_order_relaxed);
}

bool RiffRepeaterMod::SeekSong(AkTimeMs position, float greyNoteTime) const {
	if (songKey_.empty() || songKey_ != GameState::GetSongKey())
		return false;

	const std::string event = "Play_" + songKey_;
	const AKRESULT result = Wwise::SoundEngine::SeekOnEvent(event.c_str(), 0x1234, position, false);
	if (result != AK_Success && result != AK_PartialSuccess)
		return false;

	SongTimer::SetGreyNoteTimer(greyNoteTime);
	return true;
}

void RiffRepeaterMod::Rewind(const ModContext& c) const {
	float songTime = 0.f;
	if (!SongSession::TryGetSongTime(songTime) || songTime <= 0.f)
		return;

	const auto songTimeMs = static_cast<AkTimeMs>(songTime * 1000.f);
	const auto rewindPoint = std::max<AkTimeMs>(0, songTimeMs - c.Int(Setting::RewindBy));
	const auto seekTo = std::max<AkTimeMs>(0, rewindPoint - c.Int(Setting::RewindLeadup));
	if (SeekSong(seekTo, seekTo / 1000.f))
		LOG_INFO("(REWIND) Seeked to " << seekTo << "ms." << std::endl);
}

void RiffRepeaterMod::SetLoopStart(const KeyEvent& event) {
	if (event.control) {
		ClearLoop();
		return;
	}

	float songTime = 0.f;
	if (!SongSession::TryGetSongTime(songTime) || songTime <= 0.f)
		return;

	loopStart = songTime;
	if (loopEnd <= loopStart) loopEnd = 0.f;
	loopSeekAt.reset();
	loopMute_.Restart();
}

void RiffRepeaterMod::SetLoopEnd(const KeyEvent& event) {
	if (event.control) {
		loopEnd = 0.f;
		loopSeekAt.reset();
		loopMute_.Restart();
		return;
	}

	float songTime = 0.f;
	if (!SongSession::TryGetSongTime(songTime) || songTime <= 0.f)
		return;

	loopEnd = songTime;
	if (loopEnd <= loopStart) loopEnd = 0.f;
	loopSeekAt.reset();
	loopMute_.Restart();
}

void RiffRepeaterMod::ClearLoop() {
	loopStart = 0.f;
	loopEnd = 0.f;
	loopSeekAt.reset();
	loopMute_.Restart();
	VolumeControl::RestoreSong();
}

void RiffRepeaterMod::ResetRunState() {
	runPlayer_ = 0;
	confirmingExit_ = false;
	RiffRepeater::EndSpeedIntegrityRun();
	ResetSongLookup();
	ClearLoop();
}

void RiffRepeaterMod::OnSongExit(ModContext& c) {
	VolumeControl::RestoreSong();

	const bool openingConfirmation = c.phase == GamePhase::Menu && GameState::currentMenu == "SelectionListDialog";
	if (openingConfirmation) {
		const auto player = SongSession::GetCurrentPlayerPointer();
		if (ScoreAttackSpeedPolicy::SameRun(runPlayer_, player, songKey_, GameState::GetSongKey())) {
			confirmingExit_ = true;
			return;
		}
	}

	ResetRunState();
}

void RiffRepeaterMod::OnSongEnter(ModContext&) {
	const bool scoreAttackRun = GameState::Menus::IsInScoreAttackModes();
	const bool learnASongRun = !scoreAttackRun && IsLearnASongIntegrityMode();
	if (confirmingExit_) {
		const auto player = SongSession::GetCurrentPlayerPointer();
		if (ScoreAttackSpeedPolicy::SameRun(runPlayer_, player, songKey_, GameState::GetSongKey())) {
			confirmingExit_ = false;
			return;
		}

		ResetRunState();
	}

	if (scoreAttackRun || learnASongRun) {
		RiffRepeater::BeginSpeedIntegrityRun();
	}
	else {
		RiffRepeater::ResetSpeedIntegrityRun();
	}
}

void RiffRepeaterMod::OnDisabled(ModContext&) {
	if (!linearPatchFaulted_ && RiffRepeater::currentlyEnabled_LinearRR) {
		const auto result = RiffRepeater::DisableLinearSpeeds();
		if (result != MemUtil::PatchResult::Original) {
			linearPatchFaulted_ = true;
			throw std::runtime_error(result == MemUtil::PatchResult::Installed
				? "linear-speed patch is still installed after rollback" : "linear-speed patch rollback is indeterminate");
		}
	}
	ResetRunState();
}

void RiffRepeaterMod::ChangeSpeed(const ModContext& c, const KeyEvent& event) {
	const float interval = static_cast<float>(c.Int(Setting::RRSpeedInterval));

	float newSongSpeed = RiffRepeater::GetSpeed(true);
	newSongSpeed += event.control ? -interval : interval;
	newSongSpeed = std::clamp(newSongSpeed, RiffRepeater::MinRealSpeed, RiffRepeater::MaxRealSpeed);

	RiffRepeater::SetSpeed(newSongSpeed, true);
	RiffRepeater::SyncTimeStretch();
	RiffRepeater::saveNewRRSpeedToFile = true;

	LOG_INFO("Triggered Mod: Song Speed set to " << newSongSpeed << "%" << std::endl);
}

void RiffRepeaterMod::OnTick(ModContext& c) {
	const bool speedIntegrityRunActive = RiffRepeater::IsSpeedIntegrityRunActive();
	if (speedIntegrityRunActive) {
		// Poll native speed changes even while no notes are being played.
		c.RequestFastTick();
		RiffRepeater::ObserveSpeedIntegritySpeed();
	}

	if (speedIntegrityLogPending.exchange(false, std::memory_order_relaxed)) {
		LOG_INFO("(RIFF REPEATER) Score Attack high scores and Learn a Song mastery were skipped after a speed change; badges and some stats may still update." << std::endl);
	}

	SyncLinearSpeeds(c);
	if (!GameState::GameLoaded || c.phase == GamePhase::Loading)
		return;

	const auto key = GameState::GetSongKey();
	if (confirmingExit_) {
		const bool showingConfirmation = GameState::currentMenu == "SelectionListDialog";
		const auto player = SongSession::GetCurrentPlayerPointer();
		if (!showingConfirmation || !ScoreAttackSpeedPolicy::SameRun(runPlayer_, player, songKey_, key))
			ResetRunState();
	}

	if (key != songKey_) {
		runPlayer_ = 0;
		RiffRepeater::EndSpeedIntegrityRun();
		ClearLoop();
		songKey_ = key;
		RiffRepeater::HandleSongChange(key);
		ResetSongLookup();
	}
	if (c.IsOff(Setting::RRSpeedAboveOneHundred)) {
		if (RiffRepeater::currentlyEnabled_Above100)
			RiffRepeater::DisableTimeStretch();
		ResetSongLookup();
	}
	RiffRepeater::SaveSpeedToFileOnChange();
}

void RiffRepeaterMod::ResetSongLookup() {
	lookupStarted_.reset();
	nextLookup_ = {};
	lookupAttempts_ = 0;
	lookupResult_ = AK_IDNotFound;
	lookupExhausted_ = false;
}

void RiffRepeaterMod::UpdateSongID() {
	if (songKey_.empty() || RiffRepeater::loggedCurrentSongID || lookupExhausted_)
		return;
	const auto now = std::chrono::steady_clock::now();
	if (!lookupStarted_)
		lookupStarted_ = now;
	// Banks can become visible after song mode begins. Yield between requests.
	if (now - *lookupStarted_ >= std::chrono::seconds(30)) {
		lookupExhausted_ = true;
		LOG_WARNING("(RIFF REPEATER) Audio object unavailable for Play_" << songKey_
			<< " after " << lookupAttempts_ << " attempts; AKRESULT=" << lookupResult_
			<< "; speed control unavailable for this selection" << std::endl);
		return;
	}
	if (now < nextLookup_)
		return;
	nextLookup_ = now + std::chrono::seconds(1);
	++lookupAttempts_;
	if (RiffRepeater::LogSongID(songKey_, lookupResult_)) {
		if (lookupAttempts_ > 1)
			LOG_INFO("(RIFF REPEATER) Audio object ready for Play_" << songKey_
				<< " after " << lookupAttempts_ << " attempts" << std::endl);
	}
	else if (lookupAttempts_ == 1)
		LOG_INFO("(RIFF REPEATER) Waiting for Play_" << songKey_
			<< " audio object; AKRESULT=" << lookupResult_ << std::endl);
}

// Patch (or revert) the linear Riff Repeater speed logic to track the setting.
void RiffRepeaterMod::SyncLinearSpeeds(ModContext& c) {
	if (linearPatchUnavailable_ || linearPatchFaulted_)
		return;

	if (c.IsOn(Setting::LinearRiffRepeater) && !RiffRepeater::currentlyEnabled_LinearRR) {
		const auto result = RiffRepeater::EnableLinearSpeeds();
		if (result == MemUtil::PatchResult::Original) {
			linearPatchUnavailable_ = true;
			throw std::runtime_error("linear-speed patch was not installed");
		}
		else if (result == MemUtil::PatchResult::RollbackIncomplete) {
			linearPatchFaulted_ = true;
			throw std::runtime_error("linear-speed patch install is indeterminate");
		}
	}
	else if (c.IsOff(Setting::LinearRiffRepeater) && RiffRepeater::currentlyEnabled_LinearRR) {
		const auto result = RiffRepeater::DisableLinearSpeeds();
		if (result != MemUtil::PatchResult::Original) {
			linearPatchFaulted_ = true;
			throw std::runtime_error(result == MemUtil::PatchResult::Installed
				? "linear-speed patch is still installed after rollback" : "linear-speed patch rollback is indeterminate");
		}
	}
}

// Leaving a song for any menu other than the score screens drops the >100% time stretch.
void RiffRepeaterMod::OnMenuTick(ModContext& c) {
	const bool leavingSong = !confirmingExit_ && !GameState::Menus::IsInScoreMenus();
	if (leavingSong && RiffRepeater::currentlyEnabled_Above100)
		RiffRepeater::DisableTimeStretch();

	PublishHud(c);
}

void RiffRepeaterMod::OnSongTick(ModContext& c) {
	const bool scoreAttackRun = GameState::Menus::IsInScoreAttackModes();
	const bool learnASongRun = !scoreAttackRun && IsLearnASongIntegrityMode();
	if (scoreAttackRun || learnASongRun)
		runPlayer_ = SongSession::GetCurrentPlayerPointer();

	// Split_Game can appear before the concrete split-screen game is ready.
	if ((scoreAttackRun || learnASongRun) && !RiffRepeater::IsSpeedIntegrityRunActive())
		RiffRepeater::BeginSpeedIntegrityRun();

	if (c.IsOn(Setting::RRSpeedAboveOneHundred))
		UpdateSongID();

	// Only attach Time Stretch while the speed isn't 100%, and only once we know which object to attach it to.
	if (c.IsOn(Setting::RRSpeedAboveOneHundred) && RiffRepeater::loggedCurrentSongID) {
		RiffRepeater::SyncTimeStretch();
	}

	UpdateLoopState(c);
	SyncLoopMute(c);
	PublishHud(c);
}

void RiffRepeaterMod::UpdateLoopState(ModContext& c) {
	if (!c.IsOn(Setting::AllowLooping))
		return;

	if (!GameState::Menus::IsInLearnASongModes()) {
		if (GameState::Menus::IsInModesWithAllowedFastRiffRepeater())
			ClearLoop();
		return;
	}

	if (GameState::Menus::IsInLearnASongPauseModes()) {
		if (loopStart != 0.f || loopEnd != 0.f)
			SongTimer::SetGreyNoteTimer(loopStart);
		return;
	}

	if (loopStart == 0.f || loopEnd == 0.f)
		return;

	c.RequestFastTick();
	float songTime = 0.f;
	if (!SongSession::TryGetSongTime(songTime))
		return;

	if (songTime < loopEnd) {
		const bool seekLanded = loopSeekAt.has_value();
		if (seekLanded)
			loopMute_.NextPass();

		loopSeekAt.reset();
		return;
	}

	// The clock can lag the seek. Retry if it is still past the end after 500 ms.
	constexpr auto kLoopSeekRetry = std::chrono::milliseconds(500);
	const auto now = std::chrono::steady_clock::now();
	if (loopSeekAt && now - *loopSeekAt < kLoopSeekRetry)
		return;

	const float leadUp = static_cast<float>(c.Int(Setting::LoopingLeadUp)) / 1000.f;
	const float seekFrom = std::max(0.f, loopStart - leadUp);
	SeekSong(static_cast<AkTimeMs>(seekFrom * 1000.f), loopStart);
	loopSeekAt = now;
}

// The pause menu has the game's own mixer, so the song's real volume is back while it is open.
void RiffRepeaterMod::SyncLoopMute(const ModContext& c) {
	const bool enabled = c.IsOn(Setting::AllowLooping) && c.IsOn(Setting::LoopingAlternateMute);
	const bool looping = loopStart != 0.f && loopEnd != 0.f;
	const bool playing = GameState::Menus::IsInLearnASongModes() && !GameState::Menus::IsInLearnASongPauseModes();

	const bool silent = enabled && looping && playing && loopMute_.IsSilentPass();
	if (silent) {
		VolumeControl::SilenceSong();
	}
	else {
		VolumeControl::RestoreSong();
	}
}

void RiffRepeaterMod::PublishHud(ModContext& c) {
	const bool speedAvailable = c.IsOn(Setting::RRSpeedAboveOneHundred) && RiffRepeater::loggedCurrentSongID;
	const bool speedMenu = GameState::Menus::IsInModesWithAllowedFastRiffRepeater() || GameState::Menus::IsOnScoreScreens();
	const bool speedVisible = !confirmingExit_ && ((speedAvailable && speedMenu) || RiffRepeater::currentlyEnabled_Above100);

	HudText speedSnapshot;
	speedSnapshot.visible = speedVisible;
	if (speedVisible) {
		const float speed = RiffRepeater::GetSpeed(true);
		speedSnapshot.text = "Song Speed: " + std::to_string(static_cast<int>(roundf(speed))) + "%";
	}
	
	c.Hud().Set("rr-speed", { HudAnchor::TopCenter, 0 }, std::move(speedSnapshot));

	const bool loopVisible = c.IsOn(Setting::AllowLooping) &&
		(loopStart != 0.f || loopEnd != 0.f) &&
		GameState::Menus::IsInLearnASongModes();

	HudText loopSnapshot;
	loopSnapshot.visible = loopVisible;
	if (loopVisible) {
		loopSnapshot.text = "Loop: " + SongTimer::FormatTime(loopStart) + " - " + SongTimer::FormatTime(loopEnd);
		if (VolumeControl::IsSongSilenced())
			loopSnapshot.text += " (song muted)";
	}

	c.Hud().Set("loop-timer", { HudAnchor::TopCenter, 10 }, std::move(loopSnapshot));
}

static Framework::ModRegistrar<RiffRepeaterMod> _riffRepeaterReg;
