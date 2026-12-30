#include "../stdafx.h"
#include "CalibrationMod.hpp"
#include "ProfileAutoLoadMod.hpp"

#include "../CalibrationPolicy.hpp"
#include "../CalibrationSettings.hpp"
#include "../NoiseGatePolicy.hpp"
#include "../DottedSlider.hpp"
#include "../GameFolderPath.hpp"
#include "../GameReads/EngineStringReads.hpp"
#include "../Framework/InstructionPatch.hpp"
#include "../InputTrimPolicy.hpp"
#include "../LnpSites.hpp"
#include "../Menu.hpp"
#include "../PickupCaptureRing.hpp"
#include "../SettingEdits.hpp"
#include "../SongSession.hpp"
#include "../VersioningStruct.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cfloat>
#include <ctime>
#include <cwchar>
#include <cmath>
#include <iomanip>
#include <intrin.h>
#include <memory>
#include <mutex>
#include <sstream>
#include <string_view>
#include <endpointvolume.h>
#include <mmreg.h>

using Framework::Availability;
using Framework::KeyEdge;
using Framework::KeyEvent;
using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "CalibrationModEnabled";
	constexpr char kInputTrimEnabled[] = "CalibrationInputTrimEnabled";
	constexpr char kPickupAuto[] = "CalibrationPickupAuto";
	constexpr char kPickupChipKey[] = "CalibrationPickupChipKey";
	constexpr float kPickupChipWidth = 414.0f;
	constexpr float kPickupChipHeight = 56.0f;
	constexpr float kPickupChipMarginX = 24.0f;
	constexpr float kPickupChipBottomOffset = 68.0f;
	// The song pause menus, where the pickup chip shows without its key.
	constexpr std::array kSongPauseMenus = {
		std::string_view("LearnASong_Pause"), std::string_view("NonStopPlay_Pause"), std::string_view("ScoreAttack_Pause"),
		std::string_view("RiffRepeater_Pause"), std::string_view("SplitDuet_Pause"), std::string_view("SplitH2H_Pause"),
	};
	constexpr char kOffset[] = "CalibrationNoiseFloorOffsetDb";
	constexpr char kOffsetP2[] = "CalibrationNoiseFloorOffsetDbP2";
	constexpr char kSettingsSection[] = "Mod Settings";
	std::uintptr_t kAddToGainClamped = 0x005EE6B0;
	std::uintptr_t kEnableInputForPlayerSlot = 0x005E8890;
	std::uintptr_t kUpdateChannelTimerByLevelRange = 0x005EE720;
	std::uintptr_t kUpdateIntensityMeter = 0x005EC580;
	std::uintptr_t kUpdateTargetBar = 0;
	bool g_targetBarSyncAvailable = false;
	std::uintptr_t kGetDetectedNoteAtTimeAgo = 0x004E9950;
	std::uintptr_t kSetPropertyFloat = 0x00862530;
	std::uintptr_t kGetNormalizedMicGain = 0x00866E10;
	std::uintptr_t kPlaySoundRTPC = 0x007CEA30;
	std::uintptr_t kRampTimerReturn = 0x005ED654;
	std::uintptr_t kRampGainReturn = 0x005ED669;
	constexpr std::size_t kFloorSampleCapacity = 2048;
	constexpr std::uint32_t kPlayerCount = 2;
	constexpr std::uint32_t kProgressStride = 0x18;
	constexpr std::uint32_t kGainStride = 4;
	constexpr float kInstrumentPanelHeight = 396.0f;
	constexpr float kLearnAndPlayInstrumentPanelHeight = 492.0f;

	enum class OverlayStage : std::uint32_t {
		Inactive,
		InputGain,
		MuteStrings,
		Validation,
		Complete,
	};
	using CaptureMode = CalibrationPolicy::CaptureMode;

	using LevelStatus = CalibrationPolicy::LevelStatus;

	struct PlayerState {
		std::uint32_t lastRingIndex = 0;
		std::uint32_t lastClipCount = 0;
		bool hasRingIndex = false;
		bool freshForGain = false;
		bool gainCallAttempted = false;
		bool applyGain = false;
		bool rampStepApplied = false;
		bool validationHolding = false;
		bool validationActive = false;
		CalibrationPolicy::HoldProgress firstPassProgress{};
		CalibrationPolicy::HoldProgress validationProgress{};
		float validationMinimum = 0.0f;
		float validationMaximum = 0.0f;
		float loudLevelDb = -96.0f;
		bool loudLevelReady = false;
		bool trimReady = false;
		float trimDb = 0.0f;
		// The loudest raw sample and any clip while the player is asked to play.
		float loudPeak = 0.0f;
		std::uint32_t loudClipBase = 0;
		bool loudClipBaseKnown = false;
		bool clippedWhileLoud = false;
		// The game's meter peak before the latched clip, kept in place while the clip is latched.
		float cleanMeterPeakDb = std::numeric_limits<float>::quiet_NaN();
		bool meterPeakKept = false;
	};

	struct PlayerReading {
		std::uintptr_t detector = 0;
		std::uintptr_t dsp = 0;
		std::uint32_t ringIndex = 0;
		float levelDb = -96.0f;
		float volumePercent = 0.0f;
		float gain = CalibrationPolicy::kMinimumGain;
		bool clipping = false;
		std::uint32_t clipCount = 0;
	};

	struct GameStringStorage {
		alignas(4) std::array<unsigned char, 0x20> bytes{};
	};

	static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
	static_assert(std::atomic<int>::is_always_lock_free);
	static_assert(std::atomic<bool>::is_always_lock_free);
	static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

	std::atomic<std::uint32_t> g_enabled{ 0 };
	std::atomic<std::uint32_t> g_manualGain{ 1 };
	// Each player has their own noise floor offset.
	std::atomic<int> g_offsetDb[2]{ { CalibrationPolicy::kDefaultFloorOffsetDb },
		{ CalibrationPolicy::kDefaultFloorOffsetDb } };
	std::atomic<int> g_requestedOffsetDb[2]{ { CalibrationPolicy::kDefaultFloorOffsetDb },
		{ CalibrationPolicy::kDefaultFloorOffsetDb } };
	std::atomic<std::uint32_t> g_state{};
	std::atomic<std::uint32_t> g_captureMode{ static_cast<std::uint32_t>(CaptureMode::Unknown) };
	std::atomic<std::uint32_t> g_lastSeenTick{};
	std::atomic<std::uint32_t> g_multiplayerOverlayTick{};
	// What the last calibration saved, shown once the calibration screen closes.
	std::atomic<std::uint32_t> g_resultTick{};
	// Set once per run when the second pass completes; a cancelled run never sets it.
	std::atomic<std::uint32_t> g_runCompleted{};
	// Neutral grey of the game's own calibration panels.
	constexpr int kPlateRed = 98;
	constexpr int kPlateGreen = 101;
	constexpr int kPlateBlue = 101;
	constexpr int kPlateAlpha = 199;
	std::atomic<std::uint32_t> g_resultGainBits{};
	std::atomic<std::uint32_t> g_resultTrimBits{};
	std::atomic<bool> g_resultTrimReady{};
	std::atomic<bool> g_resultClipped{};
	std::atomic<std::uint32_t> g_resultCaptureMode{};
	std::atomic<bool> g_resultManualGain{};
	std::atomic<std::uint64_t> g_trimApply{};
	std::atomic<std::uint64_t> g_selectedTrim{};
	std::atomic<std::uint32_t> g_inputTrimSequence{};
	std::atomic<std::uint64_t> g_inputTrimActive{};
	std::atomic<std::uint32_t> g_inputTrimAcknowledged{};
	std::atomic<std::uint64_t> g_resultTrimTicket{};
	std::atomic<bool> g_inputTrimIdExhausted{};
	std::atomic<bool> g_inputTrimBypass{ true };
	std::atomic<bool> g_inputTrimWaitingForCalibration{};
	std::uintptr_t g_inputTrimContinue{};
	std::uintptr_t g_inputTrimModeTable{};
	std::uintptr_t g_inputTrimDetectorCallback{};
	std::unique_ptr<MemUtil::PreparedPatchSet> g_inputTrimPatches;
	std::atomic<bool> g_inputTrimInstalled{};
	std::atomic<int> g_selectedInputId{ -1 };
	std::atomic<bool> g_captureReaderAvailable{};
	std::uintptr_t g_captureRegistry{};
	std::uintptr_t g_captureVtable{};
	std::uintptr_t g_captureModeTable{};
	bool g_rsAsioIniLoaded = false;
	bool g_rsAsioEnabled = false;
	std::array<bool, 3> g_asioInputEnabled{};
	std::array<bool, 3> g_softwareEndpointVolumeEnabled{};
	std::array<std::string, 3> g_asioInputDriverNames{};
	std::atomic<std::uint32_t> g_resultLevelBits{};
	std::atomic<std::uint32_t> g_resultMedianBits{};
	std::atomic<std::uint32_t> g_resultP95Bits{};
	std::atomic<std::uint32_t> g_resultJitterBits{};
	std::atomic<std::uint32_t> g_resultFloorBits{};
	std::atomic<std::uint32_t> g_resultSnrBits{};
	// The selected instrument's gate hysteresis (low half) and hold (high half).
	std::atomic<std::uint32_t> g_gateParameters{ NoiseGatePolicy::kDefaultHysteresisDb | (NoiseGatePolicy::kDefaultHoldMs << 16) };
	std::atomic<std::uint32_t> g_resultRangeBits{ std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN()) };
	std::atomic<std::uint32_t> g_resultHeadroomBits{ std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN()) };
	std::atomic<int> g_resultOffset{};
	std::atomic<std::uint32_t> g_resultFloorSaved{};
	std::atomic<std::uint32_t> g_resultSnrReady{};
	std::atomic<std::uint32_t> g_resultMuteSet{};
	std::atomic<std::uint32_t> g_resultFloorRule{};
	std::atomic<bool> g_showResults{ true };
	std::atomic<std::uint32_t> g_instrumentPanelTick{};
	std::atomic<bool> g_instrumentFieldActive{};
	std::atomic<std::uint32_t> g_currentInstrumentTick{};
	std::atomic<std::uint32_t> g_currentInstrumentFloorBits{};
	std::atomic<std::uint32_t> g_currentInstrumentGainBits{};
	std::atomic<std::uint32_t> g_currentInstrumentLevelBits{};
	std::atomic<std::uint32_t> g_currentInstrumentKnown{};
	std::atomic<bool> g_currentInstrumentBass{};
	std::mutex g_instrumentProfileNameMutex;
	std::string g_instrumentProfileName;
	std::uintptr_t g_readProfileFloat = 0;
	// The input RTPC updater the saved-instrument apply calls; 0 when its bytes were not verified.
	std::uintptr_t g_updateInputRtpcs = 0;
	std::atomic<std::uint64_t> g_instrumentApply{};
	static_assert(decltype(g_instrumentApply)::is_always_lock_free);
	std::atomic<bool> g_selectedInstrumentAvailable{};
	using InstrumentCalibrationStage = InstrumentPolicy::CalibrationStage;
	std::atomic<InstrumentCalibrationStage> g_instrumentCalibrationStage{ InstrumentCalibrationStage::Idle };
	static_assert(decltype(g_instrumentCalibrationStage)::is_always_lock_free);
	std::atomic<int> g_instrumentCalibrationOffset{};
	// The game thread publishes once; the render thread reads only in Ready.
	InstrumentPolicy::PositionResult g_instrumentCalibrationResult{};
	std::atomic<std::uint32_t> g_overlayPlayer{};
	std::atomic<std::uint32_t> g_levelBits{ std::bit_cast<std::uint32_t>(-96.0f) };
	std::atomic<std::uint32_t> g_gainBits{ std::bit_cast<std::uint32_t>(CalibrationPolicy::kMinimumGain) };
	std::array<PlayerState, kPlayerCount> g_players{};
	std::uint32_t g_lastGainTick = 0;
	struct RmsSample {
		std::atomic<std::uint32_t> dsp{};
		std::atomic<std::uint32_t> bits{};
		std::atomic<std::uint32_t> generation{};
		std::atomic<std::uint32_t> clipping{};
	};
	static_assert(sizeof(RmsSample) == 16);
	std::array<RmsSample, 2> g_rmsSamples{};
	struct FloorState {
		std::array<float, kFloorSampleCapacity> samples{};
		CalibrationPolicy::MuteWindow window{};
		std::uint32_t generation = 0;
		std::uint32_t lastTick = 0;
		float medianDb = 0.0f;
		float jitter = 0.0f;
		float p99Db = 0.0f;
		std::uint32_t muteSet = 0;
		std::uint32_t windowMuteSet = 0;
		std::atomic<bool> ready{};
	};
	std::array<FloorState, 2> g_floors{};
	// What the overlay shows for each player; the hooks publish one slot per player.
	struct PlayerOverlay {
		std::atomic<std::uint32_t> state{};
		std::atomic<std::uint32_t> tick{};
		std::atomic<std::uint32_t> levelBits{ std::bit_cast<std::uint32_t>(-96.0f) };
		std::atomic<std::uint32_t> gainBits{ std::bit_cast<std::uint32_t>(CalibrationPolicy::kMinimumGain) };
		std::atomic<std::uint32_t> jitterBits{};
		std::atomic<std::uint32_t> progressBits{};
		std::atomic<std::uint32_t> peakBits{ std::bit_cast<std::uint32_t>(-96.0f) };
		std::atomic<std::uint32_t> peakReady{};
		std::atomic<std::uint32_t> floorBits{ std::bit_cast<std::uint32_t>(-96.0f) };
		std::atomic<std::uint32_t> floorJitterBits{};
		std::atomic<std::uint32_t> floorP99Bits{};
		std::atomic<std::uint32_t> floorReady{};
		std::atomic<std::uint32_t> notQuiet{};
		// The held raw sample peak, linear; 0 while unknown.
		std::atomic<std::uint32_t> truePeakBits{};
		std::atomic<std::uint32_t> clippedWhileLoud{};
		// The loudest raw sample of the loud steps so far, linear; 0 while unknown.
		std::atomic<std::uint32_t> loudPeakBits{};
		std::atomic<std::uint32_t> acceptedLevelBits{ std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN()) };
	};
	std::array<PlayerOverlay, 2> g_overlay{};

	// Panel text is rebuilt only when the step changes or about four times a second, and every
	// label draws at a fixed position, so values never push the layout around. Render thread only.
	constexpr std::uint32_t kReadoutIntervalMilliseconds = 250;
	struct PanelReadout {
		bool valid = false;
		CalibrationPolicy::Notice titleWarning{};
		LevelStatus titleStatus = LevelStatus::SignalNeeded;
		CalibrationPolicy::Notice aboveTarget{};
		CalibrationPolicy::Notice notQuiet{};
		CalibrationPolicy::Notice noisyInput{};
		std::uint32_t key = 0;
		std::uint32_t tick = 0;
		int margin = 0;
		char title[56]{};
		char mode[80]{};
		char gain[24]{};
		char level[24]{};
		char target[24]{};
		char held[24]{};
		char median[24]{};
		char jitter[24]{};
		char snr[48]{};
	};
	std::array<PanelReadout, 2> g_readouts{};

	// The calm meter: an integrated level plus a held signal peak and a quiet-only noise peak.
	// Advanced once per drawn frame, so the cost is a few floats and one small sort at 10 Hz.
	struct MeterView {
		bool valid = false;
		OverlayStage stage = OverlayStage::Inactive;
		std::uint32_t tick = 0;
		float integratedDb = NAN;
		CalibrationPolicy::SignalPeak signal{};
		CalibrationPolicy::NoisePeak noise{};
	};
	std::array<MeterView, 2> g_meterViews{};
	// The x87 comparison reads this four-byte float directly for the process lifetime.
	alignas(4) std::atomic<float> g_sustainHoldPosition{ 35.0f };
	static_assert(sizeof(g_sustainHoldPosition) == sizeof(float));
	static_assert(std::atomic<float>::is_always_lock_free);
	using SustainHoldBytes = std::array<unsigned char, 6>;

	struct SustainHoldSite {
		const char* name;
		std::uintptr_t address;
		SustainHoldBytes expected{};
		SustainHoldBytes replacement{};
	};

	constexpr SustainHoldBytes kSustainHoldExpected{ 0xDC, 0x1D, 0xA0, 0x43, 0x22, 0x01 };
	// These 2022 sites clear the tracked note when the detector is quiet.
	constexpr std::array<SustainHoldSite, 2> kSustainHoldSites{{
		{ "Method2", 0x004E0EDF, kSustainHoldExpected, {} },
		{ "RunCalc", 0x004DE420, kSustainHoldExpected, {} },
	}};
	std::unique_ptr<MemUtil::PreparedPatchSet> g_sustainHoldPatches;

	std::string FormatSustainHoldBytes(const SustainHoldBytes& bytes) {
		std::ostringstream text;
		text << std::uppercase << std::hex << std::setfill('0');
		for (std::size_t i = 0; i < bytes.size(); ++i) {
			if (i)
				text << ' ';
			text << std::setw(2) << static_cast<unsigned int>(bytes[i]);
		}
		return text.str();
	}

	void LogSustainHoldSite(const SustainHoldSite& site, bool applied, const char* reason,
		bool foundReadable, const SustainHoldBytes& found) {
		std::ostringstream text;
		text << "(SUSTAIN HOLD) " << site.name << " 0x" << std::uppercase << std::hex
			<< site.address << std::dec << (applied ? " applied" : " refused") << " found="
			<< (foundReadable ? FormatSustainHoldBytes(found) : "unavailable");
		if (applied)
			text << " replacement=" << FormatSustainHoldBytes(site.replacement);
		else
			text << " expected=" << FormatSustainHoldBytes(site.expected);
		if (reason && reason[0])
			text << " reason=" << reason;
		if (applied)
			LOG_INFO(text.str() << std::endl);
		else
			LOG_WARNING(text.str() << std::endl);
	}

	void LogSustainHoldRefusal(const std::array<SustainHoldSite, 2>& sites, const char* reason) {
		for (const SustainHoldSite& site : sites) {
			SustainHoldBytes found{};
			const bool readable = MemUtil::TryRead(site.address, found);
			LogSustainHoldSite(site, false, reason, readable, found);
		}
	}

	void InstallSustainHoldComparison() {
		auto sites = kSustainHoldSites;
		const auto build = GameVersion::Current();
		if (build != Framework::GameVersion::Build::September2022
			&& build != Framework::GameVersion::Build::LearnAndPlayDec2024) {
			const char* buildName = Framework::GameVersion::BuildName(build);
			for (const SustainHoldSite& site : sites)
				LogSustainHoldSite(site, false, buildName, false, {});
			return;
		}

		if (build == Framework::GameVersion::Build::LearnAndPlayDec2024) {
			const auto base = static_cast<std::uint32_t>(Offsets::baseHandle);
			const std::array spans{ LnpSites::kSustainHoldMethod2, LnpSites::kSustainHoldRunCalc };
			std::vector<unsigned char> expected;
			for (std::size_t i = 0; i < sites.size(); ++i) {
				if (!LnpSites::Expand(spans[i].bytes, base, expected)
					|| expected.size() != sites[i].expected.size())
					return;
				sites[i].address = Offsets::baseHandle + spans[i].rva;
				std::copy(expected.begin(), expected.end(), sites[i].expected.begin());
			}
			if (!LnpSites::Expand(LnpSites::kSustainHold50.bytes, base, expected)
				|| !MemUtil::MatchesBytes(Offsets::baseHandle + LnpSites::kSustainHold50.rva, expected)) {
				LogSustainHoldRefusal(sites, "constant mismatch");
				return;
			}
		}

		const auto replacement = CalibrationPolicy::SustainComparison(
			static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&g_sustainHoldPosition)));
		for (auto& site : sites)
			site.replacement = replacement;

		std::array<SustainHoldBytes, kSustainHoldSites.size()> found{};
		std::array<bool, kSustainHoldSites.size()> readable{};
		bool sitesMatch = true;
		for (std::size_t i = 0; i < kSustainHoldSites.size(); ++i) {
			readable[i] = MemUtil::TryRead(sites[i].address, found[i]);
			sitesMatch = sitesMatch && readable[i] && found[i] == sites[i].expected;
		}

		if (!sitesMatch) {
			for (std::size_t i = 0; i < kSustainHoldSites.size(); ++i)
				LogSustainHoldSite(sites[i], false, "preflight mismatch", readable[i], found[i]);
			return;
		}

		std::array<MemUtil::PreparedPatchRequest, kSustainHoldSites.size()> requests{};
		for (std::size_t i = 0; i < kSustainHoldSites.size(); ++i) {
			auto& request = requests[i];
			request.address = reinterpret_cast<LPVOID>(sites[i].address);
			request.kind = MemUtil::PreparedPatchKind::Bytes;
			request.expectedBytes = sites[i].expected;
			request.replacementBytes = sites[i].replacement;
			request.length = kSustainHoldExpected.size();
		}

		auto patches = std::make_unique<MemUtil::PreparedPatchSet>();
		if (!patches->Prepare(requests)) {
			LogSustainHoldRefusal(sites, "prepare failed");
			return;
		}

		const MemUtil::PatchResult result = patches->Commit();
		if (result != MemUtil::PatchResult::Installed) {
			LogSustainHoldRefusal(sites, "commit failed");
			if (result == MemUtil::PatchResult::RollbackIncomplete)
				g_sustainHoldPatches = std::move(patches);
			return;
		}

		g_sustainHoldPatches = std::move(patches);
		for (std::size_t i = 0; i < kSustainHoldSites.size(); ++i)
			LogSustainHoldSite(sites[i], true, nullptr, true, found[i]);
	}

	std::uintptr_t g_rmsContinue = 0x004DE8B6;
	std::uintptr_t g_rmsClamp = 0x01224848;
	std::uintptr_t g_detectorGlobal = 0x0135F57C;
	std::uintptr_t g_clockGlobal = 0x0135FBFC;
	std::uintptr_t g_areStringsMuted = 0x004E6160;
	struct MuteStepState {
		std::uint32_t startTick = 0;
		std::uint32_t lastTick = 0;
		std::uint32_t muteSet = 0;
		bool active = false;
	};
	std::array<MuteStepState, 2> g_muteSteps{};
	std::atomic<std::uint32_t> g_floorApplyPending{};
	void ApplyFloorToGame(std::uint32_t player);
	void ApplyPendingFloor(std::uint32_t player);
	bool ReadCurrentProfileFloat(const char* key, float* value, std::uint32_t player = 0) noexcept;
	int __cdecl CallGuitarClass(std::uintptr_t function, std::uint32_t player);

	// The tap copies the pre-clamp RMS and replays the complete stolen instructions.
	__declspec(naked) void ObserveUnclampedRms() {
		__asm {
			pushfd
			push eax
			push ecx
			push edx
			push esi
			lea edx, g_rmsSamples
			cmp ebx, dword ptr [edx]
			je record
			add edx, 16
			cmp ebx, dword ptr [edx]
			jne finished
		record:
			mov eax, dword ptr [esp + 30h]
			mov dword ptr [edx + 4], eax
			mov esi, dword ptr [ebx + 420h]
			mov ecx, dword ptr [ebx + 424h]
			test esi, esi
			jz finished
			test ecx, ecx
			jle finished
			cmp ecx, 65536
			ja finished
		peak:
			mov eax, dword ptr [esi]
			and eax, 7FFFFFFFh
			cmp eax, 3F800000h
			jae clipped
			add esi, 4
			dec ecx
			jnz peak
			jmp publish
		clipped:
			lock inc dword ptr [edx + 12]
		publish:
			lock inc dword ptr [edx + 8]
		finished:
			pop esi
			pop edx
			pop ecx
			pop eax
			popfd
			push eax
			mov eax, dword ptr [g_rmsClamp]
			fld dword ptr [eax]
			pop eax
			add esp, 4
			jmp dword ptr [g_rmsContinue]
		}
	}

	void StoreFloat(std::atomic<std::uint32_t>& destination, float value) noexcept {
		destination.store(std::bit_cast<std::uint32_t>(value), std::memory_order_relaxed);
	}

	float LoadFloat(const std::atomic<std::uint32_t>& source) noexcept {
		return std::bit_cast<float>(source.load(std::memory_order_relaxed));
	}

	OverlayStage CurrentStage() noexcept {
		return static_cast<OverlayStage>(g_state.load(std::memory_order_relaxed) & 0xFFu);
	}

	LevelStatus CurrentStatus() noexcept {
		return static_cast<LevelStatus>((g_state.load(std::memory_order_relaxed) >> 8) & 0xFFu);
	}

	const char* CaptureModeName(CaptureMode mode) noexcept {
		switch (mode) {
		case CaptureMode::Asio: return "ASIO";
		case CaptureMode::Wasapi: return "WASAPI";
		default: return "UNKNOWN INPUT";
		}
	}

	constexpr std::string_view kUnknownInputLine = "UNKNOWN INPUT (device name unavailable)";

	bool HooksEnabled() noexcept {
		return g_enabled.load(std::memory_order_acquire) != 0;
	}

	struct InputTrimBuffer {
		float* samples;
		std::uint32_t channelMask;
		std::uint32_t state;
		std::uint16_t maxFrames;
		std::uint16_t validFrames;
	};
	struct InputTrimStream {
		std::uint32_t vtable;
		std::uintptr_t callback;
		std::uint32_t unknown;
		std::uint32_t id;
		std::uint8_t reserved[8];
		WAVEFORMATEXTENSIBLE format;
	};
	static_assert(offsetof(InputTrimBuffer, maxFrames) == 0x0C);
	static_assert(offsetof(InputTrimBuffer, validFrames) == 0x0E);
	static_assert(offsetof(InputTrimStream, format) == 0x18);
	static_assert(offsetof(InputTrimStream, id) == 0x0C);

	std::uint32_t NextInputTrimId() noexcept {
		const auto id = InputTrimPolicy::ReserveId(g_inputTrimSequence);
		if (!id)
			g_inputTrimIdExhausted.store(true, std::memory_order_release);
		return id;
	}

	std::atomic<bool> g_inputTrimEnabled{ false };

	std::uint32_t PublishInputTrim(std::uint64_t selected) noexcept {
		const auto id = NextInputTrimId();
		const bool enabled = g_inputTrimEnabled.load(std::memory_order_acquire);
		const auto bits = enabled && selected
			? static_cast<std::uint32_t>(selected)
			: InputTrimPolicy::kNoTrim;
		InputTrimPolicy::Publish(g_trimApply, id, bits);
		return id;
	}

	bool CurrentTrimApplied() noexcept {
		const auto request = g_trimApply.load(std::memory_order_acquire);
		const auto id = static_cast<std::uint32_t>(request >> 32);
		return id && static_cast<std::uint32_t>(request) != InputTrimPolicy::kNoTrim
			&& !g_inputTrimBypass.load(std::memory_order_acquire)
			&& g_inputTrimAcknowledged.load(std::memory_order_acquire) == id
			&& g_trimApply.load(std::memory_order_acquire) == request;
	}

	InputTrimPolicy::Status ResultTrimStatus() noexcept {
		const auto id = static_cast<std::uint32_t>(g_resultTrimTicket.load(std::memory_order_acquire));
		const auto request = g_trimApply.load(std::memory_order_acquire);
		return InputTrimPolicy::ResultStatus(id, request,
			g_resultTrimBits.load(std::memory_order_relaxed),
			g_inputTrimAcknowledged.load(std::memory_order_acquire),
			g_inputTrimInstalled.load(std::memory_order_acquire) && HooksEnabled()
				&& !g_inputTrimIdExhausted.load(std::memory_order_acquire));
	}

	const char* ResultTrimStatusName() noexcept {
		switch (ResultTrimStatus()) {
		case InputTrimPolicy::Status::Applied: return "applied";
		case InputTrimPolicy::Status::Pending: return "pending";
		case InputTrimPolicy::Status::Superseded: return "superseded";
		default: return "unavailable";
		}
	}

	// Capture thread: no allocation, logging, locks or waits.
	void ApplyInputTrim(InputTrimBuffer* buffer, std::uint32_t copiedBytes) noexcept {
		if (g_inputTrimBypass.load(std::memory_order_acquire)
			|| g_inputTrimIdExhausted.load(std::memory_order_acquire))
			return;
		const auto request = g_trimApply.load(std::memory_order_acquire);
		const auto active = g_inputTrimActive.load(std::memory_order_acquire);
		const auto id = static_cast<std::uint32_t>(request >> 32);
		if (!id || static_cast<std::uint32_t>(active >> 32) != id
			|| static_cast<std::uint32_t>(request) == InputTrimPolicy::kNoTrim)
			return;
		const float gain = std::bit_cast<float>(static_cast<std::uint32_t>(active));
		if (g_trimApply.load(std::memory_order_acquire) == request
			&& InputTrimPolicy::ApplyFresh(buffer->samples, buffer->maxFrames,
				buffer->validFrames, copiedBytes, gain)
			&& g_trimApply.load(std::memory_order_acquire) == request)
			InputTrimPolicy::Acknowledge(g_inputTrimAcknowledged, id);
	}

	struct CaptureTapPlayer {
		// Capture thread only: the packet the tap last processed.
		InputTrimPolicy::PacketSignature last{};
		InputTrimPolicy::PeakWindow peak{};
		std::atomic<std::uint32_t> clips{};
	};
	std::array<CaptureTapPlayer, 2> g_captureTaps{};
	// The Automatic Pickup Switching setting, read on the render thread.
	std::atomic<bool> g_pickupAuto{ false };
	// The chip's Auto button asks MainThread to save the setting: 0 nothing, 1 off, 2 on.
	std::atomic<std::uint32_t> g_pickupAutoRequest{ 0 };
	// Toggled by the chip's key; the chip also shows in a song's pause menu.
	std::atomic<bool> g_pickupChipOpen{ false };
	std::atomic<std::uint32_t> g_pickupChipTick{};
	// The chip's rectangle in client pixels while it shows, for the mouse capture.
	std::array<std::atomic<std::int32_t>, 4> g_pickupChipRect{};
	// Player one's raw samples for the pickup worker, pushed only while it runs.
	PickupCapture::Ring g_pickupCapture;
	std::atomic<bool> g_pickupCaptureWanted{ false };
	// Game thread: when each player's input last clipped.
	std::array<std::uint32_t, 2> g_clipTick{};
	constexpr std::uint32_t kClipLatchMilliseconds = 2000;

	bool ClipLatched(std::uint32_t player) noexcept {
		return player < g_clipTick.size() && g_clipTick[player]
			&& GetTickCount() - g_clipTick[player] < kClipLatchMilliseconds;
	}

	// Runs after the game has copied the capture data and released its input lock, just before the
	// detector callback. A packet the game hands over again unchanged is left alone.
	void __cdecl CaptureTap(InputTrimStream* stream, InputTrimBuffer* buffer,
		std::uint32_t copiedBytes) noexcept {
		if (!HooksEnabled())
			return;
		__try {
			if (!stream || !buffer || stream->callback != g_inputTrimDetectorCallback || stream->id >= 10)
				return;
			const auto* modes = reinterpret_cast<const std::uint32_t*>(g_inputTrimModeTable);
			const int player = InputTrimPolicy::PlayerOf(modes, stream->id);
			if (player < 0 || !InputTrimPolicy::IsMonoFloat(stream->format))
				return;
			const auto frames = InputTrimPolicy::CapturedFrames(buffer->maxFrames,
				buffer->validFrames, copiedBytes);
			if (!buffer->samples || !frames)
				return;
			auto& tap = g_captureTaps[static_cast<std::size_t>(player)];
			if (InputTrimPolicy::IsReissued(tap.last, buffer->samples, frames))
				return;
			// Clips are judged on the raw samples, before any trim.
			const float peak = InputTrimPolicy::PacketPeak(buffer->samples, frames);
			InputTrimPolicy::RecordPeak(tap.peak, peak, GetTickCount());
			if (InputTrimPolicy::IsClippingPeak(peak))
				tap.clips.fetch_add(1, std::memory_order_release);
			// The pickup model reads the untrimmed signal it was trained on.
			if (player == 0 && g_pickupCaptureWanted.load(std::memory_order_relaxed))
				g_pickupCapture.Push({ buffer->samples, frames }, stream->format.Format.nSamplesPerSec);
			if (player == 0)
				ApplyInputTrim(buffer, copiedBytes);
			tap.last = InputTrimPolicy::Sign(buffer->samples, frames);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return;
		}
	}

	// Replaces MOV EAX,[ESI+4]; TEST EAX,EAX (the detector callback check). ESI is the input, EBX
	// its buffer, EDI the bytes copied. The floating-point state is preserved across the tap.
	__declspec(naked) void CaptureTapThunk() {
		__asm {
			pushad
			mov ebx, esp
			sub esp, 528
			and esp, 0FFFFFFF0h
			fxsave [esp]
			push dword ptr [ebx]
			push dword ptr [ebx + 16]
			push dword ptr [ebx + 4]
			call CaptureTap
			add esp, 12
			fxrstor [esp]
			mov esp, ebx
			popad
			mov eax, dword ptr [esi + 4]
			test eax, eax
			jmp dword ptr [g_inputTrimContinue]
		}
	}

	// Both overlays run every frame; the menu name is read at most ten times a second.
	// Render thread only.
	const std::string& CachedCurrentMenu() {
		static std::string menu;
		static std::uint32_t tick = 0;
		const std::uint32_t now = GetTickCount();
		if (!tick || now - tick >= 100) {
			menu = GameState::ReadCurrentMenu();
			tick = now;
		}
		return menu;
	}

	int FloorOffset(std::uint32_t player) noexcept {
		if (player == 0 && InstrumentPolicy::UsesInstrumentOffset(
			g_instrumentCalibrationStage.load(std::memory_order_acquire)))
			return g_instrumentCalibrationOffset.load(std::memory_order_relaxed);
		return g_offsetDb[player].load(std::memory_order_relaxed);
	}

	float SavedFloorDb(const FloorState& floor, int offsetDb,
		CalibrationPolicy::FloorRule* rule = nullptr) noexcept {
		return CalibrationPolicy::FloorFromReadings(floor.medianDb, floor.jitter, floor.p99Db,
			offsetDb, rule);
	}

	void CancelInstrumentCalibration() noexcept {
		auto stage = g_instrumentCalibrationStage.load(std::memory_order_acquire);
		while (stage == InstrumentCalibrationStage::Measuring) {
			if (g_instrumentCalibrationStage.compare_exchange_weak(stage, InstrumentCalibrationStage::Idle,
				std::memory_order_acq_rel))
				return;
		}
	}

	bool IsManualGain() noexcept {
		return g_manualGain.load(std::memory_order_relaxed) != 0;
	}

	void Publish(OverlayStage stage, LevelStatus status, std::uint32_t player,
		float levelDb, float gain, float jitterDb, float progress,
		float peakDb = -96.0f, bool peakReady = false) noexcept {
		// A clip keeps the warning up for two seconds, whatever the held level shows.
		if (ClipLatched(player))
			status = LevelStatus::Clipping;
		StoreFloat(g_levelBits, levelDb);
		StoreFloat(g_gainBits, gain);
		g_overlayPlayer.store(player, std::memory_order_relaxed);
		const std::uint32_t manual = IsManualGain() ? 1u : 0u;
		const std::uint32_t floorReady = player < kPlayerCount
			&& g_floors[player].ready.load(std::memory_order_acquire) ? 1u : 0u;
		g_state.store(static_cast<std::uint32_t>(stage)
			| (static_cast<std::uint32_t>(status) << 8) | (manual << 16) | (floorReady << 17),
			std::memory_order_release);
		if (player < kPlayerCount) {
			const auto now = GetTickCount();
			const float truePeak = g_inputTrimInstalled.load(std::memory_order_acquire)
				? InputTrimPolicy::HeldPeak(g_captureTaps[player].peak, now) : 0.0f;
			auto& state = g_players[player];
			if (stage == OverlayStage::InputGain || stage == OverlayStage::Validation) {
				state.loudPeak = (std::max)(state.loudPeak, truePeak);
				const auto clips = g_captureTaps[player].clips.load(std::memory_order_acquire);
				if (!state.loudClipBaseKnown) {
					state.loudClipBase = clips;
					state.loudClipBaseKnown = true;
				}
				if (clips != state.loudClipBase || status == LevelStatus::Clipping)
					state.clippedWhileLoud = true;
			}
			auto& slot = g_overlay[player];
			StoreFloat(slot.truePeakBits, truePeak);
			slot.clippedWhileLoud.store(state.clippedWhileLoud ? 1u : 0u, std::memory_order_relaxed);
			StoreFloat(slot.loudPeakBits, state.loudPeak);
			StoreFloat(slot.acceptedLevelBits, state.loudLevelReady
				? state.loudLevelDb : std::numeric_limits<float>::quiet_NaN());
			StoreFloat(slot.levelBits, levelDb);
			StoreFloat(slot.gainBits, gain);
			StoreFloat(slot.jitterBits, jitterDb);
			StoreFloat(slot.progressBits, progress);
			StoreFloat(slot.peakBits, peakDb);
			slot.peakReady.store(peakReady ? 1u : 0u, std::memory_order_relaxed);
			const std::uint32_t playerFloorReady = slot.floorReady.load(std::memory_order_relaxed) ? 1u : 0u;
			slot.state.store(static_cast<std::uint32_t>(stage)
				| (static_cast<std::uint32_t>(status) << 8) | (manual << 16) | (playerFloorReady << 17),
				std::memory_order_release);
			slot.tick.store(GetTickCount(), std::memory_order_release);
		}
		g_lastSeenTick.store(GetTickCount(), std::memory_order_release);
	}

	bool HasRecentCalibrationPublication() noexcept {
		const auto lastSeen = g_lastSeenTick.load(std::memory_order_acquire);
		return lastSeen && GetTickCount() - lastSeen < 600;
	}

	bool ReadPlayerDsp(std::uint32_t player, std::uintptr_t& detector, std::uintptr_t& dsp) noexcept {
		std::uintptr_t root = 0;
		return MemUtil::TryRead(g_detectorGlobal, root) && root
			&& MemUtil::TryRead(root + 0x10 + player * kGainStride, detector) && detector
			&& MemUtil::TryRead(detector + 4, dsp) && dsp;
	}

	bool ReadPlayer(std::uintptr_t meter, std::uint32_t player, PlayerReading& reading) noexcept {
		if (!meter || player >= kPlayerCount)
			return false;

		const std::uintptr_t playerOffset = static_cast<std::uintptr_t>(player) * kGainStride;
		std::uint32_t channel = 5;
		if (!MemUtil::TryRead(meter + 0x30C + playerOffset, channel) || channel == 5)
			return false;
		if (!ReadPlayerDsp(player, reading.detector, reading.dsp)
			|| !MemUtil::TryRead(meter + 0x6F4 + playerOffset, reading.ringIndex)
			|| !MemUtil::TryRead(meter + 0x754 + playerOffset, reading.gain)
			|| !MemUtil::TryRead(reading.dsp + 0xCE8, reading.levelDb)
			|| !MemUtil::TryRead(reading.dsp + 0xD3C, reading.volumePercent)
			|| !std::isfinite(reading.gain) || !std::isfinite(reading.levelDb)
			|| !std::isfinite(reading.volumePercent))
			return false;

		reading.levelDb = std::clamp(reading.levelDb, -96.0f, 0.0f);
		// The capture tap sees every raw sample before trim; the detector buffer is the fallback.
		reading.clipCount = g_inputTrimInstalled.load(std::memory_order_acquire)
			? g_captureTaps[player].clips.load(std::memory_order_acquire)
			: g_rmsSamples[player].clipping.load(std::memory_order_acquire);
		reading.clipping = reading.clipCount != g_players[player].lastClipCount;
		if (reading.clipping)
			g_clipTick[player] = GetTickCount();
		return true;
	}

	float ReadFrameDelta() noexcept {
		std::uintptr_t clock = 0;
		float delta = 0.0f;
		if (!MemUtil::TryRead(g_clockGlobal, clock) || !clock
			|| !MemUtil::TryRead(clock + 0xC0, delta))
			return 0.0f;
		return CalibrationPolicy::FrameDelta(delta);
	}

	bool StoreProgress(std::uintptr_t meter, std::uint32_t player,
		float elapsedSeconds, float progress) noexcept {
		if (!meter || player >= kPlayerCount)
			return false;

		const std::uintptr_t progressBase = meter + static_cast<std::uintptr_t>(player) * kProgressStride;
		__try {
			*reinterpret_cast<float*>(progressBase + 0x384) = elapsedSeconds;
			*reinterpret_cast<float*>(progressBase + 0x388) = CalibrationPolicy::kHoldSeconds;
			*reinterpret_cast<float*>(progressBase + 0x38C) = progress;
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool StoreMeterFloat(std::uintptr_t address, float value) noexcept {
		__try {
			*reinterpret_cast<float*>(address) = value;
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	// A clip must not raise the meter peak enough to prevent fresh validation samples.
	void KeepMeterPeakThroughClip(std::uintptr_t meter, std::uint32_t player, PlayerState& state) noexcept {
		const bool clipLatched = ClipLatched(player);
		const auto meterPeakAddress = meter + 0x3B4 + static_cast<std::uintptr_t>(player) * 4;
		float meterPeakDb = 0.0f;
		if (!MemUtil::TryRead(meterPeakAddress, meterPeakDb) || !std::isfinite(meterPeakDb))
			return;
		const float keptPeakDb = CalibrationPolicy::MeterPeakAfterClip(meterPeakDb,
			state.cleanMeterPeakDb, clipLatched);
		if (keptPeakDb != meterPeakDb && StoreMeterFloat(meterPeakAddress, keptPeakDb)) {
			if (!state.meterPeakKept)
				LOG_INFO("(CALIBRATION) P" << (player + 1) << " clip raised the meter peak to "
					<< meterPeakDb << " dB; kept at " << keptPeakDb << " dB" << std::endl);
			state.meterPeakKept = true;
		}
		else if (!clipLatched) {
			state.cleanMeterPeakDb = meterPeakDb;
			state.meterPeakKept = false;
		}
	}

	// Start validation from an idle peak so the first pass cannot block fresh samples.
	void ResetMeterPeak(std::uintptr_t meter, std::uint32_t player) noexcept {
		const auto meterPeakAddress = meter + 0x3B4 + static_cast<std::uintptr_t>(player) * 4;
		float meterPeakDb = 0.0f;
		if (!MemUtil::TryRead(meterPeakAddress, meterPeakDb))
			return;
		if (StoreMeterFloat(meterPeakAddress, CalibrationPolicy::kMeterPeakIdleDb))
			LOG_INFO("(CALIBRATION) P" << (player + 1) << " play-normally step reset the meter peak from "
				<< meterPeakDb << " dB to " << CalibrationPolicy::kMeterPeakIdleDb << " dB" << std::endl);
	}

	void SyncTargetBar(std::uintptr_t meter, std::uint32_t player, float progress) noexcept {
		if (!g_targetBarSyncAvailable || !meter || player >= kPlayerCount)
			return;
		const auto base = meter + static_cast<std::uintptr_t>(player) * kProgressStride;
		std::uint32_t lower = 0, upper = 0;
		std::uintptr_t component = 0;
		if (!MemUtil::TryRead(base + 0x37C, lower) || !MemUtil::TryRead(base + 0x380, upper)
			|| !MemUtil::TryRead(meter + 0x3AC + player * 4, component) || !component)
			return;
		using UpdateTargetBar = void(__fastcall*)(std::uint32_t, std::uint32_t,
			void*, std::uint32_t, float);
		reinterpret_cast<UpdateTargetBar>(kUpdateTargetBar)(lower, 0,
			reinterpret_cast<void*>(component), upper, progress);
	}

	void ClearFloorResults() noexcept {
		for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
			g_floors[player].ready.store(false, std::memory_order_release);
		}

		for (auto& slot : g_overlay) {
			slot.floorReady.store(0, std::memory_order_relaxed);
			StoreFloat(slot.floorBits, -96.0f);
			StoreFloat(slot.floorJitterBits, 0.0f);
			StoreFloat(slot.floorP99Bits, 0.0f);
		}
	}

	void ResetFloorSamples() noexcept {
		g_runCompleted.store(0, std::memory_order_relaxed);
		for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
			auto& floor = g_floors[player];
			floor.window = {};
			floor.muteSet = 0;
			floor.windowMuteSet = 0;
			g_muteSteps[player] = {};
		}

		ClearFloorResults();
		for (auto& slot : g_overlay) {
			StoreFloat(slot.jitterBits, 0.0f);
			slot.notQuiet.store(0, std::memory_order_relaxed);
		}
	}

	void BeginFirstPass(std::uint32_t player, std::uint32_t now) noexcept {
		if (CurrentStage() != OverlayStage::InputGain || now - g_lastGainTick > 1000) {
			ResetFloorSamples();
			if (player == 0) {
				auto stage = g_instrumentCalibrationStage.load(std::memory_order_acquire);
				if (stage == InstrumentCalibrationStage::Idle
					&& g_selectedInstrumentAvailable.load(std::memory_order_acquire))
					g_instrumentCalibrationStage.compare_exchange_strong(stage, InstrumentCalibrationStage::Measuring,
						std::memory_order_acq_rel);
			}
			PlayerState& state = g_players[player];
			state.hasRingIndex = false;
			state.freshForGain = false;
			state.gainCallAttempted = false;
			state.applyGain = false;
			state.rampStepApplied = false;
			state.validationProgress = CalibrationPolicy::ResetHold();
			state.validationHolding = false;
			state.validationActive = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
			state.loudLevelDb = -96.0f;
			state.loudLevelReady = false;
			state.trimReady = false;
			state.trimDb = 0.0f;
			state.loudPeak = 0.0f;
			state.loudClipBaseKnown = false;
			state.clippedWhileLoud = false;
			state.cleanMeterPeakDb = std::numeric_limits<float>::quiet_NaN();
			state.meterPeakKept = false;
			g_clipTick[player] = 0;
			state.firstPassProgress = CalibrationPolicy::ResetHold();
			g_state.store(static_cast<std::uint32_t>(OverlayStage::InputGain)
				| (static_cast<std::uint32_t>(LevelStatus::SignalNeeded) << 8),
				std::memory_order_release);
			auto& slot = g_overlay[player];
			StoreFloat(slot.peakBits, state.firstPassProgress.detectorPeakDb);
			slot.peakReady.store(0, std::memory_order_release);
			slot.state.store(static_cast<std::uint32_t>(OverlayStage::InputGain)
				| (static_cast<std::uint32_t>(LevelStatus::SignalNeeded) << 8),
				std::memory_order_release);
		}
		g_lastGainTick = now;
	}

	void BeginMuteStep(std::uint32_t player, std::uint32_t muteSet,
		std::uint32_t now) noexcept {
		auto& step = g_muteSteps[player];
		step.startTick = now;
		step.lastTick = now;
		step.muteSet = muteSet;
		step.active = true;

		auto& floor = g_floors[player];
		floor.window = {};
		floor.windowMuteSet = muteSet;
		floor.generation = g_rmsSamples[player].generation.load(std::memory_order_acquire);
		if (muteSet == 3) {
			floor.ready.store(false, std::memory_order_release);
			floor.muteSet = 0;
			auto& slot = g_overlay[player];
			slot.floorReady.store(0, std::memory_order_release);
			StoreFloat(slot.floorBits, -96.0f);
			StoreFloat(slot.floorJitterBits, 0.0f);
		}
		g_overlay[player].notQuiet.store(0, std::memory_order_relaxed);
	}

	void EnsureMuteStep(std::uint32_t player, std::uint32_t muteSet,
		std::uint32_t now) noexcept {
		auto& step = g_muteSteps[player];
		if (!step.active || step.muteSet != muteSet)
			BeginMuteStep(player, muteSet, now);
		else
			step.lastTick = now;
	}

	void __fastcall SamplePlayerFloor(std::uint32_t player) noexcept {
		if (!HooksEnabled() || player >= kPlayerCount)
			return;
		auto& sample = g_rmsSamples[player];
		auto& floor = g_floors[player];
		const auto generation = sample.generation.load(std::memory_order_acquire);
		if (!generation || generation == floor.generation)
			return;
		floor.generation = generation;
		const float rms = LoadFloat(sample.bits);
		if (!std::isfinite(rms) || rms <= 0.0f)
			return;
		const auto now = GetTickCount();
		floor.lastTick = now;
		const float levelDb = 20.0f * std::log10(rms);
		g_overlay[player].notQuiet.store(levelDb > CalibrationPolicy::kMuteCeilingDb ? 1u : 0u,
			std::memory_order_relaxed);
		if (floor.window.ready)
			return;
		if (floor.window.sampleCount >= floor.samples.size()) {
			CalibrationPolicy::RestartMuteWindow(floor.window, levelDb, now);
			floor.windowMuteSet = g_muteSteps[player].muteSet;
			return;
		}

		const std::size_t previousCount = floor.window.sampleCount;
		const auto result = CalibrationPolicy::AdvanceMuteWindow(floor.window, levelDb, now);
		if (floor.window.sampleCount > previousCount)
			floor.samples[previousCount] = levelDb;
		if (result == CalibrationPolicy::MuteSampleResult::Restarted) {
			floor.windowMuteSet = g_muteSteps[player].muteSet;
			return;
		}
		if (result != CalibrationPolicy::MuteSampleResult::Ready)
			return;

		const auto measurement = CalibrationPolicy::MeasureFloor(floor.samples,
			floor.window.sampleCount);
		const int offset = FloorOffset(player);
		const float candidateFloor = CalibrationPolicy::FloorFromReadings(
			measurement.medianDb, measurement.jitterDb, measurement.p99Db, offset);
		const float selectedFloor = SavedFloorDb(floor, offset);
		if (!floor.ready.load(std::memory_order_acquire) || candidateFloor > selectedFloor) {
			floor.medianDb = measurement.medianDb;
			floor.jitter = measurement.jitterDb;
			floor.p99Db = measurement.p99Db;
			floor.muteSet = floor.windowMuteSet;
			floor.ready.store(true, std::memory_order_release);
			auto& slot = g_overlay[player];
			StoreFloat(slot.floorBits, floor.medianDb);
			StoreFloat(slot.floorJitterBits, floor.jitter);
			StoreFloat(slot.floorP99Bits, floor.p99Db);
			slot.floorReady.store(1, std::memory_order_release);
		}
	}

	// Bar fill for the mute step, 100 once it may end; ticks while the step runs.
	float MuteStepPercent(std::uint32_t player) noexcept {
		if (player >= kPlayerCount)
			return 100.0f;
		const auto now = GetTickCount();
		auto& step = g_muteSteps[player];
		step.lastTick = now;
		const auto& window = g_floors[player].window;
		const unsigned windowMilliseconds = window.collecting
			? now - window.collectionStartTick : 0;
		return CalibrationPolicy::MuteStepPercent(window.collecting, window.ready,
			windowMilliseconds, now - step.startTick);
	}

	void __fastcall SampleMultiplayerFloor(std::uint32_t player) noexcept {
		if (player >= kPlayerCount)
			return;
		const auto now = GetTickCount();
		const auto& step = g_muteSteps[player];
		if (step.active && step.muteSet == 3 && now - step.lastTick > 500)
			BeginMuteStep(player, 3, now);
		else
			EnsureMuteStep(player, 3, now);
		SamplePlayerFloor(player);
	}

	__declspec(naked) void MultiplayerMuteP1() {
		__asm {
			pushfd
			pushad
			xor ecx, ecx
			call SampleMultiplayerFloor
			popad
			popfd
			jmp dword ptr [g_areStringsMuted]
		}
	}

	__declspec(naked) void MultiplayerMuteP2() {
		__asm {
			pushfd
			pushad
			mov ecx, 1
			call SampleMultiplayerFloor
			popad
			popfd
			jmp dword ptr [g_areStringsMuted]
		}
	}

	std::uint32_t ObserveFreshSignal(PlayerState& state, const PlayerReading& reading) noexcept {
		const bool advanced = state.hasRingIndex && reading.ringIndex != state.lastRingIndex;
		state.lastRingIndex = reading.ringIndex;
		state.hasRingIndex = true;
		state.freshForGain = advanced && reading.levelDb > -96.0f;
		return state.freshForGain ? 1u : 0u;
	}

	bool HasFreshSignal(const PlayerState& state, const PlayerReading& reading) noexcept {
		return state.hasRingIndex && reading.ringIndex != state.lastRingIndex && reading.levelDb > -96.0f;
	}

	// The graph needle consumes the update argument; +0x38C remains the hold fill.
	float MapIntensityMeterLine(std::uint32_t player, std::uintptr_t meter, float value) noexcept {
		if (player >= kPlayerCount || !meter)
			return value;

		unsigned char validationFlag = 0;
		unsigned char secondPassFlag = 0;
		const auto progressBase = meter + static_cast<std::uintptr_t>(player) * kProgressStride;
		std::uint32_t lower = 0;
		std::uint32_t upper = 0;
		if (!MemUtil::TryRead(meter + 0x320 + player, validationFlag)
			|| !MemUtil::TryRead(meter + 0x31E + player, secondPassFlag)
			|| !MemUtil::TryRead(progressBase + 0x37C, lower)
			|| !MemUtil::TryRead(progressBase + 0x380, upper))
			return value;

		const float lowerBound = static_cast<float>(lower);
		const float upperBound = static_cast<float>(upper);
		if (CalibrationPolicy::IsMutePass(validationFlag != 0, secondPassFlag != 0)) {
			const auto& floor = g_floors[player];
			if (!floor.ready.load(std::memory_order_acquire) || GetTickCount() - floor.lastTick >= 500)
				return value;

			return CalibrationPolicy::ClampMeterLineToBand(value, lowerBound, upperBound);
		}

		const PlayerState& state = g_players[player];
		PlayerReading reading{};
		if (!ReadPlayer(meter, player, reading))
			return value;

		const bool clipping = reading.clipping;
		float levelDb = reading.levelDb;
		if (validationFlag && secondPassFlag) {
			const bool fresh = HasFreshSignal(state, reading);
			const bool useDetectorPeak = CalibrationPolicy::HoldsDetectorPeak(
				static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire)));
			const auto hold = CalibrationPolicy::AdvanceHold(state.validationProgress,
				reading.levelDb, ReadFrameDelta(), fresh, clipping, useDetectorPeak);
			if (!hold.counting)
				return value;

			if (useDetectorPeak && hold.detectorPeakReady)
				levelDb = hold.detectorPeakDb;
		}
		else if (!validationFlag && !secondPassFlag) {
			const auto& hold = state.firstPassProgress;
			if (!hold.counting || clipping)
				return value;

			if (!hold.detectorPeakReady)
				return value;
			levelDb = hold.detectorPeakDb;
		}
		else {
			return value;
		}

		return CalibrationPolicy::MapLineLevelToBand(value, levelDb, lowerBound, upperBound);
	}

	using AddToGain = float(__fastcall*)(std::uint32_t, std::uintptr_t, float);
	using EnableInput = void(__fastcall*)(std::uintptr_t, std::uint32_t, float);
	using SetPropertyFloat = void(__cdecl*)(std::uint32_t, const char*, float);

	float CallAddToGain(std::uint32_t player, std::uintptr_t meter, float amount) noexcept {
		return reinterpret_cast<AddToGain>(kAddToGainClamped)(player, meter, amount);
	}

	void CallEnableInput(std::uintptr_t meter, std::uint32_t player, float gain) noexcept {
		reinterpret_cast<EnableInput>(kEnableInputForPlayerSlot)(meter, player, gain);
	}

	// The getter takes the player in ECX and returns the float in ST0 with a plain RET; tail-call it so the
	// cdecl caller pops both arguments.
	__declspec(naked) float __cdecl ReadStoredGain(std::uintptr_t, std::uint32_t) {
		__asm {
			mov ecx, dword ptr [esp + 8]
			jmp dword ptr [esp + 4]
		}
	}

	std::uintptr_t g_handleMissionDialog = 0x00668360;
	void __fastcall PrepareMissionCalibration(std::uintptr_t menu) noexcept;

	__declspec(naked) void MissionCalibrationCall() {
		__asm {
			pushfd
			pushad
			mov ecx, esi
			call PrepareMissionCalibration
			popad
			popfd
			jmp dword ptr [g_handleMissionDialog]
		}
	}

	// True when the span's bytes are in the live Learn & Play image at its RVA.
	bool LpSpanMatches(const LnpSites::Span& span) {
		std::vector<unsigned char> expected;
		return LnpSites::Expand(span.bytes, static_cast<std::uint32_t>(GameVersion::ModuleBase()), expected)
			&& MemUtil::MatchesBytes(GameVersion::ModuleBase() + span.rva, expected);
	}

	// Learn & Play's profile reader is plain cdecl: (player, key, float*) -> AL.
	std::uintptr_t g_lpReadProfileFloat = 0;

	// 2022 takes the player on the stack, Learn & Play in ECX; both leave the stack to the caller.
	__declspec(naked) int __cdecl CallGuitarClass(std::uintptr_t /*function*/, std::uint32_t /*player*/) {
		__asm {
			mov ecx, [esp + 8]
			push ecx
			call dword ptr [esp + 8]
			add esp, 4
			ret
		}
	}

	bool ReadCurrentProfileFloat(const char* key, float* value, std::uint32_t player) noexcept {
		bool found = false;
		if (g_lpReadProfileFloat) {
			__try {
				found = reinterpret_cast<bool(__cdecl*)(std::uint32_t, const char*, float*)>(
					g_lpReadProfileFloat)(player, key, value);
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				return false;
			}
			return found && std::isfinite(*value);
		}

		__try {
			__asm {
				mov eax, player
				push value
				push key
				call dword ptr [g_readProfileFloat]
				add esp, 8
				mov found, al
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
		return found && std::isfinite(*value);
	}

	void SampleCurrentInstrument() noexcept {
		const auto now = GetTickCount();
		if (!HooksEnabled() || !g_readProfileFloat
			|| now - g_currentInstrumentTick.load(std::memory_order_relaxed) < 250)
			return;

		auto name = ProfileAutoLoadMod::SignedInProfileName(0);
		{
			std::unique_lock lock(g_instrumentProfileNameMutex, std::try_to_lock);
			if (lock.owns_lock())
				g_instrumentProfileName = std::move(name);
		}

		const int guitarClass = CallGuitarClass(Offsets::func_resolveGuitarClass.GetValue(), 0);
		const bool resolved = guitarClass == 1 || guitarClass == 2;
		const bool bass = guitarClass == 2;
		float floor = 0.0f;
		const bool floorKnown = resolved && ReadCurrentProfileFloat(bass ? "NoiseFloorBass" : "NoiseFloor", &floor);
		float gain = 0.0f;
		const bool gainKnown = resolved && ReadCurrentProfileFloat(
			bass ? "InputVolumeCalibrationBass" : "InputVolumeCalibration", &gain);
		std::uintptr_t detector = 0, dsp = 0;
		float level = 0.0f;
		const bool levelKnown = ReadPlayerDsp(0, detector, dsp)
			&& MemUtil::TryRead(dsp + 0xCE8, level) && std::isfinite(level);
		StoreFloat(g_currentInstrumentFloorBits, floor);
		StoreFloat(g_currentInstrumentGainBits, gain);
		StoreFloat(g_currentInstrumentLevelBits, levelKnown ? level + CalibrationPolicy::kDetectorToInputRmsDb : 0.0f);
		g_currentInstrumentBass.store(bass, std::memory_order_relaxed);
		g_currentInstrumentKnown.store((floorKnown ? 1u : 0u)
			| (gainKnown ? 2u : 0u) | (levelKnown ? 4u : 0u)
			| (resolved ? 8u : 0u), std::memory_order_relaxed);
		g_currentInstrumentTick.store(now, std::memory_order_release);
	}

	struct CaptureEndpoint {
		char name[128]{};
		IAudioEndpointVolume* volume = nullptr;
		int id = -1;
	};

	struct CaptureRegistryEntrySnapshot {
		int id = -1;
		bool active = false;
		char name[128]{};
	};

	struct CaptureRegistrySnapshot {
		std::array<CaptureRegistryEntrySnapshot, InputLabelPolicy::kInputCount> entries{};
		std::array<std::uint32_t, InputLabelPolicy::kInputCount> modes{};
	};

	// This follows the game's GetInputByInputID -> SetGain -> endpoint-volume path.
	bool ReadCaptureEndpoint(CaptureEndpoint& capture) noexcept {
		if (!g_captureReaderAvailable.load(std::memory_order_acquire))
			return false;
		const int selected = g_selectedInputId.load(std::memory_order_acquire);
		if (selected < 0)
			return false;
		__try {
			std::uintptr_t found = 0;
			for (unsigned i = 0; i < 10; ++i) {
				const auto entry = g_captureRegistry + i * 0x214u;
				if (!*reinterpret_cast<const unsigned char*>(entry + 0x210))
					continue;
				const auto input = *reinterpret_cast<const std::uintptr_t*>(entry + 0x214);
				if (!input || *reinterpret_cast<const std::uintptr_t*>(input) != g_captureVtable
					|| !*reinterpret_cast<const unsigned char*>(input + 0x13))
					continue;
				const int id = *reinterpret_cast<const int*>(input + 0xC);
				if (id != selected)
					continue;
				if (found)
					return false;
				found = input;
				capture.id = id;
			}
			if (!found)
				return false;
			bool terminated = false;
			for (unsigned i = 0; i < sizeof(capture.name); ++i) {
				capture.name[i] = *reinterpret_cast<const char*>(found + 0x4064 + i);
				if (!capture.name[i]) {
					terminated = true;
					break;
				}
			}
			if (!terminated || !capture.name[0])
				return false;
			const auto stream = *reinterpret_cast<const std::uintptr_t*>(found + 0x4048);
			if (!stream)
				return false;
			capture.volume = *reinterpret_cast<IAudioEndpointVolume* const*>(stream + 0x1FC);
			if (capture.volume)
				capture.volume->AddRef();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			capture.volume = nullptr;
			return false;
		}
	}

	bool ReadCaptureRegistry(CaptureRegistrySnapshot& snapshot) noexcept {
		if (!g_captureReaderAvailable.load(std::memory_order_acquire)
			|| !g_captureRegistry || !g_captureVtable || !g_captureModeTable)
			return false;

		__try {
			for (std::size_t i = 0; i < snapshot.entries.size(); ++i) {
				auto& copied = snapshot.entries[i];
				copied.id = -1;
				copied.active = false;
				copied.name[0] = '\0';

				const auto entry = g_captureRegistry + i * 0x214u;
				if (!*reinterpret_cast<const unsigned char*>(entry + 0x210))
					continue;
				const auto input = *reinterpret_cast<const std::uintptr_t*>(entry + 0x214);
				if (!input || *reinterpret_cast<const std::uintptr_t*>(input) != g_captureVtable
					|| !*reinterpret_cast<const unsigned char*>(input + 0x13))
					continue;

				copied.id = *reinterpret_cast<const int*>(input + 0xC);
				copied.active = true;
				bool terminated = false;
				for (unsigned character = 0; character < sizeof(copied.name); ++character) {
					copied.name[character] = *reinterpret_cast<const char*>(input + 0x4064 + character);
					if (!copied.name[character]) {
						terminated = true;
						break;
					}
				}
				if (!terminated)
					return false;
			}

			for (std::size_t id = 0; id < snapshot.modes.size(); ++id)
				snapshot.modes[id] = *reinterpret_cast<const std::uint32_t*>(g_captureModeTable + id * 4u);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
		return true;
	}

	int AsioInputIndex(const char* name) noexcept {
		for (int i = 0; i < 3; ++i) {
			const char* names[] = { "{ASIO IN 0}", "{ASIO IN 1}", "{ASIO IN 2}" };
			if (std::strcmp(name, names[i]) == 0)
				return i;
		}
		return -1;
	}

	void LoadRsAsioInputConfig() {
		g_rsAsioIniLoaded = false;
		g_rsAsioEnabled = false;
		g_asioInputEnabled.fill(false);
		g_softwareEndpointVolumeEnabled.fill(false);
		for (auto& driver : g_asioInputDriverNames)
			driver.clear();

		CSimpleIniA ini;
		if (ini.LoadFile(PathNextToGame(L"RS_ASIO.ini").c_str()) < 0)
			return;

		g_rsAsioIniLoaded = true;
		g_rsAsioEnabled = ini.GetBoolValue("Config", "EnableAsio", false);
		constexpr const char* sections[] = { "Asio.Input.0", "Asio.Input.1", "Asio.Input.Mic" };
		for (std::size_t i = 0; i < g_asioInputEnabled.size(); ++i) {
			const char* driver = ini.GetValue(sections[i], "Driver", "");
			g_asioInputEnabled[i] = driver[0] != '\0';
			if (!g_asioInputEnabled[i])
				continue;

			const char* displayDriver = driver;
			if (std::strcmp(driver, "RS-ASIO Bridge") == 0) {
				const char* bridgeDriver = ini.GetValue("Asio.Bridge", "Driver", "");
				if (bridgeDriver[0])
					displayDriver = bridgeDriver;
			}
			g_asioInputDriverNames[i] = displayDriver;
			g_softwareEndpointVolumeEnabled[i] = ini.GetBoolValue(
				sections[i], "EnableSoftwareEndpointVolumeControl", true);
		}
	}

	bool RsAsioSoftwareEndpointVolumeEnabled(int inputIndex, bool moduleLoaded) noexcept {
		if (inputIndex < 0 || inputIndex >= static_cast<int>(g_asioInputEnabled.size()))
			return false;

		const auto index = static_cast<std::size_t>(inputIndex);
		return moduleLoaded && g_rsAsioIniLoaded && g_rsAsioEnabled
			&& g_asioInputEnabled[index] && g_softwareEndpointVolumeEnabled[index];
	}

	bool CaptureVolumeAvailable(const CaptureEndpoint& capture) noexcept {
		if (!capture.volume)
			return false;

		float scalar = 0.0f;
		return SUCCEEDED(capture.volume->GetMasterVolumeLevelScalar(&scalar))
			&& std::isfinite(scalar) && scalar >= 0.0f && scalar <= 1.0f;
	}

	std::string BoundedLogText(const char* value) {
		std::string text;
		if (!value)
			return text;

		for (std::size_t i = 0; i < 64 && value[i]; ++i) {
			const auto character = static_cast<unsigned char>(value[i]);
			text.push_back(character >= 0x20 && character <= 0x7E
				? static_cast<char>(character) : '?');
		}
		return text;
	}

	void ApplyPendingTrim() noexcept {
		const auto request = g_trimApply.load(std::memory_order_acquire);
		const auto id = static_cast<std::uint32_t>(request >> 32);
		static std::uint32_t preparedId = 0;
		if (!id || id == preparedId)
			return;
		const auto bits = static_cast<std::uint32_t>(request);
		if (bits == InputTrimPolicy::kNoTrim) {
			g_inputTrimActive.store((static_cast<std::uint64_t>(id) << 32)
				| std::bit_cast<std::uint32_t>(1.0f), std::memory_order_release);
			preparedId = id;
			return;
		}
		const float trim = std::bit_cast<float>(bits);
		if (!std::isfinite(trim)) {
			preparedId = id;
			return;
		}
		const float gain = CalibrationPolicy::TrimGain(trim);
		if (g_trimApply.load(std::memory_order_acquire) != request)
			return;
		g_inputTrimActive.store((static_cast<std::uint64_t>(id) << 32)
			| std::bit_cast<std::uint32_t>(gain), std::memory_order_release);
		preparedId = id;
		LOG_INFO("(INSTRUMENT) relative input trim=" << trim << " dB queued; endpoint volume unchanged" << std::endl);
	}

	void ApplySelectedInstrument() noexcept {
		if (!HooksEnabled() || !g_readProfileFloat || !g_updateInputRtpcs)
			return;
		auto packed = g_instrumentApply.load(std::memory_order_acquire);
		if (!packed)
			return;
		const int guitarClass = CallGuitarClass(Offsets::func_resolveGuitarClass.GetValue(), 0);
		if (guitarClass != 1 && guitarClass != 2)
			return;

		const char* floorKey = InstrumentPolicy::FloorKey(guitarClass == 2);
		const char* gainKey = InstrumentPolicy::GainKey(guitarClass == 2);
		float currentFloor = 0.0f, currentGain = 0.0f;
		const bool floorKnown = ReadCurrentProfileFloat(floorKey, &currentFloor);
		const bool gainKnown = ReadCurrentProfileFloat(gainKey, &currentGain);
		if (!floorKnown && !gainKnown)
			return;
		if (!g_instrumentApply.compare_exchange_strong(packed, 0, std::memory_order_acq_rel))
			return;

		const float floor = std::bit_cast<float>(static_cast<std::uint32_t>(packed));
		const float gain = std::bit_cast<float>(static_cast<std::uint32_t>(packed >> 32));
		const bool writeFloor = InstrumentPolicy::DiffersOrUnknown(floorKnown, currentFloor, floor,
			InstrumentPolicy::kFloorTolerance);
		const bool writeGain = InstrumentPolicy::DiffersOrUnknown(gainKnown, currentGain, gain,
			InstrumentPolicy::kGainTolerance);
		if (!writeFloor && !writeGain)
			return;

		const auto setProperty = reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat);
		if (writeGain)
			setProperty(0, gainKey, gain);
		if (writeFloor)
			setProperty(0, floorKey, floor);
		using UpdateInputRtpcs = void(__cdecl*)(std::uint32_t, float, float);
		reinterpret_cast<UpdateInputRtpcs>(g_updateInputRtpcs)(0, gain, floor);
		g_currentInstrumentTick.store(0, std::memory_order_relaxed);
		SampleCurrentInstrument();
		LOG_INFO("(INSTRUMENT) applied " << floorKey << '=' << floor << (writeFloor ? " written" : " kept")
			<< ' ' << gainKey << '=' << gain << (writeGain ? " written" : " kept") << std::endl);
	}

	void __fastcall PrepareMissionCalibration([[maybe_unused]] std::uintptr_t menu) noexcept {
		SampleCurrentInstrument();
		ApplySelectedInstrument();

	}

	void __fastcall BeginInputCall(std::uintptr_t meter, std::uint32_t player, float gain) noexcept {
		if (HooksEnabled() && player < kPlayerCount) {
			if (player == 0) {
				g_inputTrimBypass.store(true, std::memory_order_release);
				g_inputTrimWaitingForCalibration.store(true, std::memory_order_release);
				const auto selected = g_selectedTrim.load(std::memory_order_acquire);
				PublishInputTrim(selected);
				g_selectedInputId.store(-1, std::memory_order_release);
				g_captureMode.store(static_cast<std::uint32_t>(CaptureMode::Unknown), std::memory_order_release);
			}
			if (player == 0 && g_captureReaderAvailable.load(std::memory_order_acquire)) {
				std::uint32_t mode = 5;
				if (MemUtil::TryRead(meter + 0x30C, mode) && mode != 5) {
					std::array<std::uint32_t, 10> modes{};
					bool read = true;
					for (std::size_t id = 0; id < modes.size(); ++id) {
						if (!MemUtil::TryRead(g_captureModeTable + id * 4, modes[id])) {
							read = false;
							break;
						}
					}
					if (read)
						g_selectedInputId.store(CalibrationPolicy::SelectedInputId(mode, modes),
							std::memory_order_release);
				}
			}
			if (IsManualGain()) {
				// ASIO input treats 1.0 as unity by design; use it when the endpoint gave no reading.
				gain = 1.0f;
			}
			else {
				// Start from the stored calibration, or the game's boot default, instead of the stock 0.4;
				// the loop then holds it until signal arrives.
				gain = CalibrationPolicy::StartingGain(ReadStoredGain(kGetNormalizedMicGain, player));
			}
			__try {
				*reinterpret_cast<float*>(meter + 0x754 + player * 4) = gain;
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				return;
			}
		}
		CallEnableInput(meter, player, gain);
	}

	float __fastcall GainStepCall(std::uint32_t player, std::uintptr_t meter, float stockStep) noexcept {
		if (!HooksEnabled())
			return CallAddToGain(player, meter, stockStep);

		if (player >= kPlayerCount)
			return CallAddToGain(player, meter, 0.0f);

		PlayerState& state = g_players[player];
		BeginFirstPass(player, GetTickCount());
		PlayerReading reading{};
		if (!ReadPlayer(meter, player, reading)) {
			state.gainCallAttempted = true;
			state.applyGain = false;
			state.firstPassProgress = CalibrationPolicy::ResetHold();
			Publish(OverlayStage::InputGain, LevelStatus::SignalNeeded, player,
				-96.0f, LoadFloat(g_overlay[player].gainBits), 0.0f, 0.0f,
				state.firstPassProgress.detectorPeakDb, state.firstPassProgress.detectorPeakReady);
			return CallAddToGain(player, meter, 0.0f);
		}

		const std::uintptr_t returnAddress = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
		const bool ramp = returnAddress == kRampGainReturn;
		const bool fresh = ramp
			? state.freshForGain : HasFreshSignal(state, reading);
		const bool clipping = reading.clipping;
		const bool manual = IsManualGain();
		const float step = ramp && state.rampStepApplied ? 0.0f
			: CalibrationPolicy::GainStep(reading.gain, reading.levelDb, ReadFrameDelta(), fresh, manual);
		state.rampStepApplied = false;
		state.gainCallAttempted = true;
		const float result = CallAddToGain(player, meter, step);
		state.applyGain = !manual && result != reading.gain;

		const bool useDetectorPeak = CalibrationPolicy::HoldsDetectorPeak(
			static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire)));
		const float statusLevel = useDetectorPeak && state.firstPassProgress.detectorPeakReady
			? (std::max)(reading.levelDb, state.firstPassProgress.detectorPeakDb) : reading.levelDb;
		const bool statusFresh = fresh || (useDetectorPeak && state.firstPassProgress.detectorPeakReady);
		const LevelStatus status = CalibrationPolicy::ClassifyLevel(statusLevel,
			result, manual, statusFresh, clipping);
		Publish(OverlayStage::InputGain, status, player, reading.levelDb, result,
			LoadFloat(g_overlay[player].jitterBits), state.firstPassProgress.percent,
			state.firstPassProgress.detectorPeakDb, useDetectorPeak && state.firstPassProgress.detectorPeakReady);
		return result;
	}

	void __fastcall EnableInputCall(std::uintptr_t meter, std::uint32_t player, float gain) noexcept {
		if (!HooksEnabled()) {
			CallEnableInput(meter, player, gain);
			return;
		}

		if (player >= kPlayerCount)
			return;

		PlayerState& state = g_players[player];
		const bool applyGain = state.applyGain;
		state.applyGain = false;
		if (applyGain && !IsManualGain())
			CallEnableInput(meter, player, gain);
	}

	bool CalibrationHooksEnabled() noexcept {
		return HooksEnabled();
	}

	void __fastcall UpdateFirstPassProgress(std::uint32_t player, std::uintptr_t meter,
		std::uintptr_t returnAddress) noexcept {
		if (player >= kPlayerCount || !meter)
			return;

		BeginFirstPass(player, GetTickCount());
		ApplyPendingFloor(player);

		PlayerState& state = g_players[player];
		PlayerReading reading{};
		const bool ramp = returnAddress == kRampTimerReturn;
		if (!ReadPlayer(meter, player, reading)) {
			state.firstPassProgress = CalibrationPolicy::ResetHold();
			state.freshForGain = false;
			state.rampStepApplied = ramp;
			StoreProgress(meter, player, 0.0f, 0.0f);
			Publish(OverlayStage::InputGain, LevelStatus::SignalNeeded, player,
				-96.0f, LoadFloat(g_overlay[player].gainBits), 0.0f, 0.0f,
				state.firstPassProgress.detectorPeakDb, state.firstPassProgress.detectorPeakReady);
			state.gainCallAttempted = false;
			return;
		}

		KeepMeterPeakThroughClip(meter, player, state);
		const bool fresh = ObserveFreshSignal(state, reading) != 0;
		const bool manual = IsManualGain();
		const float delta = ReadFrameDelta();
		if (ramp)
			state.rampStepApplied = true;
		const bool steerGain = ramp || !state.gainCallAttempted;
		if (steerGain && fresh && !manual) {
			const float step = CalibrationPolicy::GainStep(reading.gain, reading.levelDb,
				delta, fresh, false);
			if (step != 0.0f) {
				const float updatedGain = CallAddToGain(player, meter, step);
				if (updatedGain != reading.gain)
					CallEnableInput(meter, player, updatedGain);
				reading.gain = updatedGain;
			}
		}
		state.gainCallAttempted = false;
		state.applyGain = false;

		const bool clipping = reading.clipping;
		const bool useDetectorPeak = CalibrationPolicy::HoldsDetectorPeak(
			static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire)));
		const auto hold = CalibrationPolicy::AdvanceHold(state.firstPassProgress,
			reading.levelDb, delta, fresh, clipping, useDetectorPeak);
		state.firstPassProgress = hold;
		if (hold.accepted && !state.trimReady) {
			state.trimDb = CalibrationPolicy::FixedTrimDb(useDetectorPeak ? hold.detectorPeakDb : reading.levelDb);
			state.trimReady = true;
		}
		state.lastClipCount = reading.clipCount;
		StoreProgress(meter, player, hold.elapsedSeconds, hold.percent);

		const float statusLevel = useDetectorPeak && hold.detectorPeakReady
			? (std::max)(reading.levelDb, hold.detectorPeakDb) : reading.levelDb;
		const bool statusFresh = fresh || (useDetectorPeak && hold.detectorPeakReady);
		const LevelStatus status = CalibrationPolicy::ClassifyLevel(statusLevel,
			reading.gain, manual, statusFresh, clipping);
		Publish(OverlayStage::InputGain, status, player, reading.levelDb, reading.gain,
			LoadFloat(g_overlay[player].jitterBits), hold.percent, hold.detectorPeakDb,
			useDetectorPeak && hold.detectorPeakReady);
	}

	__declspec(naked) void FirstPassTimerCall() {
		__asm {
			pushfd
			pushad
			call CalibrationHooksEnabled
			test eax, eax
			jz original
			mov ecx, dword ptr [esp + 18h]
			mov edx, dword ptr [esp + 4]
			push dword ptr [esp + 24h]
			call UpdateFirstPassProgress
			popad
			popfd
			ret 8
		original:
			popad
			popfd
			push eax
			mov eax, dword ptr [kUpdateChannelTimerByLevelRange]
			xchg eax, dword ptr [esp]
			ret
		}
	}

	void __fastcall UpdateSecondPassProgress(std::uint32_t player, std::uintptr_t meter) noexcept {
		if (!HooksEnabled() || player >= kPlayerCount || !meter)
			return;
		ApplyPendingFloor(player);

		// The stock game reads the pump for the second loud pass only when both bytes are set
		// (UpdatePlayerCalibration 0x005EF62A); +0x320 alone is also set around the mute pass.
		unsigned char validationFlag = 0;
		unsigned char secondPassFlag = 0;
		if (!MemUtil::TryRead(meter + 0x320 + player, validationFlag)
			|| !MemUtil::TryRead(meter + 0x31E + player, secondPassFlag))
			return;
		const bool secondPass = validationFlag && secondPassFlag;
		PlayerState& state = g_players[player];
		if (!secondPass) {
			state.validationActive = false;
			state.validationProgress = CalibrationPolicy::ResetHold();
			state.validationHolding = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
			g_overlay[player].peakReady.store(0, std::memory_order_release);
			if (CalibrationPolicy::IsMutePass(validationFlag != 0, secondPassFlag != 0)) {
				const auto now = GetTickCount();
				EnsureMuteStep(player, 1, now);
				SamplePlayerFloor(player);
				auto& step = g_muteSteps[player];
				const auto& window = g_floors[player].window;
				const bool mayFinish = CalibrationPolicy::MuteStepMayFinish(
					window.ready, now - step.startTick);
				const float mutePercent = MuteStepPercent(player);
				StoreProgress(meter, player, mayFinish ? CalibrationPolicy::kHoldSeconds : 0.0f,
					mutePercent);
				SyncTargetBar(meter, player, mutePercent);
				const float rms = LoadFloat(g_rmsSamples[player].bits);
				if (std::isfinite(rms) && rms > 0.0f)
					Publish(OverlayStage::MuteStrings, LevelStatus::Adjusting, player,
						20.0f * std::log10(rms), LoadFloat(g_overlay[player].gainBits),
						LoadFloat(g_overlay[player].floorJitterBits), mutePercent);
			}
			else if (!validationFlag && secondPassFlag) {
				unsigned char completed = 1;
				if (MemUtil::TryRead(meter + 0x31C + player, completed) && !completed) {
					const auto now = GetTickCount();
					EnsureMuteStep(player, 2, now);
					SamplePlayerFloor(player);
					auto& step = g_muteSteps[player];
					const auto& window = g_floors[player].window;
					const bool mayFinish = CalibrationPolicy::MuteStepMayFinish(
						window.ready, now - step.startTick);
					const float mutePercent = MuteStepPercent(player);
					StoreProgress(meter, player, mayFinish ? CalibrationPolicy::kHoldSeconds : 0.0f,
						mutePercent);
					SyncTargetBar(meter, player, mutePercent);
					const float rms = LoadFloat(g_rmsSamples[player].bits);
					if (std::isfinite(rms) && rms > 0.0f)
						Publish(OverlayStage::MuteStrings, LevelStatus::Adjusting, player,
							20.0f * std::log10(rms), LoadFloat(g_overlay[player].gainBits),
							LoadFloat(g_overlay[player].floorJitterBits), mutePercent);
				}
				else {
					g_muteSteps[player].active = false;
				}
			}
			else {
				g_muteSteps[player].active = false;
			}
			return;
		}
		g_muteSteps[player].active = false;

		if (!state.validationActive) {
			state.validationProgress = CalibrationPolicy::ResetHold();
			state.validationHolding = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
			state.validationActive = true;
			state.cleanMeterPeakDb = std::numeric_limits<float>::quiet_NaN();
			state.meterPeakKept = false;
			ResetMeterPeak(meter, player);
		}

		PlayerReading reading{};
		if (!ReadPlayer(meter, player, reading)) {
			state.validationProgress = CalibrationPolicy::ResetHold();
			state.validationHolding = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
			StoreProgress(meter, player, 0.0f, 0.0f);
			Publish(OverlayStage::Validation, LevelStatus::SignalNeeded, player,
				-96.0f, LoadFloat(g_overlay[player].gainBits), 0.0f, 0.0f,
				state.validationProgress.detectorPeakDb, state.validationProgress.detectorPeakReady);
			return;
		}

		KeepMeterPeakThroughClip(meter, player, state);

		const bool fresh = ObserveFreshSignal(state, reading) != 0;
		const bool clipping = reading.clipping;
		const bool useDetectorPeak = CalibrationPolicy::HoldsDetectorPeak(
			static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire)));
		const auto hold = CalibrationPolicy::AdvanceHold(state.validationProgress,
			reading.levelDb, ReadFrameDelta(), fresh, clipping, useDetectorPeak);
		state.validationProgress = hold;
		state.lastClipCount = reading.clipCount;
		if (StoreProgress(meter, player, hold.elapsedSeconds, hold.percent))
			SyncTargetBar(meter, player, hold.percent);

		const float statusLevel = useDetectorPeak && hold.detectorPeakReady
			? (std::max)(reading.levelDb, hold.detectorPeakDb) : reading.levelDb;
		const bool statusFresh = fresh || (useDetectorPeak && hold.detectorPeakReady);
		if (fresh && !clipping && CalibrationPolicy::IsInsideTarget(reading.levelDb)) {
			if (!state.validationHolding) {
				state.validationMinimum = reading.levelDb;
				state.validationMaximum = reading.levelDb;
				state.validationHolding = true;
			}
			else {
				state.validationMinimum = (std::min)(state.validationMinimum, reading.levelDb);
				state.validationMaximum = (std::max)(state.validationMaximum, reading.levelDb);
			}
		}
		else {
			state.validationHolding = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
		}

		const float jitter = state.validationHolding
			? state.validationMaximum - state.validationMinimum : 0.0f;
		const LevelStatus status = CalibrationPolicy::ClassifyLevel(statusLevel,
			reading.gain, IsManualGain(), statusFresh, clipping);
		if (hold.accepted && !state.loudLevelReady) {
			state.loudLevelDb = CalibrationPolicy::AcceptedLevel(reading.levelDb, hold,
				useDetectorPeak) + CalibrationPolicy::kDetectorToInputRmsDb;
			state.loudLevelReady = true;
		}
		if (hold.accepted && !g_runCompleted.exchange(1, std::memory_order_acq_rel)) {
			if (g_inputTrimInstalled.load(std::memory_order_acquire))
				state.loudPeak = (std::max)(state.loudPeak,
					InputTrimPolicy::HeldPeak(g_captureTaps[player].peak, GetTickCount()));
			if (clipping)
				state.clippedWhileLoud = true;
			state.trimReady = state.trimReady && CalibrationPolicy::CleanPassTrim(state.trimDb,
				state.loudPeak, state.clippedWhileLoud, state.trimDb);
			g_resultClipped.store(state.clippedWhileLoud, std::memory_order_relaxed);
			LOG_INFO("(CALIBRATION) P" << (player + 1) << " pass accepted trim="
				<< (state.trimReady ? state.trimDb : 0.0f) << " dB "
				<< (state.clippedWhileLoud ? "not stored: input clipped" : state.trimReady ? "stored" : "unavailable")
				<< " loudPeak=" << (state.loudPeak > 0.0f ? 20.0f * std::log10(state.loudPeak) : -96.0f)
				<< " dBFS" << std::endl);
			InputTrimPolicy::BeginResult(g_resultTrimTicket, NextInputTrimId());
			StoreFloat(g_resultGainBits, reading.gain);
			StoreFloat(g_resultTrimBits, state.trimDb);
			g_resultTrimReady.store(state.trimReady, std::memory_order_relaxed);
			g_resultCaptureMode.store(g_captureMode.load(std::memory_order_acquire), std::memory_order_relaxed);
			g_resultManualGain.store(IsManualGain(), std::memory_order_relaxed);
			StoreFloat(g_resultLevelBits, state.loudLevelDb);
			g_resultTick.store(GetTickCount(), std::memory_order_release);
		}
		Publish(hold.accepted ? OverlayStage::Complete : OverlayStage::Validation,
			status, player, reading.levelDb, reading.gain, jitter, hold.percent,
			hold.detectorPeakDb, useDetectorPeak && hold.detectorPeakReady);
	}

	__declspec(naked) void IntensityMeterCall() {
		__asm {
			pushfd
			pushad
			call CalibrationHooksEnabled
			test eax, eax
			jz original
			push dword ptr [esp + 28h]
			push dword ptr [esp + 4]
			push dword ptr [esp + 24h]
			call MapIntensityMeterLine
			add esp, 0Ch
			fstp dword ptr [esp + 28h]
			push dword ptr [esp + 28h]
			mov eax, dword ptr [esp + 20h]
			mov edi, dword ptr [esp + 4]
			mov ecx, dword ptr [kUpdateIntensityMeter]
			call ecx
			mov ecx, dword ptr [esp + 1Ch]
			mov edx, dword ptr [esp]
			call UpdateSecondPassProgress
			popad
			popfd
			ret 4
		original:
			popad
			popfd
			push eax
			mov eax, dword ptr [kUpdateIntensityMeter]
			xchg eax, dword ptr [esp]
			ret
		}
	}

	void __fastcall SampleMuteFloor(std::uint32_t channel) noexcept {
		if (HooksEnabled()) {
			const std::uint32_t player = channel == 2 ? 1u : 0u;
			SamplePlayerFloor(player);
			const float rms = LoadFloat(g_rmsSamples[player].bits);
			if (std::isfinite(rms) && rms > 0.0f) {
				const float levelDb = 20.0f * std::log10(rms);
				Publish(OverlayStage::MuteStrings, LevelStatus::Adjusting,
					player, levelDb,
					LoadFloat(g_overlay[player].gainBits), LoadFloat(g_overlay[player].jitterBits), 0.0f);
			}
			ApplyPendingFloor(player);
		}

	}

	__declspec(naked) void FloorSampleCall() {
		__asm {
			pushfd
			pushad
			call SampleMuteFloor
			popad
			popfd
			push eax
			mov eax, dword ptr [kGetDetectedNoteAtTimeAgo]
			xchg eax, dword ptr [esp]
			ret
		}
	}

	int __cdecl OverrideFloorRtpc(float* value, std::uintptr_t name) noexcept {
		if (!HooksEnabled())
			return 2;
		const auto text = EngineStringReads::Locate(MemUtil::LiveMemory(), name);
		std::array<char, 9> prefix{};
		if (!text || !MemUtil::TryRead(text->start, prefix))
			return 0;
		const bool multiplayer = prefix[0] == 'M';
		const std::uint32_t player = multiplayer ? (prefix[7] == '2' ? 1u : 0u)
			: (prefix[1] == '2' ? 1u : 0u);
		if (multiplayer)
			SampleMultiplayerFloor(player);
		const auto& floor = g_floors[player];
		if (!value || !floor.ready.load(std::memory_order_acquire))
			return 0;
		*value = SavedFloorDb(floor, FloorOffset(player & 1u));
		return 1;
	}

	__declspec(naked) void FloorRtpcCall() {
		__asm {
			pushfd
			pushad
			lea eax, [esp + 28h]
			push dword ptr [esp + 1Ch]
			push eax
			call OverrideFloorRtpc
			add esp, 8
			cmp eax, 2
			je forward
			test eax, eax
			jz skip
		forward:
			popad
			popfd
			push eax
			mov eax, dword ptr [kPlaySoundRTPC]
			xchg eax, dword ptr [esp]
			ret
		skip:
			popad
			popfd
			ret
		}
	}

	const char* MuteSetName(std::uint32_t muteSet) noexcept {
		switch (muteSet) {
		case 1: return "first";
		case 2: return "second";
		case 3: return "multiplayer mute";
		default: return "none";
		}
	}

	void RecordFloorSave(std::uint32_t player, const FloorState& floor, int offset) noexcept {
		const auto resultGeneration = static_cast<std::uint32_t>(
			g_resultTrimTicket.load(std::memory_order_acquire) >> 32);
		const auto& state = g_players[player];
		CalibrationPolicy::FloorRule floorRule = CalibrationPolicy::FloorRule::Steady;
		const float floorWithMargin = SavedFloorDb(floor, offset, &floorRule);
		const bool floorReady = floor.ready.load(std::memory_order_acquire);
		const bool snrReady = floorReady && state.loudLevelReady;
		const float snr = state.loudLevelDb - floor.medianDb;
		const float rangeDb = snrReady ? NoiseGatePolicy::RangeDb(state.loudLevelDb, floorWithMargin) : std::numeric_limits<float>::quiet_NaN();
		const float headroomDb = CalibrationPolicy::HeadroomDb(state.loudPeak);
		if (player == 0 && g_runCompleted.load(std::memory_order_acquire)
			&& floor.muteSet != 3) {
			if (floorReady) {
				StoreFloat(g_resultMedianBits, floor.medianDb);
				StoreFloat(g_resultP95Bits, floor.medianDb + floor.jitter);
				StoreFloat(g_resultJitterBits, floor.jitter);
				StoreFloat(g_resultFloorBits, floorWithMargin);
				g_resultMuteSet.store(floor.muteSet, std::memory_order_relaxed);
				g_resultFloorRule.store(static_cast<std::uint32_t>(floorRule), std::memory_order_relaxed);
				g_resultFloorSaved.store(1, std::memory_order_relaxed);
				if (state.trimReady) {
					const auto id = PublishInputTrim((1ull << 32)
						| std::bit_cast<std::uint32_t>(state.trimDb));
					InputTrimPolicy::BindResult(g_resultTrimTicket, resultGeneration, id);
				}
			}
			else {
				g_resultFloorSaved.store(0, std::memory_order_relaxed);
				g_resultMuteSet.store(0, std::memory_order_relaxed);
			}
			g_resultOffset.store(offset, std::memory_order_relaxed);
			g_resultSnrReady.store(snrReady ? 1u : 0u, std::memory_order_relaxed);
			if (snrReady)
				StoreFloat(g_resultSnrBits, snr);
			StoreFloat(g_resultRangeBits, rangeDb);
			StoreFloat(g_resultHeadroomBits, headroomDb);
		}

		if (player == 0 && floorReady && floor.muteSet != 3
			&& g_runCompleted.load(std::memory_order_acquire)) {
			auto stage = InstrumentCalibrationStage::Measuring;
			if (g_instrumentCalibrationStage.compare_exchange_strong(stage, InstrumentCalibrationStage::Publishing,
				std::memory_order_acq_rel)) {
				g_instrumentCalibrationResult = { true, snrReady, floor.medianDb, floor.medianDb + floor.jitter,
					floor.jitter, floorWithMargin, state.loudLevelDb, snrReady ? snr : 0.0f, 0 };
				float gain = 0.0f;
				const int guitarClass = CallGuitarClass(Offsets::func_resolveGuitarClass.GetValue(), 0);
				g_instrumentCalibrationResult.hasGain = g_readProfileFloat && (guitarClass == 1 || guitarClass == 2)
					&& ReadCurrentProfileFloat(InstrumentPolicy::GainKey(guitarClass == 2), &gain);
				g_instrumentCalibrationResult.inputGain = gain;
				g_instrumentCalibrationResult.hasTrim = state.trimReady;
				g_instrumentCalibrationResult.trimDb = state.trimDb;
				g_instrumentCalibrationResult.noiseP99Db = floor.p99Db;
				g_instrumentCalibrationStage.store(InstrumentCalibrationStage::Ready, std::memory_order_release);
			}
		}

		char rangeText[64]{};
		CalibrationPolicy::FormatRangeHeadroom(rangeText, sizeof(rangeText), rangeDb, headroomDb);
		if (floorReady) {
			LOG_INFO("(CALIBRATION) P" << player + 1 << " noise median=" << std::fixed
				<< std::setprecision(1) << floor.medianDb << " dBFS p95=" << floor.medianDb + floor.jitter
				<< " dBFS jitter=" << floor.jitter << " dB p99=" << floor.p99Db << " dBFS floor saved=" << floorWithMargin
				<< " dBFS rule=" << CalibrationPolicy::FloorRuleName(floorRule)
				<< " " << rangeText
				<< " mute set=" << MuteSetName(floor.muteSet) << std::endl);
		}
		else {
			LOG_INFO("(CALIBRATION) P" << player + 1
				<< " noise median=unavailable p95=unavailable jitter=unavailable"
				<< " floor saved=previous value kept " << rangeText << " mute set=none" << std::endl);
		}
	}

	void __cdecl FloorProfileCall(std::uint32_t player, const char* key, float value) noexcept {
		if (!HooksEnabled()) {
			reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat)(player, key, value);
			return;
		}

		if (player >= kPlayerCount)
			return;
		const auto& floor = g_floors[player];
		const int offset = FloorOffset(player);
		const float floorWithMargin = SavedFloorDb(floor, offset);
		if (floor.ready.load(std::memory_order_acquire))
			reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat)(player, key, floorWithMargin);
		RecordFloorSave(player, floor, offset);
	}

	void __declspec(naked) __stdcall CallGamePlaySoundRTPC(void*, float) {
		__asm {
			mov eax, dword ptr [esp + 4]
			push dword ptr [esp + 8]
			mov ecx, dword ptr [kPlaySoundRTPC]
			call ecx
			add esp, 4
			ret 8
		}
	}

	struct GatePlayer {
		NoiseGatePolicy::State state{};
		float savedFloor = 0.0f;
		// The floor value the game's gate holds now; the saved floor until RSMods writes one.
		float written = 0.0f;
		bool ready = false;
	};
	// Owned by EndScene, including the deferred disable/shutdown callback.
	std::array<GatePlayer, kPlayerCount> g_gates{};
	std::atomic<bool> g_gateInSong{};
	// The open gap in the low half and the selected position's accepted level (float bits) in the
	// high half; a zero high half means no stored level, so the session's last calibration is used.
	std::atomic<std::uint64_t> g_gateSignal{ NoiseGatePolicy::kDefaultGapDb };
	std::atomic<bool> g_gateAvailable{};

	void WriteGateFloor(std::uint32_t player, float floor) {
		GameStringStorage name{};
		const char text[] = "P1_NoiseFloor";
		std::copy(std::begin(text), std::end(text), name.bytes.begin());
		name.bytes[1] = player == 0 ? '1' : '2';
		*reinterpret_cast<std::uintptr_t*>(name.bytes.data() + 0x10) =
			reinterpret_cast<std::uintptr_t>(name.bytes.data()) + sizeof(text) - 1;
		*reinterpret_cast<std::uintptr_t*>(name.bytes.data() + 0x14) =
			reinterpret_cast<std::uintptr_t>(name.bytes.data()) + 0x10;
		CallGamePlaySoundRTPC(name.bytes.data(), floor);
	}

	void RestoreGates() {
		for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
			auto& gate = g_gates[player];
			if (gate.ready && gate.written != gate.savedFloor)
				WriteGateFloor(player, gate.savedFloor);
			gate = {};
		}
	}

	void TickGates() {
		if (!g_gateAvailable.load(std::memory_order_acquire))
			return;
		if (!HooksEnabled() || !g_gateInSong.load(std::memory_order_acquire)) {
			RestoreGates();
			return;
		}

		const auto now = GetTickCount();
		const auto packed = g_gateParameters.load(std::memory_order_acquire);
		const auto signal = g_gateSignal.load(std::memory_order_acquire);
		const auto acceptedBits = static_cast<std::uint32_t>(signal >> 32);
		const float accepted = acceptedBits ? std::bit_cast<float>(acceptedBits)
			: std::numeric_limits<float>::quiet_NaN();
		const NoiseGatePolicy::Parameters selectedParameters{ packed & 0xFFFFu, packed >> 16,
			static_cast<std::uint32_t>(signal), accepted };
		for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
			const auto parameters = NoiseGatePolicy::ForPlayer(player, selectedParameters);
			auto& gate = g_gates[player];
			std::uintptr_t detector = 0, dsp = 0;
			float level = 0.0f;
			if (!ReadPlayerDsp(player, detector, dsp)
				|| !MemUtil::TryRead(dsp + 0xCE8, level) || !std::isfinite(level)) {
				if (gate.ready && gate.written != gate.savedFloor)
					WriteGateFloor(player, gate.savedFloor);
				gate = {};
				continue;
			}
			if (!gate.ready) {
				const int guitarClass = CallGuitarClass(Offsets::func_resolveGuitarClass.GetValue(), player);
				if ((guitarClass != 1 && guitarClass != 2)
					|| !ReadCurrentProfileFloat(InstrumentPolicy::FloorKey(guitarClass == 2), &gate.savedFloor, player))
					continue;
				gate.ready = true;
				gate.written = gate.savedFloor;

			}

			const float inputDb = level + CalibrationPolicy::kDetectorToInputRmsDb;
			NoiseGatePolicy::Update(gate.state, inputDb, gate.savedFloor, parameters, now);
			// Writes happen only when the wanted value moves: on open, on close, and once when a high
			// open threshold first applies.
			const float newFloor = NoiseGatePolicy::LiveFloor(gate.state, gate.savedFloor, parameters);
			if (newFloor != gate.written) {
				WriteGateFloor(player, newFloor);
				gate.written = newFloor;
			}

		}
	}

	void ApplyFloorToGame(std::uint32_t player) {
		if (player >= kPlayerCount)
			return;

		const auto& floor = g_floors[player];
		if (!floor.ready.load(std::memory_order_acquire))
			return;

		const int guitarClass = CallGuitarClass(Offsets::func_resolveGuitarClass.GetValue(), player);
		if (guitarClass != 1 && guitarClass != 2)
			return;

		const char* floorKey = InstrumentPolicy::FloorKey(guitarClass == 2);
		const float floorWithMargin = SavedFloorDb(floor, FloorOffset(player));

		WriteGateFloor(player, floorWithMargin);

		auto setProperty = reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat);
		setProperty(player, floorKey, floorWithMargin);
	}

	void ApplyPendingFloor(std::uint32_t player) {
		if (CalibrationPolicy::TakeFloorApplyPending(g_floorApplyPending, player))
			ApplyFloorToGame(player);
	}

	using PatchSite = Framework::InstructionPatch::SiteDescriptor<5>;
	using SiteBytes = std::array<std::uint8_t, 5>;

	Framework::InstructionPatch::BytePattern<5> ExpandLearnAndPlay(
		const LnpSites::Span& span, std::uintptr_t moduleBase) {
		using namespace Framework::InstructionPatch;
		if (!span.rva || !span.bytes)
			return UnavailablePattern<5>();

		std::vector<unsigned char> expanded;
		if (!LnpSites::Expand(span.bytes, static_cast<std::uint32_t>(moduleBase), expanded)
			|| expanded.size() != 5)
			return UnavailablePattern<5>();

		SiteBytes bytes{};
		std::copy(expanded.begin(), expanded.end(), bytes.begin());
		return ExactPattern(bytes);
	}

	SiteBytes RelativeCall(std::uintptr_t site, std::uintptr_t destination) noexcept {
		const std::uint32_t displacement = static_cast<std::uint32_t>(destination - site - 5);
		return { 0xE8,
			static_cast<std::uint8_t>(displacement),
			static_cast<std::uint8_t>(displacement >> 8),
			static_cast<std::uint8_t>(displacement >> 16),
			static_cast<std::uint8_t>(displacement >> 24) };
	}

	PatchSite MakeCallSite(const char* name, std::uintptr_t address, const SiteBytes& original,
		std::uintptr_t hook, LnpSites::Span learnAndPlay = {}) {
		using namespace Framework::InstructionPatch;
		const auto build = GameVersion::Current();
		const auto lpPattern = ExpandLearnAndPlay(learnAndPlay, GameVersion::ModuleBase());
		const VersionedPattern<5> expected{
			build == Framework::GameVersion::Build::September2022
				? ExactPattern(original) : UnavailablePattern<5>(),
			lpPattern };
		if (build == Framework::GameVersion::Build::LearnAndPlayDec2024)
			address = learnAndPlay.rva ? GameVersion::ModuleBase() + learnAndPlay.rva : 0;

		return MakeSite(name, address, build,
			expected, RelativeCall(address, hook));
	}

	std::string HexBytes(const std::vector<std::uint8_t>& bytes) {
		std::ostringstream text;
		for (const std::uint8_t byte : bytes)
			text << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
				<< static_cast<unsigned>(byte) << ' ';

		return text.str();
	}

	void LogOriginal(const Framework::InstructionPatch::CapturedSite& site) {
		LOG_INFO("(CALIBRATION) original " << site.name << " @0x" << std::hex << site.address
			<< " bytes=" << HexBytes(site.original) << std::dec << std::endl);
	}

	// What sits at the input execute entry when its guard fails, so the log shows a foreign detour.
	std::string ExecuteEntryText(std::uintptr_t execute) {
		std::array<std::uint8_t, 5> entry{};
		if (!execute || !MemUtil::TryRead(execute, entry))
			return "unreadable";

		return HexBytes(std::vector<std::uint8_t>(entry.begin(), entry.end()));
	}

	bool InstallInputTrim() {
		if (g_inputTrimPatches)
			return g_inputTrimInstalled.load(std::memory_order_acquire);
		const auto build = GameVersion::Current();
		const auto base = GameVersion::ModuleBase();
		const auto resolve = [&](const char* name, std::uintptr_t va, std::uintptr_t rva) {
			return Framework::GameVersion::Resolve({ name, va, rva }, build, base);
		};
		const auto execute = resolve("input execute", 0x00C460C0, 0x845220);
		const auto copyBranch = resolve("input copy branch", 0x00C4611C, 0x84527C);
		// After the unlock at 0x00C46186 and before the detector callback at 0x00C4619F.
		const auto site = resolve("capture tap", 0x00C4618C, 0x8452EC);
		const auto window = resolve("capture unlock", 0x00C4617F, 0x8452DF);
		const auto callback = resolve("input detector callback", 0x004EA4D0, 0x0EB160);
		g_inputTrimModeTable = resolve("input mode table", 0x013577B0, 0xF587B0);
		g_inputTrimDetectorCallback = callback;
		g_inputTrimContinue = site + 5;

		using Framework::InstructionPatch::MakeBytes;
		const auto executeBytes = MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x53,
			0x8B, 0x5D, 0x08, 0x0F, 0xB7, 0x43, 0x0C, 0x56, 0x57, 0x8B, 0xF1,
			0x0F, 0xB7, 0x7E, 0x24, 0x0F, 0xAF, 0xF8);
		const auto copy2022 = MakeBytes(0x39, 0xBE, 0x40, 0x40, 0, 0, 0x72, 0x5B,
			0x8B, 0x03, 0x66, 0x8B, 0x53, 0x0C, 0x8D, 0x4E, 0x40, 0x57, 0x51, 0x50,
			0x66, 0x89, 0x53, 0x0E, 0xE8, 0x8D, 0x4F, 0x31, 0);
		const auto copyLp = MakeBytes(0x39, 0xBE, 0x40, 0x40, 0, 0, 0x72, 0x5B,
			0x8B, 0x03, 0x66, 0x8B, 0x53, 0x0C, 0x8D, 0x4E, 0x40, 0x57, 0x51, 0x50,
			0x66, 0x89, 0x53, 0x0E, 0xE8, 0x9D, 0x67, 0x31, 0);
		const auto displaced = MakeBytes(0x8B, 0x46, 0x04, 0x85, 0xC0);
		// LEA EAX,[ESI+404C]; PUSH EAX; CALL [unlock]; MOV EAX,[ESI+4]; TEST EAX,EAX; JZ +11.
		const char* unlockWindow = "8D 86 4C 40 00 00 50 FF 15 @CB7080 8B 46 04 85 C0 74 11";
		const char* mapping2022 = "8B 45 08 83 F8 09 0F 87 0C 02 00 00 8B 0C 85 @F577B0 "
			"89 4D EC 83 F9 05 0F 84 F9 01 00 00 33 C0 90 39 0C 85 @F577B0 "
			"74 0B 40 83 F8 0A 7C F1 5F 8B E5 5D C3 83 F8 FF 0F 84 D9 01 00 00 "
			"53 3B CF 75 0B 8B 0D @F5F57C 8B 59 10 EB 11 83 F9 02 0F 85 BF 01 00 00 "
			"A1 @F5F57C 8B 58 14";
		const char* mappingLp = "8B 45 08 83 F8 09 0F 87 0C 02 00 00 8B 0C 85 @F587B0 "
			"89 4D EC 83 F9 05 0F 84 F9 01 00 00 33 C0 90 39 0C 85 @F587B0 "
			"74 0B 40 83 F8 0A 7C F1 5F 8B E5 5D C3 83 F8 FF 0F 84 D9 01 00 00 "
			"53 3B CF 75 0B 8B 0D @F6057C 8B 59 10 EB 11 83 F9 02 0F 85 BF 01 00 00 "
			"A1 @F6057C 8B 58 14";
		std::vector<unsigned char> mapping;
		const bool lp = build == Framework::GameVersion::Build::LearnAndPlayDec2024;
		const bool executeMatches = execute && MemUtil::MatchesBytes(execute, executeBytes);
		const bool copyMatches = copyBranch && MemUtil::MatchesBytes(copyBranch, lp ? copyLp : copy2022);
		std::vector<unsigned char> windowBytes;
		const bool siteMatches = site && window && site == window + 13
			&& LnpSites::Expand(unlockWindow, static_cast<std::uint32_t>(base), windowBytes)
			&& MemUtil::MatchesBytes(window, windowBytes) && MemUtil::MatchesBytes(site, displaced);
		const bool mappingExpanded = LnpSites::Expand(lp ? mappingLp : mapping2022,
			static_cast<std::uint32_t>(base), mapping);
		const bool mappingMatches = callback && mappingExpanded
			&& MemUtil::MatchesBytes(callback + 0x1E, mapping);
		if (!executeMatches || !copyMatches || !siteMatches || !g_inputTrimModeTable || !mappingMatches) {
			const std::string entry = executeMatches ? std::string() : " executeEntry=" + ExecuteEntryText(execute);
			LOG_WARNING("(INPUT TRIM) guard mismatch: execute=" << executeMatches
				<< " copy=" << copyMatches << " site=" << siteMatches
				<< " modeTable=" << (g_inputTrimModeTable != 0)
				<< " mappingExpanded=" << mappingExpanded << " callback=" << mappingMatches
				<< entry
				<< "; trim off" << std::endl);
			return false;
		}
		LogOriginal({ "capture tap", site,
			std::vector<std::uint8_t>(displaced.begin(), displaced.end()), {} });
		auto patches = std::make_unique<MemUtil::PreparedPatchSet>();
		if (!patches->Append(MemUtil::JumpRequest(site, displaced, &CaptureTapThunk))) {
			patches->Report("Input trim");
			return false;
		}
		const auto result = patches->Commit();
		if (result == MemUtil::PatchResult::Installed) {
			g_inputTrimPatches = std::move(patches);
			g_inputTrimInstalled.store(true, std::memory_order_release);
			LOG_INFO("(INPUT TRIM) P1 capture tap installed; P2 has no selected trim" << std::endl);
			return true;
		}
		patches->Report("Input trim");
		if (result == MemUtil::PatchResult::RollbackIncomplete)
			g_inputTrimPatches = std::move(patches);
		return false;
	}

	const char* StageName(OverlayStage stage) noexcept {
		switch (stage) {
		case OverlayStage::InputGain: return "input gain";
		case OverlayStage::MuteStrings: return "mute strings";
		case OverlayStage::Validation: return "play normally";
		case OverlayStage::Complete: return "complete";
		default: return "inactive";
		}
	}

	const char* StatusName(LevelStatus status) noexcept {
		switch (status) {
		case LevelStatus::SignalNeeded: return "signal needed";
		case LevelStatus::Adjusting: return "adjusting";
		case LevelStatus::Settling: return "in range";
		case LevelStatus::TooQuiet: return "too quiet";
		case LevelStatus::TooLoud: return "above target";
		case LevelStatus::TurnUp: return "turn up";
		case LevelStatus::TurnDown: return "above target";
		case LevelStatus::Clipping: return "clipping";
		}
		return "unknown";
	}

	const char* StatusTitle(LevelStatus status) noexcept {
		switch (status) {
		case LevelStatus::TooQuiet: return "TOO QUIET";
		case LevelStatus::TooLoud: return "ABOVE TARGET";
		case LevelStatus::TurnUp: return "TURN UP";
		case LevelStatus::TurnDown: return "ABOVE TARGET";
		case LevelStatus::Clipping: return "CLIPPING";
		default: return nullptr;
		}
	}
}

void CalibrationMod::InstallSustainHold() {
	InstallSustainHoldComparison();
}

SettingDefs CalibrationMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, kEnabled, "Measured Input Calibration", kSettingsSection,
			"Mod Settings", "off")
			.Hint("Steers input gain from the live detector level and saves a measured noise floor.")
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::Toggle(kInputTrimEnabled, kInputTrimEnabled, "Calibration Input Trim", kSettingsSection,
			"Mod Settings", "off")
			.Hint("Applies a relative digital trim after calibration so hot or quiet instruments sit near -18 dBFS.")
			.WithVisibleWhen(kEnabled)
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::Toggle(kPickupAuto, kPickupAuto, "Automatic Pickup Switching", kSettingsSection,
			"Mod Settings", "off")
			.Hint("Guitar, 2022 game: in songs, follows the pickup you play on from the charted notes and moves the "
				"instrument panel's position with it. Unlocks once every trained position has 30 calibration notes or "
				"3 songs played on it by hand. Never writes the game profile.")
			.WithVisibleWhen(kEnabled)
			.Heading(Framework::SettingHeading::Audio),
		Framework::KeyBind(kPickupChipKey, "Show Pickup Switching", "K"),
		SettingDef::Numeric(kOffset, "Noise Floor Offset")
			.Ini(kSettingsSection, kOffset)
			.Default("0")
			.Range(CalibrationPolicy::kMinimumFloorOffsetDb, CalibrationPolicy::kMaximumFloorOffsetDb)
			.Category("Mod Settings")
			.Hint("Moves the saved floor by whole decibels; it stays at least 3 dB above the measured median.")
			.EditedBy("CalibrationOverlay")
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::Numeric(kOffsetP2, "Noise Floor Offset (Player 2)")
			.Ini(kSettingsSection, kOffsetP2)
			.Default("0")
			.Range(CalibrationPolicy::kMinimumFloorOffsetDb, CalibrationPolicy::kMaximumFloorOffsetDb)
			.Category("Mod Settings")
			.Hint("Player 2's own noise floor offset in whole decibels, used in multiplayer calibration.")
			.EditedBy("CalibrationOverlay")
			.Heading(Framework::SettingHeading::Audio),
		CalibrationSettings::ResultsPopup(),
	};
}

bool CalibrationMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void CalibrationMod::SetPlayerInputLine(std::uint32_t player, std::string_view line) noexcept {
	if (player >= playerInputLines_.size())
		return;

	const std::size_t length = (std::min)(line.size(), playerInputLines_[player].size() - 1);
	for (std::size_t i = 0; i < length; ++i)
		playerInputLines_[player][i].store(line[i], std::memory_order_relaxed);
	playerInputLines_[player][length].store('\0', std::memory_order_relaxed);
	playerInputLineLengths_[player].store(length, std::memory_order_release);
}

void CalibrationMod::CopyPlayerInputLine(std::uint32_t player, char* destination,
	std::size_t capacity) const noexcept {
	if (player >= playerInputLines_.size() || !destination || !capacity)
		return;

	const std::size_t length = (std::min)(playerInputLineLengths_[player].load(std::memory_order_acquire),
		capacity - 1);
	for (std::size_t i = 0; i < length; ++i)
		destination[i] = playerInputLines_[player][i].load(std::memory_order_relaxed);
	destination[length] = '\0';
}

void CalibrationMod::OnInitialize(ModContext& c) {
	g_showResults.store(c.IsOn(CalibrationSettings::kResultsPopup), std::memory_order_release);
	g_inputTrimEnabled.store(c.IsOn(kInputTrimEnabled), std::memory_order_release);
	g_pickupAuto.store(c.IsOn(kPickupAuto), std::memory_order_release);
	LoadRsAsioInputConfig();
	const int margins[2] = { CalibrationPolicy::ClampFloorOffset(c.Int(kOffset)),
		CalibrationPolicy::ClampFloorOffset(c.Int(kOffsetP2)) };
	for (int i = 0; i < 2; ++i) {
		g_offsetDb[i].store(margins[i], std::memory_order_relaxed);
		g_requestedOffsetDb[i].store(margins[i], std::memory_order_relaxed);
	}

	g_captureMode.store(static_cast<std::uint32_t>(CaptureMode::Unknown), std::memory_order_release);
	g_manualGain.store(1u, std::memory_order_relaxed);
	captureEndpointClassifiedInputId_ = -1;
	captureEndpointClassifiedWithRsAsio_ = false;
	captureEndpointLogged_ = false;
	captureEndpointKnown_ = false;

	c.Draw().RegisterFrame([](IDirect3DDevice9*) { TickGates(); });
	c.Draw().RegisterTextureLifecycle({}, [] { RestoreGates(); });
	LoadInstruments();
	LoadPickupTraining();
	AssignInstrumentIds();
	PublishGateParameters();
	if (instruments_.selected < instruments_.instruments.size())
		QueueInstrumentApply();
	if (GameVersion::Current() == Framework::GameVersion::Build::September2022
		&& instrumentFileWritable_ && instruments_.selected < instruments_.instruments.size()) {
		g_instrumentCalibrationOffset.store(instruments_.instruments[instruments_.selected].gateOffsetDb,
			std::memory_order_relaxed);
		g_selectedInstrumentAvailable.store(true, std::memory_order_release);
	}
	SetPlayerInputLine(0, kUnknownInputLine);
	SetPlayerInputLine(1, kUnknownInputLine);
	c.Menu().RegisterOverlay("calibration-meter", 15, [this] { DrawOverlay(); });
	c.Menu().RegisterOverlay("instrument-panel", 16, [this] { DrawInstrumentPanel(); });
	c.Menu().RegisterOverlay("pickup-chip", 17, [this] { DrawPickupChip(); });
	c.Commands().BindSetting(kPickupChipKey, KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) { g_pickupChipOpen.store(!g_pickupChipOpen.load()); }, {}, "Show Pickup Switching");
}

void CalibrationMod::OnEnabled(ModContext&) {
	if (!InstallHooks())
		throw std::runtime_error("Calibration hooks unavailable");

	InstallInputTrim();
	g_enabled.store(1, std::memory_order_release);
	UpdateCaptureEndpoint();
	StartPickupWorker();
}

void CalibrationMod::UpdateCaptureEndpoint() {
	const bool moduleLoaded = GetModuleHandleW(L"RS_ASIO.dll") != nullptr;
	const int selectedInputId = g_selectedInputId.load(std::memory_order_acquire);
	const bool selectionChanged = selectedInputId != captureEndpointClassifiedInputId_;
	if (captureEndpointKnown_ && !selectionChanged
		&& moduleLoaded == captureEndpointClassifiedWithRsAsio_
		&& g_captureMode.load(std::memory_order_acquire) != static_cast<std::uint32_t>(CaptureMode::Unknown))
		return;

	const bool readerAvailable = g_captureReaderAvailable.load(std::memory_order_acquire);
	CaptureEndpoint capture{};
	if (readerAvailable && ReadCaptureEndpoint(capture)
		&& capture.id == g_selectedInputId.load(std::memory_order_acquire)) {
		const int inputIndex = AsioInputIndex(capture.name);
		const bool sectionEnabled = inputIndex >= 0
			&& g_asioInputEnabled[static_cast<std::size_t>(inputIndex)];
		const bool asioEnabled = g_rsAsioIniLoaded && g_rsAsioEnabled;
		const CaptureMode mode = CalibrationPolicy::ClassifyCaptureMode(true, inputIndex >= 0,
			std::strncmp(capture.name, "{ASIO", 5) == 0, moduleLoaded, g_rsAsioIniLoaded,
			asioEnabled, sectionEnabled);
		const bool volumeAvailable = CaptureVolumeAvailable(capture)
			&& (mode != CaptureMode::Asio
				|| RsAsioSoftwareEndpointVolumeEnabled(inputIndex, moduleLoaded));
		const std::string endpointName = BoundedLogText(capture.name);
		const std::string driverName = inputIndex >= 0
			? BoundedLogText(g_asioInputDriverNames[static_cast<std::size_t>(inputIndex)].c_str()) : "";
		constexpr const char* sections[] = { "Asio.Input.0", "Asio.Input.1", "Asio.Input.Mic" };
		const char* section = inputIndex >= 0 ? sections[inputIndex] : "none";
		const bool classificationChanged = !captureEndpointLogged_
			|| captureEndpointClassifiedInputId_ != capture.id
			|| captureEndpointClassifiedWithRsAsio_ != moduleLoaded
			|| g_captureMode.load(std::memory_order_acquire) != static_cast<std::uint32_t>(mode);

		g_captureMode.store(static_cast<std::uint32_t>(mode), std::memory_order_release);
		g_manualGain.store(CalibrationPolicy::ManualGain(mode) ? 1u : 0u, std::memory_order_relaxed);
		const std::string interfaceLine = mode == CaptureMode::Asio && !driverName.empty()
			? driverName + "  ASIO" : endpointName + "  " + CaptureModeName(mode);
		SetPlayerInputLine(0, interfaceLine);
		captureEndpointKnown_ = mode != CaptureMode::Unknown;
		captureEndpointClassifiedInputId_ = capture.id;
		captureEndpointClassifiedWithRsAsio_ = moduleLoaded;
		if (classificationChanged) {
			LOG_INFO("(CALIBRATION) input endpoint=\"" << endpointName << "\" id=" << capture.id
				<< " mode=" << CaptureModeName(mode)
				<< " rsAsioDll=" << (moduleLoaded ? "loaded" : "missing")
				<< " ini=" << (g_rsAsioIniLoaded ? "loaded" : "missing")
				<< " enableAsio=" << (asioEnabled ? "1" : "0")
				<< " section=" << section
				<< " sectionEnabled=" << (sectionEnabled ? "1" : "0")
				<< " driver=\"" << driverName << "\""
				<< " softwareEndpointVolume=" << (volumeAvailable ? "available" : "unavailable")
				<< std::endl);
			captureEndpointLogged_ = true;
		}
		if (capture.volume)
			capture.volume->Release();
		return;
	}

	if (capture.volume)
		capture.volume->Release();
	if (captureEndpointKnown_) {
		captureEndpointKnown_ = false;
		g_captureMode.store(static_cast<std::uint32_t>(CaptureMode::Unknown), std::memory_order_release);
		g_manualGain.store(1u, std::memory_order_relaxed);
		SetPlayerInputLine(0, kUnknownInputLine);
		LOG_WARNING("(CALIBRATION) input endpoint became unavailable; mode=UNKNOWN INPUT" << std::endl);
	}
	if (!captureEndpointKnown_ && !captureEndpointLogged_ && !readerAvailable) {
		g_captureMode.store(static_cast<std::uint32_t>(CaptureMode::Unknown), std::memory_order_release);
		LOG_INFO("(CALIBRATION) input endpoint=unavailable id=-1 mode=UNKNOWN INPUT"
			<< " evidence=byte-check-unavailable"
			<< " rsAsioDll=" << (moduleLoaded ? "loaded" : "missing")
			<< " ini=" << (g_rsAsioIniLoaded ? "loaded" : "missing")
			<< " enableAsio=" << (g_rsAsioEnabled ? "1" : "0")
			<< " softwareEndpointVolume=unavailable" << std::endl);
		captureEndpointLogged_ = true;
	}
}

void CalibrationMod::UpdateEarlyInputLabels() {
	if (GameVersion::Current() != Framework::GameVersion::Build::September2022)
		return;

	if (!InstrumentPanelShown()) {
		lastEarlyInputRefreshTick_ = 0;
		return;
	}

	const auto now = GetTickCount();
	if (lastEarlyInputRefreshTick_ && now - lastEarlyInputRefreshTick_ < 1000)
		return;
	lastEarlyInputRefreshTick_ = now;

	CaptureRegistrySnapshot snapshot{};
	if (!ReadCaptureRegistry(snapshot))
		return;

	std::array<InputLabelPolicy::RegistryEntry, InputLabelPolicy::kInputCount> inputs{};
	for (std::size_t i = 0; i < inputs.size(); ++i) {
		inputs[i] = { snapshot.entries[i].id, snapshot.entries[i].name, snapshot.entries[i].active };
	}
	const auto selected = InputLabelPolicy::SelectPlayerInputs(snapshot.modes, inputs);
	const bool moduleLoaded = GetModuleHandleW(L"RS_ASIO.dll") != nullptr;
	const auto makeLabel = [&](const InputLabelPolicy::PlayerInput& input) {
		const int index = input.available ? AsioInputIndex(input.name.data()) : -1;
		std::string_view driver;
		if (index >= 0)
			driver = g_asioInputDriverNames[static_cast<std::size_t>(index)];
		return InputLabelPolicy::Label(input, moduleLoaded, driver);
	};

	if (g_selectedInputId.load(std::memory_order_acquire) < 0) {
		const auto playerOneLabel = makeLabel(selected.playerOne);
		if (earlyInputLabels_[0] != playerOneLabel) {
			earlyInputLabels_[0] = playerOneLabel;
			LOG_INFO("(INSTRUMENT) P1 input label=\""
				<< (playerOneLabel.empty() ? "UNKNOWN INPUT" : playerOneLabel) << "\"" << std::endl);
		}
		SetPlayerInputLine(0, playerOneLabel.empty() ? kUnknownInputLine : std::string_view(playerOneLabel));
	}

	const auto playerTwoLabel = makeLabel(selected.playerTwo);
	if (earlyInputLabels_[1] != playerTwoLabel) {
		earlyInputLabels_[1] = playerTwoLabel;
		LOG_INFO("(INSTRUMENT) P2 input label=\""
			<< (playerTwoLabel.empty() ? "UNKNOWN INPUT" : playerTwoLabel) << "\"" << std::endl);
	}
	SetPlayerInputLine(1, playerTwoLabel.empty() ? kUnknownInputLine : std::string_view(playerTwoLabel));
}

void CalibrationMod::OnDisabled(ModContext& c) {
	g_gateInSong.store(false, std::memory_order_release);
	c.Draw().RequestTextureRelease();
	g_enabled.store(0, std::memory_order_release);
	ClearFloorResults();
	g_inputTrimBypass.store(true, std::memory_order_release);
	CancelInstrumentCalibration();
	pickupWorker_.Stop();
}

void CalibrationMod::OnShutdown(ModContext& c) {
	pickupWorker_.Stop();
	g_enabled.store(0, std::memory_order_release);
	g_inputTrimBypass.store(true, std::memory_order_release);
	g_gateInSong.store(false, std::memory_order_release);
	c.Draw().RequestTextureRelease();
}

void CalibrationMod::OnSongEnter(ModContext&) {
	g_gateInSong.store(true, std::memory_order_release);
}

void CalibrationMod::OnSongExit(ModContext& c) {
	g_gateInSong.store(false, std::memory_order_release);
	c.Draw().RequestTextureRelease();
}

void CalibrationMod::OnSettingsChanged(ModContext& c) {
	g_showResults.store(c.IsOn(CalibrationSettings::kResultsPopup), std::memory_order_release);
	const bool requestedAuto = c.IsOn(kPickupAuto);
	const auto pickupView = pickupWorker_.Progress();
	const bool pickupAutoUnlocked = pickupView.running && pickupView.progress.autoAvailable;
	if (requestedAuto && !pickupAutoUnlocked) {
		g_pickupAuto.store(false, std::memory_order_release);
		SettingEdits::Apply({ kPickupAuto, kSettingsSection, kPickupAuto, "off", "Automatic Pickup Switching" });
		LOG_INFO("(PICKUP) Auto refused: not yet unlocked" << std::endl);
	}
	else {
		g_pickupAuto.store(requestedAuto, std::memory_order_release);
	}
	const bool trimEnabled = c.IsOn(kInputTrimEnabled);
	if (g_inputTrimEnabled.exchange(trimEnabled, std::memory_order_acq_rel) != trimEnabled)
		PublishInputTrim(g_selectedTrim.load(std::memory_order_acquire));
	const int incoming[] = { CalibrationPolicy::ClampFloorOffset(c.Int(kOffset)),
		CalibrationPolicy::ClampFloorOffset(c.Int(kOffsetP2)) };
	for (std::uint32_t player = 0; player < kPlayerCount; ++player)
		CalibrationPolicy::AcceptOffsetNotification(g_requestedOffsetDb[player],
			g_offsetDb[player].load(std::memory_order_acquire), incoming[player]);
}

void CalibrationMod::OnMenuTick(ModContext&) {
	ApplySelectedInstrument();
}

void CalibrationMod::OnTick(ModContext&) {
	if (!HooksEnabled())
		return;
	// One line when the calibration screen opens, so a slow entry shows up in the log.
	static bool inCalibration = false;
	const bool onCalibrationScreen = Contains(GameState::currentMenu, GameState::calibrationMenus)
		|| GameState::currentMenu == "FECalibrationMeter";
	const bool calibrating = onCalibrationScreen || HasRecentCalibrationPublication();
	static bool observedCalibration = false;
	if (calibrating) {
		observedCalibration = true;
		g_inputTrimBypass.store(true, std::memory_order_release);
	}
	else if (observedCalibration) {
		observedCalibration = false;
		g_inputTrimWaitingForCalibration.store(false, std::memory_order_release);
	}
	if (onCalibrationScreen && !inCalibration)
		LOG_INFO("(CALIBRATION) entered menu=" << GameState::currentMenu << std::endl);
	inCalibration = onCalibrationScreen;
	UpdateCaptureEndpoint();
	UpdateEarlyInputLabels();
	PublishPickupSong();
	ApplyPickupAutoRequest();
	if (!calibrating) {
		ApplyPendingTrim();
		if (!g_inputTrimWaitingForCalibration.load(std::memory_order_acquire))
			g_inputTrimBypass.store(false, std::memory_order_release);
	}
	for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
		std::uintptr_t detector = 0, dsp = 0;
		const bool found = ReadPlayerDsp(player, detector, dsp);
		g_rmsSamples[player].dsp.store(found ? static_cast<std::uint32_t>(dsp) : 0u,
			std::memory_order_release);
	}
	for (std::uint32_t player = 0; player < kPlayerCount; ++player) {
		const int requested = CalibrationPolicy::ClampFloorOffset(
			g_requestedOffsetDb[player].load(std::memory_order_acquire));
		const int applied = g_offsetDb[player].load(std::memory_order_relaxed);
		if (requested == applied)
			continue;
		g_offsetDb[player].store(requested, std::memory_order_release);
		const char* key = player == 0 ? kOffset : kOffsetP2;
		SettingEdits::Apply({ key, kSettingsSection, key, std::to_string(requested),
			player == 0 ? "Calibration noise floor offset" : "Calibration noise floor offset (Player 2)", true });
		CalibrationPolicy::MarkFloorApplyPending(g_floorApplyPending, player);
		LOG_INFO("(CALIBRATION) P" << (player + 1) << " floor offset=" << requested << " dB"
			<< (g_overlay[player].floorReady.load(std::memory_order_acquire)
				? " applied to measured floor" : " pending floor measurement")
			<< std::endl);
	}

	const std::uint32_t state = g_state.load(std::memory_order_acquire);
	if (state != lastLoggedState_ && CurrentStage() != OverlayStage::Inactive) {
		lastLoggedState_ = state;
		const auto player = g_overlayPlayer.load(std::memory_order_relaxed) & 1u;
		const auto& slot = g_overlay[player];
		const bool floorReady = slot.floorReady.load(std::memory_order_acquire) != 0;
		LOG_INFO("(CALIBRATION) stage=" << StageName(CurrentStage())
			<< " status=" << StatusName(CurrentStatus())
			<< " level=" << std::fixed << std::setprecision(1) << LoadFloat(g_levelBits)
			<< " floor=" << (floorReady ? LoadFloat(slot.floorBits) : -96.0f)
			<< " gain=" << std::setprecision(3) << LoadFloat(g_gainBits)
			<< " path=" << (IsManualGain() ? "manual" : "software") << std::endl);
	}
}

bool CalibrationMod::InstallHooks() {
	if (patches_)
		return hooksInstalled_;
	g_gateAvailable.store(false, std::memory_order_relaxed);

	if (GameVersion::Current() == Framework::GameVersion::Build::Unknown) {
		LOG_WARNING("(CALIBRATION) hooks unavailable on this executable" << std::endl);
		return false;
	}
	bool gateAvailable = false;

	const auto resolve = [](const char* name, std::uintptr_t va, std::uintptr_t rva) {
		return Framework::GameVersion::Resolve({ name, va, rva },
			GameVersion::Current(), GameVersion::ModuleBase());
	};
	g_captureRegistry = resolve("capture registry", 0x0138B2D8, 0xF8C2D8);
	g_captureVtable = resolve("capture vtable", 0x01221758, 0xE22FC0);
	g_captureModeTable = resolve("capture mode table", 0x013577B0, 0xF587B0);
	kAddToGainClamped = resolve("kAddToGainClamped", 0x005EE6B0, 0x1EF170);
	kEnableInputForPlayerSlot = resolve("kEnableInputForPlayerSlot", 0x005E8890, 0x1E9410);
	kUpdateChannelTimerByLevelRange = resolve("kUpdateChannelTimerByLevelRange", 0x005EE720, 0x1EF1E0);
	kUpdateIntensityMeter = resolve("kUpdateIntensityMeter", 0x005EC580, 0x1ED040);
	kUpdateTargetBar = resolve("kUpdateTargetBar", 0x005BC180, 0x1BD7C0);
	const auto targetBarCall = resolve("target bar call", 0x005EC795, 0x1ED255);
	const auto targetBarCallP2 = resolve("target bar call P2", 0x005EC855, 0x1ED315);
	const std::array<unsigned char, 6> targetBarPrologue{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x70 };
	const std::array<unsigned char, 5> targetBarCall2022{ 0xE8, 0xE6, 0xF9, 0xFC, 0xFF };
	const std::array<unsigned char, 5> targetBarCallLp{ 0xE8, 0x66, 0x05, 0xFD, 0xFF };
	const std::array<unsigned char, 5> targetBarCallP2_2022{ 0xE8, 0x26, 0xF9, 0xFC, 0xFF };
	const std::array<unsigned char, 5> targetBarCallP2_Lp{ 0xE8, 0xA6, 0x04, 0xFD, 0xFF };
	const bool isLp = GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024;
	g_targetBarSyncAvailable = MemUtil::MatchesBytes(kUpdateTargetBar, targetBarPrologue)
		&& MemUtil::MatchesBytes(targetBarCall, isLp ? targetBarCallLp : targetBarCall2022)
		&& MemUtil::MatchesBytes(targetBarCallP2, isLp ? targetBarCallP2_Lp : targetBarCallP2_2022);
	if (!g_targetBarSyncAvailable)
		LOG_WARNING("(CALIBRATION) target bar sync unavailable; native bar retained" << std::endl);
	else
		LOG_INFO("(CALIBRATION) target bar sync validated" << std::endl);
	kGetDetectedNoteAtTimeAgo = resolve("kGetDetectedNoteAtTimeAgo", 0x004E9950, 0xEA5E0);
	kSetPropertyFloat = resolve("kSetPropertyFloat", 0x00862530, 0x462570);
	kGetNormalizedMicGain = resolve("kGetNormalizedMicGain", 0x00866E10, 0x466D30);
	kPlaySoundRTPC = resolve("kPlaySoundRTPC", 0x007CEA30, 0x3CF5C0);
	kRampTimerReturn = resolve("kRampTimerReturn", 0x005ED654, 0x1EE114);
	kRampGainReturn = resolve("kRampGainReturn", 0x005ED669, 0x1EE129);
	g_rmsContinue = resolve("g_rmsContinue", 0x004DE8B6, 0xDF546);
	g_rmsClamp = resolve("g_rmsClamp", 0x01224848, 0xE260E0);
	g_detectorGlobal = resolve("g_detectorGlobal", 0x0135F57C, 0xF6057C);
	g_areStringsMuted = resolve("AreStringsMuted", 0x004E6160, 0x0E6DA0);
	g_clockGlobal = resolve("g_clockGlobal", 0x0135FBFC, 0xF60BFC);

	using Framework::InstructionPatch::MakeBytes;
	const std::array<PatchSite, 17> sites{
		MakeCallSite("multiplayer P1 mute samples", 0x00591BDC,
			MakeBytes(0xE8, 0x7F, 0x45, 0xF5, 0xFF),
			reinterpret_cast<std::uintptr_t>(&MultiplayerMuteP1), LnpSites::kCalibrationMuteP1),
		MakeCallSite("multiplayer P2 mute samples", 0x0059231B,
			MakeBytes(0xE8, 0x40, 0x3E, 0xF5, 0xFF),
			reinterpret_cast<std::uintptr_t>(&MultiplayerMuteP2), LnpSites::kCalibrationMuteP2),
		MakeCallSite("initial input gain", 0x005EEE20, MakeBytes(0xE8, 0x6B, 0x9A, 0xFF, 0xFF),
			reinterpret_cast<std::uintptr_t>(&BeginInputCall), LnpSites::kCalibrationBeginInput),
		MakeCallSite("gain ramp step", 0x005ED664, MakeBytes(0xE8, 0x47, 0x10, 0x00, 0x00),
			reinterpret_cast<std::uintptr_t>(&GainStepCall), LnpSites::kCalibrationGainRamp),
		MakeCallSite("gain prompt step", 0x005ED7E0, MakeBytes(0xE8, 0xCB, 0x0E, 0x00, 0x00),
			reinterpret_cast<std::uintptr_t>(&GainStepCall), LnpSites::kCalibrationGainPrompt),
		MakeCallSite("gain ramp input write", 0x005ED677, MakeBytes(0xE8, 0x14, 0xB2, 0xFF, 0xFF),
			reinterpret_cast<std::uintptr_t>(&EnableInputCall), LnpSites::kCalibrationEnableRamp),
		MakeCallSite("gain prompt input write", 0x005ED7F3, MakeBytes(0xE8, 0x98, 0xB0, 0xFF, 0xFF),
			reinterpret_cast<std::uintptr_t>(&EnableInputCall), LnpSites::kCalibrationEnablePrompt),
		MakeCallSite("gain ramp hold", 0x005ED64F, MakeBytes(0xE8, 0xCC, 0x10, 0x00, 0x00),
			reinterpret_cast<std::uintptr_t>(&FirstPassTimerCall), LnpSites::kCalibrationRampTimer),
		MakeCallSite("gain prompt hold", 0x005ED810, MakeBytes(0xE8, 0x0B, 0x0F, 0x00, 0x00),
			reinterpret_cast<std::uintptr_t>(&FirstPassTimerCall), LnpSites::kCalibrationPromptTimer),
		MakeCallSite("second pass intensity", 0x005EF690, MakeBytes(0xE8, 0xEB, 0xCE, 0xFF, 0xFF),
			reinterpret_cast<std::uintptr_t>(&IntensityMeterCall), LnpSites::kCalibrationIntensity),
		MakeCallSite("mute floor sample", 0x005ECCDD, MakeBytes(0xE8, 0x6E, 0xCC, 0xEF, 0xFF),
			reinterpret_cast<std::uintptr_t>(&FloorSampleCall), LnpSites::kCalibrationFloorSample),
		MakeCallSite("mute floor RTPC", 0x005ECD37, MakeBytes(0xE8, 0xF4, 0x1C, 0x1E, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorRtpcCall), LnpSites::kCalibrationFloorRTPC),
		MakeCallSite("mute floor profile", 0x005ECD69, MakeBytes(0xE8, 0xC2, 0x57, 0x27, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorProfileCall), LnpSites::kCalibrationFloorProfile),
		MakeCallSite("multiplayer P1 floor RTPC", 0x00591C1E, MakeBytes(0xE8, 0x0D, 0xCE, 0x23, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorRtpcCall), LnpSites::kCalibrationMultiplayerP1RTPC),
		MakeCallSite("multiplayer P1 floor profile", 0x00591C52, MakeBytes(0xE8, 0xD9, 0x08, 0x2D, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorProfileCall), LnpSites::kCalibrationMultiplayerP1Profile),
		MakeCallSite("multiplayer P2 floor RTPC", 0x0059236E, MakeBytes(0xE8, 0xBD, 0xC6, 0x23, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorRtpcCall), LnpSites::kCalibrationMultiplayerP2RTPC),
		MakeCallSite("multiplayer P2 floor profile", 0x005923E9, MakeBytes(0xE8, 0x42, 0x01, 0x2D, 0x00),
			reinterpret_cast<std::uintptr_t>(&FloorProfileCall), LnpSites::kCalibrationMultiplayerP2Profile),
	};

	const auto captured = Framework::InstructionPatch::CaptureSites(
		[](std::uintptr_t address, auto& bytes) { return MemUtil::TryRead(address, bytes); },
		sites[0], sites[1], sites[2], sites[3], sites[4], sites[5], sites[6], sites[7],
		sites[8], sites[9], sites[10], sites[11], sites[12], sites[13], sites[14], sites[15], sites[16]);
	if (captured.failure != Framework::InstructionPatch::ValidationFailure::None) {
		LOG_WARNING("(CALIBRATION) left hooks unchanged at " << captured.site << ": "
			<< Framework::InstructionPatch::FailureName(captured.failure) << std::endl);
		return false;
	}

	auto patches = std::make_unique<MemUtil::PreparedPatchSet>();
	const bool appended = Framework::InstructionPatch::AppendCaptured(captured,
		[&](const Framework::InstructionPatch::CapturedSite& site) {
			MemUtil::PreparedPatchRequest request{};
			request.address = reinterpret_cast<LPVOID>(site.address);
			request.kind = MemUtil::PreparedPatchKind::Bytes;
			request.expectedBytes = site.original;
			request.replacementBytes = site.replacement;
			request.length = site.original.size();
			return patches->Append(request);
		});
	if (!appended) {
		patches->Report("Calibration");
		LOG_WARNING("(CALIBRATION) could not prepare all hooks; no site changed" << std::endl);
		return false;
	}

	auto rmsOriginal = MakeBytes(0xD9, 0x05, 0x48, 0x48, 0x22, 0x01, 0x83, 0xC4, 0x04);
	if (GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024) {
		std::vector<unsigned char> expanded;
		if (!LnpSites::Expand(LnpSites::kCalibrationRms.bytes,
			static_cast<std::uint32_t>(GameVersion::ModuleBase()), expanded) || expanded.size() != 9)
			return false;
		std::copy(expanded.begin(), expanded.end(), rmsOriginal.begin());
	}
	const std::uintptr_t rmsTap = resolve("pre-clamp RMS", 0x004DE8AD, 0x0DF53D);
	if (!patches->Append(MemUtil::JumpRequest(rmsTap, rmsOriginal, &ObserveUnclampedRms))) {
		patches->Report("Calibration RMS");
		return false;
	}

	// OnComplete holds the finished screen for 2.0 s before it closes; load 1.0 instead
	// (fld1 plus a four-byte nop). The 2.0 constant itself is shared, so it stays untouched.
	static auto closingOriginal = MakeBytes(0xD9, 0x05, 0x54, 0x99, 0x19, 0x01);
	static const auto closingReplacement = MakeBytes(0xD9, 0xE8, 0x0F, 0x1F, 0x40, 0x00);
	if (GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024) {
		std::vector<unsigned char> expanded;
		if (!LnpSites::Expand(LnpSites::kCalibrationClosingTimer.bytes,
			static_cast<std::uint32_t>(GameVersion::ModuleBase()), expanded) || expanded.size() != 6)
			return false;
		std::copy(expanded.begin(), expanded.end(), closingOriginal.begin());
	}
	MemUtil::PreparedPatchRequest closingTimer{};
	closingTimer.address = reinterpret_cast<void*>(resolve("closing timer", 0x005EC2CA, 0x1ECD8A));
	closingTimer.kind = MemUtil::PreparedPatchKind::Bytes;
	closingTimer.expectedBytes = closingOriginal;
	closingTimer.replacementBytes = closingReplacement;
	closingTimer.length = closingOriginal.size();
	if (!patches->Append(closingTimer)) {
		patches->Report("Calibration closing timer");
		return false;
	}

	if (GameVersion::Current() == Framework::GameVersion::Build::September2022) {
		const std::array<unsigned char, 10> profileReaderBytes{
			0x55, 0x8B, 0xEC, 0x51, 0x8B, 0x15, 0xCC, 0x04, 0x36, 0x01 };
		const std::array<unsigned char, 9> guitarClassBytes{
			0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x24 };
		const std::array<unsigned char, 9> profileWriterBytes{
			0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xC0, 0x83, 0xEC, 0x34 };
		const std::array<unsigned char, 11> inputRtpcBytes{
			0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x38, 0xA1, 0x40, 0xB2, 0x25, 0x01 };
		g_readProfileFloat = MemUtil::MatchesBytes(0x00862030, profileReaderBytes)
			&& MemUtil::MatchesBytes(Offsets::func_resolveGuitarClass.GetValue(), guitarClassBytes)
			&& MemUtil::MatchesBytes(kSetPropertyFloat, profileWriterBytes)
			&& MemUtil::MatchesBytes(0x00589B60, inputRtpcBytes) ? 0x00862030 : 0;
		g_updateInputRtpcs = g_readProfileFloat ? 0x00589B60 : 0;
		const std::array<unsigned char, 12> rtpcWriterBytes{
			0x55, 0x8B, 0xEC, 0x51, 0x57, 0x8B, 0xF8, 0xA1, 0x54, 0x76, 0x35, 0x01 };
		gateAvailable = g_readProfileFloat && MemUtil::MatchesBytes(0x007CEA30, rtpcWriterBytes);
		const auto inputListBytes = MakeBytes(0x33, 0xC0, 0x8D, 0x8A, 0x14, 0x02, 0, 0,
			0x57, 0x8D, 0xA4, 0x24, 0, 0, 0, 0, 0x80, 0x79, 0xFC, 0, 0x74, 0x07,
			0x8B, 0x39, 0x39, 0x77, 0x0C, 0x74, 0x10, 0x40, 0x81, 0xC1, 0x14, 0x02, 0, 0,
			0x83, 0xF8, 0x0A, 0x7C, 0xE7, 0x33, 0xC0, 0x5F, 0xC3, 0x69, 0xC0, 0x14, 0x02, 0, 0,
			0x8D, 0x44, 0x10, 0x04, 0x5F, 0xC3);
		const auto gainWriterBytes = MakeBytes(0x55, 0x8B, 0xEC, 0x56, 0x8B, 0xF1,
			0x8B, 0x8E, 0x48, 0x40, 0, 0, 0xB8, 0xF0, 0xD8, 0xFF, 0xFF,
			0x85, 0xC9, 0x74, 0x0F, 0x6A, 0x01, 0x8D, 0x45, 0x08, 0x50, 0x51,
			0xE8, 0x4F, 0xD1, 0x22, 0, 0x83, 0xC4, 0x0C);
		const auto endpointBytes = MakeBytes(0x83, 0xB8, 0xFC, 0x01, 0, 0, 0, 0x74, 0x40,
			0x83, 0x7D, 0x10, 0, 0x8B, 0x80, 0xFC, 0x01, 0, 0, 0x8B, 0x55, 0x0C, 0x8B, 0x08,
			0x75, 0x12, 0x52, 0x50, 0x8B, 0x41, 0x24, 0xFF, 0xD0, 0x85, 0xC0, 0x74, 0x20,
			0xB8, 0xFE, 0xD8, 0xFF, 0xFF, 0x5D, 0xC3, 0xD9, 0x02, 0x6A, 0, 0x51, 0xD9, 0x1C, 0x24,
			0x50, 0x8B, 0x41, 0x1C, 0xFF, 0xD0);
		g_captureReaderAvailable.store(MemUtil::MatchesBytes(0x00C44720, inputListBytes)
			&& MemUtil::MatchesBytes(0x00C46250, gainWriterBytes)
			&& MemUtil::MatchesBytes(0x00E733CA, endpointBytes)
			&& MemUtil::MatchesBytes(0x00C46210, MakeBytes(0x8D, 0x81, 0x64, 0x40, 0, 0, 0xC3))
			&& MemUtil::MatchesBytes(0x005E88A7, MakeBytes(0x39, 0x0C, 0xB5, 0xB0, 0x77, 0x35, 0x01))
			&& MemUtil::MatchesBytes(0x00C44853, MakeBytes(0x8B, 0x88, 0x10, 0x02, 0, 0, 0x85, 0xC9,
				0x74, 0x18, 0x80, 0x79, 0x13, 0, 0x74, 0x12, 0x8B, 0x01, 0xD9, 0x45, 0x0C,
				0x8B, 0x50, 0x08, 0x51, 0xD9, 0x1C, 0x24, 0xFF, 0xD2)), std::memory_order_release);
		constexpr std::uintptr_t missionCall = 0x006662A2;
		static const SiteBytes missionOriginal{ 0xE8, 0xB9, 0x20, 0x00, 0x00 };
		static SiteBytes missionReplacement{};
		missionReplacement = RelativeCall(missionCall, reinterpret_cast<std::uintptr_t>(&MissionCalibrationCall));
		MemUtil::PreparedPatchRequest mission{};
		mission.address = reinterpret_cast<LPVOID>(missionCall);
		mission.kind = MemUtil::PreparedPatchKind::Bytes;
		mission.expectedBytes = missionOriginal;
		mission.replacementBytes = missionReplacement;
		mission.length = missionOriginal.size();
		if (!patches->Append(mission)) {
			patches->Report("Calibration Path/Input dialog");
			return false;
		}
		LogOriginal({ "Path/Input dialog", missionCall,
			std::vector<std::uint8_t>(missionOriginal.begin(), missionOriginal.end()), {} });

	}
	else if (isLp) {
		const auto base = static_cast<std::uint32_t>(GameVersion::ModuleBase());
		const LnpSites::Span spans[] = { LnpSites::kCaptureInputList, LnpSites::kCaptureInputActive,
			LnpSites::kCaptureInputName, LnpSites::kCaptureGainWriter, LnpSites::kCaptureEndpointVolume,
			LnpSites::kCaptureModeRead, LnpSites::kCaptureModeTable, LnpSites::kCaptureRegistry,
			LnpSites::kCaptureVtable };
		bool valid = true;
		for (const auto& span : spans) {
			std::vector<unsigned char> expected;
			if (!LnpSites::Expand(span.bytes, base, expected)
				|| !MemUtil::MatchesBytes(base + span.rva, expected)) {
				valid = false;
				break;
			}
		}
		g_captureReaderAvailable.store(valid, std::memory_order_release);

		const LnpSites::Span gateSpans[] = { LnpSites::kGateProfileFloatReader, LnpSites::kGateGuitarClass,
			LnpSites::kGateRtpcWriter, LnpSites::kGateDetectorChain, LnpSites::kGateDetectorLevel };
		gateAvailable = Offsets::func_resolveGuitarClass.GetValue() == base + LnpSites::kGateGuitarClass.rva
			&& kPlaySoundRTPC == base + LnpSites::kGateRtpcWriter.rva
			&& g_detectorGlobal == base + 0xF6057C;
		for (const auto& span : gateSpans) {
			std::vector<unsigned char> expected;
			if (!LnpSites::Expand(span.bytes, base, expected)
				|| !MemUtil::MatchesBytes(base + span.rva, expected)) {
				gateAvailable = false;
				break;
			}
		}
		g_lpReadProfileFloat = gateAvailable ? base + LnpSites::kGateProfileFloatReader.rva : 0;
		g_readProfileFloat = g_lpReadProfileFloat;

		const bool writerVerified = kSetPropertyFloat == base + LnpSites::kGateProfileFloatWriter.rva
			&& LpSpanMatches(LnpSites::kGateProfileFloatWriter);
		const bool updaterVerified = LpSpanMatches(LnpSites::kGateInputRtpcs);
		g_updateInputRtpcs = g_readProfileFloat && writerVerified && updaterVerified
			? base + LnpSites::kGateInputRtpcs.rva : 0;
	}
	LOG_INFO("(GATE) controller " << (gateAvailable ? "available" : "unavailable: byte checks failed")
		<< std::endl);
	if (g_captureReaderAvailable.load(std::memory_order_acquire))
		LOG_INFO("(CALIBRATION) capture reader byte checks passed" << std::endl);
	else
		LOG_WARNING("(CALIBRATION) capture reader byte checks failed" << std::endl);

	for (const auto& site : captured.sites)
		LogOriginal(site);
	LogOriginal({ "pre-clamp RMS", rmsTap,
		std::vector<std::uint8_t>(rmsOriginal.begin(), rmsOriginal.end()), {} });

	const MemUtil::PatchResult result = patches->Commit();
	if (result == MemUtil::PatchResult::Installed) {
		g_gateAvailable.store(gateAvailable, std::memory_order_release);
		patches_ = std::move(patches);
		hooksInstalled_ = true;
		LOG_INFO("(CALIBRATION) installed " << (isLp ? "Learn & Play" : "2022") << " hooks" << std::endl);
		return true;
	}

	patches->Report("Calibration");
	if (result == MemUtil::PatchResult::RollbackIncomplete)
		patches_ = std::move(patches);
	LOG_WARNING("(CALIBRATION) hook installation failed; feature remains off" << std::endl);
	return false;
}

// After the calibration screen closes, show what was saved for 10 seconds.
void CalibrationMod::DrawResults(std::uint32_t screenLastSeen) {
	if (!g_showResults.load(std::memory_order_acquire))
		return;

	const std::uint32_t resultTick = g_resultTick.load(std::memory_order_acquire);
	const std::uint32_t now = GetTickCount();
	if (!resultTick || !screenLastSeen || now - resultTick > 600000u
		|| static_cast<std::int32_t>(screenLastSeen - resultTick) < 0
		|| (resultNotBefore_ && static_cast<std::int32_t>(resultTick - resultNotBefore_) < 0))
		return;
	const std::uint32_t shown = now - screenLastSeen;
	// A confirmation long enough to read, never in the way (no inputs).
	if (shown > 10000u)
		return;
	const float alpha = shown < 9500u ? 1.0f : 1.0f - static_cast<float>(shown - 9500u) / 500.0f;

	const ImGuiIO& io = ImGui::GetIO();
	const float menuWidth = (std::min)(io.DisplaySize.x, io.DisplaySize.y * (16.0f / 9.0f));
	const float menuLeft = (io.DisplaySize.x - menuWidth) * 0.5f;
	const float unit = menuWidth / 1366.0f;
	const float menuTop = (io.DisplaySize.y - 768.0f * unit) * 0.5f;
	const float width = 420.0f * unit;
	ImGui::SetNextWindowPos(ImVec2(menuLeft + (menuWidth - width) * 0.5f,
		menuTop + 24.0f * unit), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * unit, 9.0f * unit));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(kPlateRed / 255.0f, kPlateGreen / 255.0f, kPlateBlue / 255.0f, kPlateAlpha / 255.0f));
	ImGui::Begin("##RSModsCalibrationResults", nullptr, flags);
	ImGui::SetWindowFontScale(unit / io.FontGlobalScale);

	const float gain = LoadFloat(g_resultGainBits);
	const auto captureMode = static_cast<CaptureMode>(g_resultCaptureMode.load(std::memory_order_relaxed));
	const bool floorSaved = g_resultFloorSaved.load(std::memory_order_relaxed) != 0;
	const bool snrReady = g_resultSnrReady.load(std::memory_order_relaxed) != 0;
	const ImVec4 highlight(1.0f, 0.86f, 0.32f, 1.0f);
	const ImVec4 warning(1.0f, 0.64f, 0.28f, 1.0f);
	const ImVec4 label(0.85f, 0.85f, 0.85f, 1.0f);
	ImGui::TextUnformatted("CALIBRATION SAVED");
	ImGui::Separator();
	ImGui::SetWindowFontScale(0.8f * unit / io.FontGlobalScale);
	const auto row = [&](const char* name, const ImVec4* colour, const char* format, auto... values) {
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::TextColored(label, "%s", name);
		ImGui::TableSetColumnIndex(1);
		if (colour)
			ImGui::TextColored(*colour, format, values...);
		else
			ImGui::Text(format, values...);
	};
	if (ImGui::BeginTable("##RSModsCalibrationResultRows", 2)) {
		ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 110.0f * unit);
		ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
		if (resultInstrumentTick_ == resultTick) {
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::TextColored(label, "Instrument");
			ImGui::TableSetColumnIndex(1);
			ImGui::TextWrapped("%s", resultInstrumentName_.c_str());
			row("Position", nullptr, "%s", resultInstrumentPosition_.c_str());
		}
		row("Input", nullptr, "%s", CaptureModeName(captureMode));
		row("Accepted level", nullptr, "%.1f dBFS (estimated)", LoadFloat(g_resultLevelBits));
		if (g_resultClipped.load(std::memory_order_relaxed))
			row("Trim", nullptr, "not stored: input clipped, lower your interface gain");
		else if (g_resultTrimReady.load(std::memory_order_relaxed))
			row("Trim", nullptr, "%.1f dB (%s)", LoadFloat(g_resultTrimBits), ResultTrimStatusName());
		const auto volume = CalibrationPolicy::ResultVolumeFor(captureMode,
			g_resultManualGain.load(std::memory_order_relaxed));
		if (volume == CalibrationPolicy::ResultVolume::Interface)
			row("Input volume", nullptr, "Set on interface");
		else if (volume == CalibrationPolicy::ResultVolume::GameGain)
			row("Input volume", nullptr, "%.0f%%", gain * 100.0f);
		else
			row("Input volume", nullptr, "unavailable");
		if (floorSaved) {
			row("Noise median", nullptr, "%.1f dBFS", LoadFloat(g_resultMedianBits));
			row("Noise P95", nullptr, "%.1f dBFS", LoadFloat(g_resultP95Bits));
			row("Jitter", nullptr, "%.1f dB", LoadFloat(g_resultJitterBits));
			row("Floor saved", &highlight, "%.1f dBFS", LoadFloat(g_resultFloorBits));
			row("Floor rule", nullptr, "%s", CalibrationPolicy::FloorRuleName(
				static_cast<CalibrationPolicy::FloorRule>(g_resultFloorRule.load(std::memory_order_relaxed))));
			char rangeText[64]{};
			CalibrationPolicy::FormatRangeHeadroom(rangeText, sizeof(rangeText),
				LoadFloat(g_resultRangeBits), LoadFloat(g_resultHeadroomBits));
			row("Range", snrReady && LoadFloat(g_resultSnrBits) < 40.0f ? &warning : nullptr,
				"%s%s", rangeText + 6, snrReady && LoadFloat(g_resultSnrBits) < 40.0f ? "  noisy input" : "");
			row("Mute set", nullptr, "%s", MuteSetName(g_resultMuteSet.load(std::memory_order_relaxed)));
			row("Offset", nullptr, "%+d dB", g_resultOffset.load(std::memory_order_relaxed));
		}
		else {
			row("Noise median", nullptr, "unavailable");
			row("Noise P95", nullptr, "unavailable");
			row("Jitter", nullptr, "unavailable");
			row("Floor saved", &warning, "previous value kept");
			char rangeText[64]{};
			CalibrationPolicy::FormatRangeHeadroom(rangeText, sizeof(rangeText),
				LoadFloat(g_resultRangeBits), LoadFloat(g_resultHeadroomBits));
			row("Range", nullptr, "%s", rangeText + 6);
			row("Mute set", nullptr, "none");
		}
		ImGui::EndTable();
	}
	ImGui::SetWindowFontScale(1.0f);
	ImGui::End();
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);
}

bool CalibrationMod::OverlayVisible() noexcept {
	const auto multiplayerTick = g_multiplayerOverlayTick.load(std::memory_order_acquire);
	if (multiplayerTick && GetTickCount() - multiplayerTick < 600 && HooksEnabled())
		return true;

	return HasRecentCalibrationPublication();
}

void CalibrationMod::DrawOverlay() {
	const ImGuiIO& io = ImGui::GetIO();
	const std::uint32_t lastSeen = g_lastSeenTick.load(std::memory_order_acquire);
	const bool enabled = HooksEnabled();
	static const std::string noMenu;
	const std::string& menu = enabled ? CachedCurrentMenu() : noMenu;
	const bool multiplayer = menu == "CalibrationMeter_MP";
	if (multiplayer) {
		const auto now = GetTickCount();
		g_multiplayerOverlayTick.store(now, std::memory_order_release);
		lastMultiplayerTick_ = now;
		visibility_ = 0.0f;
		if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || io.FontGlobalScale <= 0.0f)
			return;
		// Each player's panel sits under its own native bar.
		const float menuWidth = (std::min)(io.DisplaySize.x, io.DisplaySize.y * (16.0f / 9.0f));
		const float unit = menuWidth / 1366.0f;
		const float left = (io.DisplaySize.x - menuWidth) * 0.5f + 68.0f * unit;
		const float top = (io.DisplaySize.y - 768.0f * unit) * 0.5f;
		const float width = (std::min)(540.0f * unit, menuWidth - 92.0f * unit);
		DrawPlayerPanel(0, "##RSModsCalibrationP1", left, top + 172.0f * unit, width, unit, 1.0f, true);
		DrawPlayerPanel(1, "##RSModsCalibrationP2", left, top + 541.0f * unit, width, unit, 1.0f, true);
		return;
	}

	g_multiplayerOverlayTick.store(0, std::memory_order_release);
	if (lastMultiplayerTick_) {
		// Wait for a new single-player publication before using the legacy display and results.
		if (!Contains(menu, GameState::calibrationMenus) && menu != "FECalibrationMeter")
			return;
		if (static_cast<std::int32_t>(lastSeen - lastMultiplayerTick_) <= 0)
			return;
		resultNotBefore_ = lastSeen;
		lastMultiplayerTick_ = 0;
	}
	const float fadeTarget = CalibrationPolicy::OverlayOpacity(lastSeen, GetTickCount());
	const float fadeStep = (std::min)(1.0f, io.DeltaTime / 0.2f);
	visibility_ = fadeTarget < visibility_ ? fadeTarget : (std::min)(fadeTarget, visibility_ + fadeStep);
	if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || io.FontGlobalScale <= 0.0f)
		return;
	if (visibility_ <= 0.001f) {
		for (auto& readout : g_readouts)
			if (readout.valid)
				readout = {};
		DrawResults(lastSeen);
		return;
	}

	const float menuWidth = (std::min)(io.DisplaySize.x, io.DisplaySize.y * (16.0f / 9.0f));
	const float menuLeft = (io.DisplaySize.x - menuWidth) * 0.5f;
	const float unit = menuWidth / 1366.0f;
	const float menuTop = (io.DisplaySize.y - 768.0f * unit) * 0.5f;
	const float width = (std::min)(540.0f * unit, menuWidth - 92.0f * unit);
	// Keep the panel in the blank upper-left area between the meter and checklist.
	DrawPlayerPanel(g_overlayPlayer.load(std::memory_order_relaxed) & 1u, "##RSModsCalibrationMeter",
		menuLeft + 68.0f * unit, menuTop + 172.0f * unit, width, unit, visibility_, false);
}

void CalibrationMod::DrawPlayerPanel(std::uint32_t player, const char* windowId, float left, float top,
	float width, float unit, float visibility, bool multiplayer) {
	const ImGuiIO& io = ImGui::GetIO();
	const float fontScale = unit / io.FontGlobalScale;
	ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(width, 160.0f * unit), ImGuiCond_Always);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * unit, 7.0f * unit));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, visibility);
	ImGui::Begin(windowId, nullptr, flags);
	ImGui::SetWindowFontScale(fontScale);

	const auto& slot = g_overlay[player];
	const std::uint32_t now = GetTickCount();
	const std::uint32_t slotTick = slot.tick.load(std::memory_order_acquire);
	// A single-player panel is only drawn while the screen publishes; in multiplayer each player is judged alone.
	const bool active = !multiplayer || (slotTick && now - slotTick < 600);
	const std::uint32_t state = slot.state.load(std::memory_order_acquire);
	const auto stage = static_cast<OverlayStage>(state & 0xFFu);
	const auto status = static_cast<LevelStatus>((state >> 8) & 0xFFu);
	const bool floorReady = (state & (1u << 17)) != 0;
	const float levelOffset = stage == OverlayStage::MuteStrings
		? 0.0f : CalibrationPolicy::kDetectorToInputRmsDb;
	const float heldDetectorDb = LoadFloat(slot.peakBits);
	const bool playingStage = stage == OverlayStage::InputGain || stage == OverlayStage::Validation
		|| stage == OverlayStage::Complete;
	const bool peakReady = active && playingStage
		&& slot.peakReady.load(std::memory_order_acquire) != 0;
	// The bar integrates the measure the hold counts: the 50 ms detector peak while it is held,
	// otherwise the live detector level, both shifted onto the input scale.
	const float countedDb = (peakReady ? heldDetectorDb : LoadFloat(slot.levelBits)) + levelOffset;
	auto& view = g_meterViews[player & 1u];
	if (!view.valid || view.stage != stage || GetTickCount() - view.tick > 1000) {
		view = {};
		view.valid = true;
		view.stage = stage;
	}
	view.tick = GetTickCount();
	const float frameSeconds = CalibrationPolicy::FrameDelta(io.DeltaTime);
	view.integratedDb = CalibrationPolicy::IntegrateLevel(view.integratedDb,
		active ? countedDb : CalibrationPolicy::kMeterFloorDb, frameSeconds);
	if (playingStage) {
		view.signal = CalibrationPolicy::AdvanceSignalPeak(view.signal, view.integratedDb, frameSeconds);
		view.noise = CalibrationPolicy::AdvanceNoisePeak(view.noise, view.integratedDb, frameSeconds);
	}
	if (stage == OverlayStage::MuteStrings) {
		view.signal = CalibrationPolicy::AdvanceSignalPeak(view.signal,
			active ? countedDb : CalibrationPolicy::kMeterFloorDb, frameSeconds,
			CalibrationPolicy::kNoiseDisplayFallDbPerSecond);
	}
	const float levelDb = stage == OverlayStage::MuteStrings ? view.signal.db : view.integratedDb;
	const float floorDb = LoadFloat(slot.floorBits);
	const float gain = LoadFloat(slot.gainBits);
	const bool signalJitterReady = stage == OverlayStage::Validation
		|| stage == OverlayStage::Complete;
	const bool jitterReady = floorReady || signalJitterReady;
	const float jitter = signalJitterReady ? LoadFloat(slot.jitterBits) : LoadFloat(slot.floorJitterBits);
	const float progress = LoadFloat(slot.progressBits);
	const bool aboveTarget = status == LevelStatus::TooLoud || status == LevelStatus::TurnDown;
	const char* warning = aboveTarget ? nullptr : StatusTitle(status);
	const auto captureMode = static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire));
	const char* inputMode = CaptureModeName(captureMode);
	// ASIO never uses the Windows endpoint gain, so the percentage would be meaningless.
	const bool asioInput = captureMode == CaptureMode::Asio;
	const bool notQuiet = stage == OverlayStage::MuteStrings
		&& slot.notQuiet.load(std::memory_order_relaxed);
	const bool instrumentRun = player == 0 && InstrumentPolicy::UsesInstrumentOffset(
		g_instrumentCalibrationStage.load(std::memory_order_acquire));
	const int margin = instrumentRun ? FloorOffset(0) : g_requestedOffsetDb[player & 1u].load(std::memory_order_acquire);
	auto& readout = g_readouts[player & 1u];
	const bool snrReady = active && playingStage && floorReady;
	const float snr = levelDb - floorDb;
	// The title warning is held like the others, on the last status that raised it.
	if (warning)
		readout.titleStatus = status;
	const bool showTitleWarning = CalibrationPolicy::UpdateNotice(readout.titleWarning, warning != nullptr, now);
	const bool showAboveTarget = CalibrationPolicy::UpdateNotice(readout.aboveTarget, aboveTarget, now);
	const bool showNotQuiet = CalibrationPolicy::UpdateNotice(readout.notQuiet, notQuiet, now);
	const bool showNoisyInput = CalibrationPolicy::UpdateNotice(readout.noisyInput, snrReady && snr < 40.0f, now);

	const std::uint32_t readoutKey = static_cast<std::uint32_t>(stage)
		| (static_cast<std::uint32_t>(status) << 8) | (active ? 1u << 16 : 0u)
		| (floorReady ? 1u << 17 : 0u) | (peakReady ? 1u << 18 : 0u) | (notQuiet ? 1u << 19 : 0u)
		| (asioInput ? 1u << 22 : 0u) | (multiplayer ? 1u << 23 : 0u) | (jitterReady ? 1u << 24 : 0u)
		| (showTitleWarning ? 1u << 25 : 0u);
	const bool refresh = !readout.valid || readout.key != readoutKey || readout.margin != margin
		|| now - readout.tick >= kReadoutIntervalMilliseconds;

	const float safeGain = std::isfinite(gain)
		? std::clamp(gain, CalibrationPolicy::kMinimumGain, CalibrationPolicy::kMaximumGain)
		: CalibrationPolicy::kMinimumGain;
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const auto alpha = [&](int value) { return static_cast<int>(value * visibility); };
	const ImU32 white = IM_COL32(255, 255, 255, alpha(255));
	const ImU32 red = IM_COL32(255, 72, 64, alpha(255));
	const ImU32 orange = IM_COL32(255, 165, 64, alpha(255));
	const ImU32 shadow = IM_COL32(0, 0, 0, alpha(160));
	const ImU32 dim = IM_COL32(215, 215, 215, alpha(255));
	const ImVec2 windowMin = ImGui::GetWindowPos();
	const float contentLeft = windowMin.x + 10.0f * unit;
	const float contentTop = windowMin.y + 7.0f * unit;
	const float contentWidth = width - 20.0f * unit;
	const float fontSize = ImGui::GetFontSize();
	const auto shadowedText = [&](ImVec2 at, ImU32 colour, const char* text, float scale) {
		const float size = fontSize * scale;
		drawList->AddText(ImGui::GetFont(), size,
			ImVec2(at.x + 1.0f * unit, at.y + 1.0f * unit), shadow, text);
		drawList->AddText(ImGui::GetFont(), size, at, colour, text);
	};

	const ImU32 titleColor = white;
	const float gainColumnWidth = 122.0f * unit;
	const float gainColumnLeft = contentLeft + contentWidth - gainColumnWidth;
	const float metricY = contentTop + 17.0f * unit;
	const float dataWidth = asioInput ? contentWidth : contentWidth - gainColumnWidth - 12.0f * unit;
	if (refresh) {
		readout.valid = true;
		readout.key = readoutKey;
		readout.margin = margin;
		readout.tick = now;
		char stateTitle[48]{};
		if (stage == OverlayStage::MuteStrings)
			std::snprintf(stateTitle, sizeof(stateTitle), "MUTE STRINGS");
		else if (stage == OverlayStage::Validation)
			std::snprintf(stateTitle, sizeof(stateTitle), "PLAY NORMALLY  %.0f%%", progress);
		else if (stage == OverlayStage::Complete)
			std::snprintf(stateTitle, sizeof(stateTitle), "CALIBRATION COMPLETE");
		else
			std::snprintf(stateTitle, sizeof(stateTitle), "INPUT CALIBRATION");
		if (multiplayer)
			std::snprintf(readout.title, sizeof(readout.title), "P%u  %s", player + 1, stateTitle);
		else
			std::snprintf(readout.title, sizeof(readout.title), "%s", stateTitle);
		std::snprintf(readout.mode, sizeof(readout.mode), "%s MODE%s", inputMode, asioInput ? " | set the level on your interface" : "");
		if (active)
			std::snprintf(readout.gain, sizeof(readout.gain), "GAIN %d%%",
				static_cast<int>(safeGain * 100.0f + 0.5f));
		else
			std::snprintf(readout.gain, sizeof(readout.gain), "GAIN --");
		if (active)
			std::snprintf(readout.level, sizeof(readout.level), "%.1f dBFS", levelDb);
		else
			std::snprintf(readout.level, sizeof(readout.level), "--");
		std::snprintf(readout.target, sizeof(readout.target), "%.0f dBFS",
			CalibrationPolicy::kTargetDb + CalibrationPolicy::kDetectorToInputRmsDb);
		if (peakReady)
			std::snprintf(readout.held, sizeof(readout.held), "%6.1f dB", heldDetectorDb);
		else
			std::snprintf(readout.held, sizeof(readout.held), "--");
		// The median and jitter read measuring until a mute step has produced a result.
		if (floorReady)
			std::snprintf(readout.median, sizeof(readout.median), "%6.1f dBFS", floorDb);
		else if (stage == OverlayStage::MuteStrings)
			std::snprintf(readout.median, sizeof(readout.median), "MEASURING");
		else
			std::snprintf(readout.median, sizeof(readout.median), "--");
		if (jitterReady)
			std::snprintf(readout.jitter, sizeof(readout.jitter), "%6.1f dB", jitter);
		else if (stage == OverlayStage::MuteStrings)
			std::snprintf(readout.jitter, sizeof(readout.jitter), "MEASURING");
		else
			std::snprintf(readout.jitter, sizeof(readout.jitter), "--");
		{
			const float savedFloor = CalibrationPolicy::FloorFromReadings(floorDb,
				LoadFloat(slot.floorJitterBits), LoadFloat(slot.floorP99Bits), margin);
			const float range = snrReady ? NoiseGatePolicy::RangeDb(LoadFloat(slot.acceptedLevelBits), savedFloor) : std::numeric_limits<float>::quiet_NaN();
			const float headroom = active && playingStage
				? CalibrationPolicy::HeadroomDb(LoadFloat(slot.loudPeakBits)) : std::numeric_limits<float>::quiet_NaN();
			char text[64]{};
			CalibrationPolicy::FormatRangeHeadroom(text, sizeof(text), range, headroom);
			std::snprintf(readout.snr, sizeof(readout.snr), "%s", text);
		}

	}
	shadowedText(ImVec2(contentLeft, contentTop), titleColor, readout.title, 0.72f);
	shadowedText(ImVec2(contentLeft + (asioInput ? 150.0f * unit : dataWidth * 0.62f), contentTop), white, readout.mode, 0.65f);
	shadowedText(ImVec2(contentLeft, metricY), white, readout.level, 0.94f);

	const float barHeight = 10.0f * unit;
	const float rounding = 4.0f * unit;
	const ImVec2 barMin(contentLeft, contentTop + 49.0f * unit);
	const ImVec2 barMax(barMin.x + dataWidth, barMin.y + barHeight);
	const float rangeMin = -96.0f;
	const float rangeMax = 3.0f;
	const auto positionForDb = [&](float db) {
		return barMin.x + (barMax.x - barMin.x)
			* std::clamp((db - rangeMin) / (rangeMax - rangeMin), 0.0f, 1.0f);
	};
	const ImU32 trough = IM_COL32(24, 26, 28, alpha(255));
	const ImU32 fill = status == LevelStatus::Clipping ? red
		: aboveTarget ? orange
		: status == LevelStatus::Settling ? IM_COL32(60, 200, 240, alpha(255))
		: IM_COL32(225, 190, 65, alpha(255));
	drawList->AddRectFilled(barMin, barMax, trough, rounding);
	const float targetLowDb = CalibrationPolicy::kWindowLowDb
		+ CalibrationPolicy::kDetectorToInputRmsDb;
	const float targetHighDb = CalibrationPolicy::kWindowHighDb
		+ CalibrationPolicy::kDetectorToInputRmsDb;
	const float targetLeft = positionForDb(targetLowDb);
	const float targetRight = positionForDb(targetHighDb);
	// Guides stay on the input scale through every step, even when mute has no level to judge.
	const float targetLabelWidth = ImGui::CalcTextSize(readout.target).x * 0.62f;
	shadowedText(ImVec2(positionForDb(CalibrationPolicy::kTargetDb + CalibrationPolicy::kDetectorToInputRmsDb) - targetLabelWidth * 0.5f,
		barMin.y - fontSize * 0.62f - 2.0f * unit), dim, readout.target, 0.62f);
	if (active) {
		drawList->PushClipRect(barMin, ImVec2(positionForDb(levelDb), barMax.y), true);
		drawList->AddRectFilled(barMin, barMax, fill, rounding);
		drawList->PopClipRect();
	}

	drawList->AddRectFilled(ImVec2(targetRight, barMin.y), barMax,
		IM_COL32(255, 165, 64, alpha(120)), rounding);

	drawList->AddRectFilled(ImVec2(targetLeft, barMin.y), ImVec2(targetRight, barMax.y),
		IM_COL32(150, 220, 150, alpha(70)), rounding);
	constexpr std::array<float, 5> meterTicks{ -80.0f, -60.0f, -40.0f, -20.0f, 0.0f };
	for (const float tickDb : meterTicks) {
		const float tickX = positionForDb(tickDb);
		drawList->AddLine(ImVec2(tickX, barMin.y), ImVec2(tickX, barMax.y),
			IM_COL32(160, 170, 180, alpha(100)), 1.0f * unit);
	}
	drawList->AddLine(ImVec2(targetLeft, barMin.y - 2.0f * unit),
		ImVec2(targetLeft, barMax.y + 2.0f * unit), white, 1.0f * unit);
	drawList->AddLine(ImVec2(targetRight, barMin.y - 2.0f * unit),
		ImVec2(targetRight, barMax.y + 2.0f * unit), white, 1.0f * unit);
	if (active && playingStage && view.signal.db > -90.0f) {
		// Where the player's input lands: the highest integrated level, held then falling.
		const float peakX = positionForDb(view.signal.db);
		drawList->AddLine(ImVec2(peakX, barMin.y - 3.0f * unit),
			ImVec2(peakX, barMax.y + 2.0f * unit), white, 1.5f * unit);
		drawList->AddTriangleFilled(ImVec2(peakX, barMin.y - 2.0f * unit),
			ImVec2(peakX - 4.0f * unit, barMin.y - 8.0f * unit),
			ImVec2(peakX + 4.0f * unit, barMin.y - 8.0f * unit), white);
	}
	if (active && playingStage && view.noise.ready) {
		// The quiet level: the top of recent integrated readings with no note ringing.
		const float noiseX = positionForDb(view.noise.topDb);
		const ImU32 noiseColor = IM_COL32(120, 170, 255, alpha(255));
		drawList->AddLine(ImVec2(noiseX, barMin.y - 1.0f * unit),
			ImVec2(noiseX, barMax.y + 2.0f * unit), noiseColor, 1.5f * unit);
		drawList->AddTriangleFilled(ImVec2(noiseX, barMax.y + 1.0f * unit),
			ImVec2(noiseX - 3.5f * unit, barMax.y + 6.0f * unit),
			ImVec2(noiseX + 3.5f * unit, barMax.y + 6.0f * unit), noiseColor);
	}
	const float truePeak = LoadFloat(slot.truePeakBits);
	if (active && playingStage && truePeak > 0.0f) {
		// The raw sample peak; its distance to the 0 dBFS tick is the headroom left before clipping.
		const float truePeakDb = 20.0f * std::log10(truePeak);
		const float truePeakX = positionForDb(truePeakDb);
		const bool clippingPeak = InputTrimPolicy::IsClippingPeak(truePeak);
		const bool nearClippingPeak = InputTrimPolicy::IsNearClippingPeak(truePeak);
		const ImU32 truePeakColor = clippingPeak ? red
			: nearClippingPeak ? orange : IM_COL32(255, 120, 200, alpha(255));
		drawList->AddLine(ImVec2(truePeakX, barMin.y - 1.0f * unit),
			ImVec2(truePeakX, barMax.y + 1.0f * unit), truePeakColor, 2.0f * unit);
	}
	if (floorReady) {
		const float floorX = positionForDb(floorDb);
		drawList->AddLine(ImVec2(floorX, barMin.y - 2.0f * unit),
			ImVec2(floorX, barMax.y + 2.0f * unit), IM_COL32(255, 218, 80, alpha(255)), 2.0f * unit);
	}
	if (status == LevelStatus::Clipping)
		drawList->AddCircleFilled(ImVec2(barMax.x - 4.0f * unit, (barMin.y + barMax.y) * 0.5f),
			5.0f * unit, red);
	const char* const cellLabels[3] = { "HELD DETECTOR", "NOISE MEDIAN", "JITTER" };
	const char* const cellValues[3] = { readout.held, readout.median, readout.jitter };
	const float valueX = contentLeft + 150.0f * unit;
	const float characterWidth = fontSize * 0.9f * 0.65f;
	for (int i = 0; i < 3; ++i) {
		const float y = contentTop + (81.0f + 18.0f * static_cast<float>(i)) * unit;
		shadowedText(ImVec2(contentLeft, y), white, cellLabels[i], 0.85f);
		for (std::size_t column = 0; cellValues[i][column]; ++column) {
			const char character[2] = { cellValues[i][column], '\0' };
			const float x = valueX + characterWidth * static_cast<float>(column);
			shadowedText(ImVec2(x, y), white, character, 0.9f);
		}
	}
	const float snrY = contentTop + 139.0f * unit;
	shadowedText(ImVec2(contentLeft, snrY), showNoisyInput ? orange : dim, readout.snr, 0.72f);
	const bool clippedWhileLoud = active && playingStage
		&& slot.clippedWhileLoud.load(std::memory_order_relaxed) != 0;
	const bool nearClippingWhileLoud = active && playingStage
		&& InputTrimPolicy::IsNearClippingPeak(LoadFloat(slot.loudPeakBits));
	const char* advice = stage == OverlayStage::MuteStrings
		? "Mute the strings and let them settle" : "";
	ImU32 statusColor = white;
	if (clippedWhileLoud || status == LevelStatus::Clipping) {
		advice = "Clipping: lower your interface gain";
		statusColor = red;
	}
	else if (nearClippingWhileLoud) {
		advice = "Near clipping: little headroom remains";
		statusColor = orange;
	}
	else if (showAboveTarget) {
		advice = "Above target: play a little softer or lower your interface gain";
		statusColor = orange;
	}
	else if (showNotQuiet) {
		advice = "Mute the strings and let them settle";
		statusColor = orange;
	}
	else if (status == LevelStatus::Settling || stage == OverlayStage::Complete) {
		advice = "In range: keep playing normally";
		statusColor = IM_COL32(150, 220, 150, alpha(255));
	}
	shadowedText(ImVec2(contentLeft, contentTop + 64.0f * unit), statusColor, advice, 0.65f);

	const float gainPosition = (safeGain - CalibrationPolicy::kMinimumGain)
		/ (CalibrationPolicy::kMaximumGain - CalibrationPolicy::kMinimumGain);
	const float gainTrackTop = contentTop + 27.0f * unit;
	const float gainTrackBottom = contentTop + 99.0f * unit;
	const float gainTrackX = gainColumnLeft + 80.0f * unit;
	const float gainMarkerY = gainTrackBottom - gainPosition * (gainTrackBottom - gainTrackTop);
	const ImVec2 gainTrackMin(gainTrackX - 5.0f * unit, gainTrackTop);
	const ImVec2 gainTrackMax(gainTrackX + 5.0f * unit, gainTrackBottom);
	if (!asioInput)
		drawList->AddRectFilled(gainTrackMin, gainTrackMax, trough, 4.0f * unit);
	if (active && !asioInput)
		drawList->AddRectFilled(ImVec2(gainTrackMin.x, gainMarkerY), gainTrackMax,
			IM_COL32(60, 200, 240, alpha(230)), 4.0f * unit);
	for (int i = 0; i <= 4 && !asioInput; ++i) {
		const float position = static_cast<float>(i) / 4.0f;
		const float y = gainTrackBottom - position * (gainTrackBottom - gainTrackTop);
		drawList->AddLine(ImVec2(gainTrackX - 8.0f * unit, y),
			ImVec2(gainTrackX + 8.0f * unit, y), dim, 1.0f * unit);
		if (i == 0 || i == 2 || i == 4) {
			const char* label = i == 0 ? "0" : i == 2 ? "50" : "100";
			shadowedText(ImVec2(gainColumnLeft + 42.0f * unit, y - 5.0f * unit),
				dim, label, 0.55f);
		}
	}
	if (active && !asioInput)
		drawList->AddLine(ImVec2(gainTrackX - 10.0f * unit, gainMarkerY),
			ImVec2(gainTrackX + 10.0f * unit, gainMarkerY), white, 2.5f * unit);
	if (!asioInput)
		shadowedText(ImVec2(gainColumnLeft + 35.0f * unit, gainTrackBottom + 9.0f * unit),
			dim, readout.gain, 0.65f);
	ImGui::SetWindowFontScale(1.0f);

	const ImVec2 windowMax(windowMin.x + ImGui::GetWindowSize().x, windowMin.y + ImGui::GetWindowSize().y);
	const float plateRounding = 6.0f * unit;
	const ImU32 plate = IM_COL32(kPlateRed, kPlateGreen, kPlateBlue, alpha(kPlateAlpha));
	ImDrawList* background = ImGui::GetBackgroundDrawList();
	background->AddRectFilled(windowMin, windowMax, plate, plateRounding);

	ImGui::End();
	ImGui::PopStyleVar(3);
}

static Framework::ModRegistrar<CalibrationMod> _calibrationReg;

bool CalibrationMod::InstrumentPanelShown() noexcept {
	const auto tick = g_instrumentPanelTick.load(std::memory_order_acquire);
	return tick && GetTickCount() - tick < 600 && HooksEnabled();
}

// The instrument panel or the pickup chip: either takes the mouse.
bool CalibrationMod::InstrumentPanelVisible() noexcept {
	return InstrumentPanelShown() || PickupChipVisible();
}

bool CalibrationMod::PickupChipVisible() noexcept {
	const auto tick = g_pickupChipTick.load(std::memory_order_acquire);
	return tick && GetTickCount() - tick < 600 && HooksEnabled();
}

bool CalibrationMod::InstrumentPanelWantsInput() noexcept {
	const bool chip = PickupChipVisible();
	if (!InstrumentPanelVisible())
		return false;
	if (g_instrumentFieldActive.load(std::memory_order_acquire))
		return true;

	POINT mouse{};
	RECT client{};
	const auto window = D3DHooks::hThisWnd;
	if (!window || !GetCursorPos(&mouse) || !ScreenToClient(window, &mouse) || !GetClientRect(window, &client))
		return false;

	const bool overChip = chip && mouse.x >= g_pickupChipRect[0].load() && mouse.y >= g_pickupChipRect[1].load()
		&& mouse.x < g_pickupChipRect[2].load() && mouse.y < g_pickupChipRect[3].load();
	if (overChip)
		return true;
	if (!InstrumentPanelShown())
		return false;
	const float width = static_cast<float>(client.right);
	const float height = static_cast<float>(client.bottom);
	const float unit = (std::min)(width / 1366.0f, height / 768.0f);
	const float left = (width - 1366.0f * unit) * 0.5f + 896.0f * unit;
	const float top = (height - 768.0f * unit) * 0.5f + 262.0f * unit;
	const float panelHeight = GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024
		? kLearnAndPlayInstrumentPanelHeight : kInstrumentPanelHeight;
	return mouse.x >= left && mouse.x < left + 414.0f * unit
		&& mouse.y >= top && mouse.y < top + panelHeight * unit;
}

namespace {
	// Formats a number only when it changes, so unchanged values are not formatted every frame.
	struct CachedNumberText {
		bool valid = false;
		int value = 0;
		char text[24]{};

		const char* Get(int number, const char* format) {
			if (!valid || number != value) {
				std::snprintf(text, sizeof(text), format, number);
				value = number;
				valid = true;
			}
			return text;
		}
	};

	struct InstrumentPanelDrawing {
		ImVec2 origin;
		float unit;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		ImFont* font = ImGui::GetFont();
		static constexpr ImU32 white = IM_COL32(255, 255, 255, 255);
		static constexpr ImU32 grey = IM_COL32(255, 255, 255, 255);
		static constexpr ImU32 dim = IM_COL32(255, 255, 255, 255);
		static constexpr ImU32 cyan = IM_COL32(60, 190, 230, 255);
		static constexpr ImU32 green = IM_COL32(110, 200, 110, 255);
		static constexpr ImU32 amber = IM_COL32(235, 170, 60, 255);
		static constexpr ImU32 disabledInk = IM_COL32(110, 114, 116, 255);

		ImVec2 point(float x, float y) const {
			return ImVec2(origin.x + x * unit, origin.y + y * unit);
		}

		float width(const char* value, float size) const {
			return font->CalcTextSizeA(size, FLT_MAX, 0, value).x;
		}

		void text(float x, float y, float size, ImU32 color, const char* value) const {
			draw->AddText(font, size * unit, point(x, y), color, value);
		}

		bool hit(const char* id, float x, float y, float w, float h) const {
			ImGui::SetCursorScreenPos(point(x, y));
			return ImGui::InvisibleButton(id, ImVec2(w * unit, h * unit));
		}

		void line(float y) const {
			draw->AddLine(point(10, y), point(404, y), IM_COL32(130, 133, 133, 255), unit);
		}

		void SectionHeader(float y, const char* label) const {
			line(y);
			text(12, y + 2, 17, white, label);
		}

		void AutoPickupButton(const char* id, float x, float y, float w, float h, bool autoOn, bool canTurnOn) const {
			const bool effectiveAutoOn = autoOn && canTurnOn;
			const bool interactive = effectiveAutoOn || canTurnOn;
			const ImVec2 topLeft = point(x, y);
			const ImVec2 bottomRight = point(x + w, y + h);
			const bool hovered = interactive && ImGui::IsMouseHoveringRect(topLeft, bottomRight);

			const char* label = effectiveAutoOn ? "AUTO ON" : (canTurnOn ? "AUTO OFF" : "AUTO LOCKED");
			const ImU32 fill = effectiveAutoOn
				? (hovered ? IM_COL32(46, 112, 58, 245) : IM_COL32(36, 92, 46, 235))
				: canTurnOn
					? (hovered ? IM_COL32(66, 76, 82, 245) : IM_COL32(52, 58, 62, 235))
					: IM_COL32(56, 58, 60, 225);
			const ImU32 border = effectiveAutoOn ? green : (canTurnOn ? cyan : IM_COL32(165, 168, 170, 255));
			const ImU32 ink = interactive ? white : IM_COL32(205, 208, 210, 255);
			const float borderWidth = interactive ? 1.5f * unit : unit;

			draw->AddRectFilled(topLeft, bottomRight, fill, 4.0f * unit);
			draw->AddRect(topLeft, bottomRight, border, 4.0f * unit, 0, borderWidth);
			const float labelX = x + (w - width(label, 13.0f)) * 0.5f;
			const float labelY = y + (h - 13.0f) * 0.5f - 1.0f;
			text(labelX, labelY, 13.0f, ink, label);

			if (hit(id, x, y, w, h) && interactive)
				g_pickupAutoRequest.store(effectiveAutoOn ? 1u : 2u, std::memory_order_release);

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", effectiveAutoOn ? "Auto follows the pickup you play on in songs. Click to turn it off."
					: canTurnOn ? "Click to let Auto follow the pickup you play on in songs."
					: "Auto unlocks once every trained position has 30 calibration notes or 3 songs played on it by hand.");
		}

		int Selector(const char* id, float left, float right, float y, const char* label, const char* value,
			float labelSize = 18.0f, bool enabled = true) const {
			const ImU32 labelInk = enabled ? grey : disabledInk;
			const ImU32 valueInk = enabled ? white : disabledInk;
			const ImU32 arrowInk = enabled ? cyan : disabledInk;
			ImGui::PushID(id);
			text(left, y + 2, labelSize, labelInk, label);
			const float valueX = right - 16 - width(value, 18);
			text(valueX, y, 18, valueInk, value);
			text(valueX - 16, y, 18, arrowInk, "<");
			ImGui::BeginDisabled(!enabled);
			int direction = hit("##Previous", valueX - 22, y - 2, 20, 22) ? -1 : 0;
			text(right - 10, y, 18, arrowInk, ">");
			if (hit("##Next", right - 14, y - 2, 20, 22))
				direction = 1;
			ImGui::EndDisabled();
			ImGui::PopID();
			return direction;
		}

		bool GateSlider(const char* id, int* value, int minimum, int maximum, const char* label,
			const char* valueText, float y, const char* tooltip, bool compact) const {
			text(12, y, 18, white, label);
			text(402 - width(valueText, 18 * unit) / unit, y, 18, white, valueText);
			ImGui::SetCursorScreenPos(point(12, y + (compact ? 18.0f : 19.0f)));
			const bool changed = DottedSlider::Draw(id, value, minimum, maximum, "",
				DottedSlider::Style{ unit, 1.0f, !compact, compact ? 12.0f : 22.0f }, 390 * unit);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", tooltip);
			return changed;
		}

		bool Settings(InstrumentPolicy::Instrument& instrument, bool lpGateOnly) const {
			bool changed = false;
			ImGui::BeginDisabled(lpGateOnly);
			const int typeDelta = Selector("type", 12, 200, 91, "TYPE",
				instrument.type == InstrumentPolicy::InstrumentType::Bass ? "Bass" : "Guitar");
			if (typeDelta) {
				instrument.type = instrument.type == InstrumentPolicy::InstrumentType::Bass
					? InstrumentPolicy::InstrumentType::Guitar : InstrumentPolicy::InstrumentType::Bass;
				instrument.strings = InstrumentPolicy::ClampStrings(instrument.type, instrument.strings);
			}
			changed = changed || typeDelta != 0;

			static CachedNumberText stringsText;
			const int stringsDelta = Selector("strings", 218, 402, 91, "STRINGS", stringsText.Get(instrument.strings, "%d"));
			instrument.strings = InstrumentPolicy::ClampStrings(instrument.type, instrument.strings + stringsDelta);
			changed = changed || stringsDelta != 0;

			// A piezo has one fixed position, so its switch row is drawn disabled.
			const bool piezo = instrument.piezo;
			const int switchDelta = Selector("switch", 12, 200, 115, "SWITCH",
				instrument.pickupSwitch == InstrumentPolicy::SwitchType::ThreeWay ? "3-way" : "5-way", 18.0f, !piezo);
			if (switchDelta)
				InstrumentPolicy::SetSwitch(instrument, instrument.pickupSwitch == InstrumentPolicy::SwitchType::ThreeWay
					? InstrumentPolicy::SwitchType::FiveWay : InstrumentPolicy::SwitchType::ThreeWay);
			changed = changed || switchDelta != 0;

			const int pickupsDelta = Selector("pickups", 218, 402, 115, "PICKUPS",
				InstrumentPolicy::PickupName(instrument));
			if (pickupsDelta)
				InstrumentPolicy::CyclePickup(instrument, pickupsDelta);
			changed = changed || pickupsDelta != 0;
			ImGui::EndDisabled();
			return changed;
		}

		bool NoiseGateSettings(InstrumentPolicy::Instrument& instrument, bool lpGateOnly) const {
			bool changed = false;
			const bool compact = !lpGateOnly;
			const float headerLineY = lpGateOnly ? 254.0f : 253.0f;
			const float firstRowY = lpGateOnly ? 277.0f : 269.0f;
			const float rowSpacing = lpGateOnly ? 36.0f : 28.0f;
			SectionHeader(headerLineY, "NOISE GATE (all tones)");
			if (ImGui::IsMouseHoveringRect(point(12, headerLineY), point(240, headerLineY + 15)))
				ImGui::SetTooltip("Fine-tunes the gate your calibration measured, for every tone on this guitar");

			static CachedNumberText offsetText;
			int offset = lpGateOnly ? g_requestedOffsetDb[0].load(std::memory_order_acquire) : instrument.gateOffsetDb;
			const bool offsetChanged = GateSlider("##GateThreshold", &offset,
				InstrumentPolicy::kMinimumGateOffsetDb, InstrumentPolicy::kMaximumGateOffsetDb,
				"THRESHOLD", offsetText.Get(offset, "%+d dB"), firstRowY,
				lpGateOnly ? "Used on the next calibration"
					: "0 = calibrated. Higher cuts more noise, lower lets quieter notes ring.", compact);
			if (lpGateOnly) {
				if (offsetChanged)
					g_requestedOffsetDb[0].store(CalibrationPolicy::ClampFloorOffset(offset), std::memory_order_release);
			}
			else {
				instrument.gateOffsetDb = InstrumentPolicy::ClampGateOffset(offset);
			}
			changed = changed || offsetChanged;

			static CachedNumberText hysteresisText;
			int hysteresis = instrument.hysteresisDb;
			const bool hysteresisChanged = GateSlider("##GateGuard", &hysteresis, 0, 12, "GUARD",
				hysteresis ? hysteresisText.Get(hysteresis, "%d dB") : "Off",
				firstRowY + rowSpacing, "Makes opening harder so the gate does not flutter at the edge", compact);
			instrument.hysteresisDb = (std::clamp)(hysteresis, 0, 12);
			changed = changed || hysteresisChanged;

			static CachedNumberText holdText;
			instrument.holdMs = (std::clamp)(instrument.holdMs, 0, 1000);
			int holdPosition = instrument.holdMs / 20;
			const bool holdChanged = GateSlider("##GateDecay", &holdPosition, 0, 50, "DECAY",
				instrument.holdMs ? holdText.Get(instrument.holdMs, "%d ms") : "Off",
				firstRowY + rowSpacing * 2,
				"How long the gate stays open after you stop playing\nDECAY is inactive when GUARD and SENS are off", compact);
			if (holdChanged)
				instrument.holdMs = holdPosition * 20;
			changed = changed || holdChanged;

			static CachedNumberText gapText;
			const int originalGapPosition = instrument.gapDb == 0 ? 0
				: 1 + (instrument.gapDb - static_cast<int>(NoiseGatePolicy::kMinimumGapDb)) / 5;
			int gapPosition = originalGapPosition;
			const bool gapChanged = GateSlider("##GateSens", &gapPosition, 0, 9, "SENS",
				instrument.gapDb ? gapText.Get(instrument.gapDb, "%d dB") : "Off",
				firstRowY + rowSpacing * 3, "How soft a note can be and still open the gate after silence", compact);
			if (gapChanged) {
				const int direction = gapPosition > originalGapPosition ? 1 : -1;
				for (int position = originalGapPosition; position != gapPosition; position += direction)
					instrument.gapDb = static_cast<int>(NoiseGatePolicy::StepGap(
						static_cast<unsigned>(instrument.gapDb), direction));
			}
			changed = changed || gapChanged;

			const float defaultsHeight = compact ? 14.0f : 22.0f;
			draw->AddRectFilled(point(337, headerLineY - 2), point(402, headerLineY - 2 + defaultsHeight),
				IM_COL32(165, 168, 168, 245), 4 * unit);
			text(337 + (65 - width("Defaults", 12)) * 0.5f, headerLineY + (compact ? 0.0f : 3.0f), 12,
				IM_COL32(25, 27, 27, 255), "Defaults");
			if (hit("##GateDefaults", 337, headerLineY - 2, 65, defaultsHeight)) {
				if (lpGateOnly)
					g_requestedOffsetDb[0].store(CalibrationPolicy::kDefaultFloorOffsetDb, std::memory_order_release);
				InstrumentPolicy::ResetGate(instrument);
				changed = true;
			}

			return changed;
		}

		std::size_t SwitchPosition(const InstrumentPolicy::Instrument& instrument, std::size_t instrumentPosition_, bool& selected) const {
			SectionHeader(136, "SWITCH POSITION");
			const float readoutY = 138.0f;
			const float sliderY = 157.0f;
			const bool piezo = instrument.piezo;
			instrumentPosition_ = InstrumentPolicy::ActivePosition(instrument, instrumentPosition_);
			const auto count = InstrumentPolicy::PositionCount(instrument.pickupSwitch);
			static InstrumentPolicy::SwitchType stateSwitch{};
			static std::size_t statePosition = static_cast<std::size_t>(-1);
			static char state[48]{};
			static float stateWidth = 0.0f;
			if (statePosition != instrumentPosition_ || stateSwitch != instrument.pickupSwitch) {
				const auto positionName = InstrumentPolicy::PositionName(instrument.pickupSwitch, instrumentPosition_);
				std::snprintf(state, sizeof(state), "%.*s, manual", static_cast<int>(positionName.size()), positionName.data());
				stateWidth = width(state, 13);
				stateSwitch = instrument.pickupSwitch;
				statePosition = instrumentPosition_;
			}
			text(402 - stateWidth, readoutY, 13, piezo ? disabledInk : white, state);
			int position = static_cast<int>(instrumentPosition_);
			ImGui::SetCursorScreenPos(point(14, sliderY));

			// The piezo slider shows its fixed position faded and ignores clicks.
			ImGui::BeginDisabled(piezo);
			selected = DottedSlider::Draw("##SwitchPosition", &position, 0,
				static_cast<int>(count - 1), "", DottedSlider::Style{ unit, piezo ? 0.35f : 1.0f }, 386 * unit) || selected;
			ImGui::EndDisabled();
			instrumentPosition_ = static_cast<std::size_t>(position);
			return instrumentPosition_;
		}

		float Result(const InstrumentPolicy::Instrument& instrument, std::size_t instrumentPosition_, bool current,
			bool& mismatch, float y) const {
			const auto profileTick = g_currentInstrumentTick.load(std::memory_order_acquire);
			const auto profileKnown = profileTick && GetTickCount() - profileTick < 1000
				? g_currentInstrumentKnown.load(std::memory_order_relaxed) : 0u;
			const auto pending = InstrumentPolicy::DecideApply(instrument.positions[instrumentPosition_],
				instrument.gateOffsetDb, (profileKnown & 1u) != 0, LoadFloat(g_currentInstrumentFloorBits),
				(profileKnown & 2u) != 0, LoadFloat(g_currentInstrumentGainBits));
			mismatch = (profileKnown & 8u) && pending.available && (pending.writeFloor || pending.writeGain);
			const auto& result = instrument.positions[instrumentPosition_];
			const auto tick = g_currentInstrumentTick.load(std::memory_order_acquire);
			const auto known = current && tick && GetTickCount() - tick < 1000
				? g_currentInstrumentKnown.load(std::memory_order_relaxed) : 0u;

			// The readout is formatted only when one of its inputs changes.
			struct Key {
				bool calibrated, hasSnr, mismatch, hasTrim, trimApplied;
				float trimDb;
				float levelDb, snrDb, noiseMedianDb, jitterDb, noiseP99Db;
				std::int64_t timestamp;
				int gateOffsetDb, hysteresisDb;
				std::uint32_t known, floorBits, gainBits, levelBits;
				float unit;
				bool operator==(const Key&) const = default;
			};
			struct Text {
				char level[64], gainLabel[16], gain[64], gate[64], extra[24], summary[256], floorLine[128], chip[64], trim[80];
				float chipWidth;
			};
			static Key cachedKey{};
			static Text cached{};
			static bool cachedValid = false;
			const Key key{ result.calibrated, result.hasSnr, mismatch, result.hasTrim,
				CurrentTrimApplied(), result.trimDb, result.levelDb, result.snrDb,
				result.noiseMedianDb, result.jitterDb, std::isfinite(result.noiseP99Db) ? result.noiseP99Db : 0.0f, result.timestamp, instrument.gateOffsetDb, instrument.hysteresisDb, known,
				std::bit_cast<std::uint32_t>(LoadFloat(g_currentInstrumentFloorBits)),
				std::bit_cast<std::uint32_t>(LoadFloat(g_currentInstrumentGainBits)),
				std::bit_cast<std::uint32_t>(LoadFloat(g_currentInstrumentLevelBits)), unit };
			if (!cachedValid || !(key == cachedKey)) {
				cachedKey = key;
				cachedValid = true;
				std::snprintf(cached.trim, sizeof(cached.trim), "Trim %.1f dB%s", result.trimDb,
					key.trimApplied ? "" : " (not applied)");
				if (result.calibrated)
					std::snprintf(cached.level, sizeof(cached.level), "%.1f dBFS", result.levelDb);
				else if (known & 4u)
					std::snprintf(cached.level, sizeof(cached.level), "%.1f dBFS (live)", LoadFloat(g_currentInstrumentLevelBits));
				else
					std::snprintf(cached.level, sizeof(cached.level), "-- dBFS");
				if (result.calibrated && result.hasSnr) std::snprintf(cached.gain, sizeof(cached.gain), "%.1f dB",
					NoiseGatePolicy::RangeDb(result.levelDb, InstrumentPolicy::PositionFloor(result, instrument.gateOffsetDb)));
				else if (!result.calibrated && (known & 2u))
					std::snprintf(cached.gain, sizeof(cached.gain), "%.1f dB (profile)", LoadFloat(g_currentInstrumentGainBits));
				else
					std::snprintf(cached.gain, sizeof(cached.gain), "-- dB");
				std::snprintf(cached.gainLabel, sizeof(cached.gainLabel), "%s",
					!result.calibrated && (known & 2u) ? "Gain" : "Range");
				if (result.calibrated) std::snprintf(cached.gate, sizeof(cached.gate), "%.1f dBFS",
					InstrumentPolicy::PositionFloor(result, instrument.gateOffsetDb));
				else if (known & 1u)
					std::snprintf(cached.gate, sizeof(cached.gate), "%.1f dBFS (profile)", LoadFloat(g_currentInstrumentFloorBits));
				else
					std::snprintf(cached.gate, sizeof(cached.gate), "-- dBFS");
				std::snprintf(cached.extra, sizeof(cached.extra), "[%+d]", instrument.gateOffsetDb);
				const bool showOffset = result.calibrated || !(known & 1u);
				std::snprintf(cached.summary, sizeof(cached.summary), "Level %s | %s %s",
					cached.level, cached.gainLabel, cached.gain);
				std::snprintf(cached.floorLine, sizeof(cached.floorLine), "Noise floor %s%s%s", cached.gate,
					showOffset ? " | " : "", showOffset ? cached.extra : "");
				std::snprintf(cached.chip, sizeof(cached.chip), "NOT CALIBRATED");
				if (result.calibrated) {
					const __time64_t timestamp = result.timestamp;
					tm local{};
					if (_localtime64_s(&local, &timestamp) == 0)
						std::strftime(cached.chip, sizeof(cached.chip), "CALIBRATED %Y-%m-%d %H:%M", &local);
					else
						std::snprintf(cached.chip, sizeof(cached.chip), "CALIBRATED");
				}
				cached.chipWidth = width(cached.chip, 10) + 16;
			}
			const bool showTrim = result.calibrated && result.hasTrim;
			constexpr float readoutSize = 17.0f;
			text(18, y - 6.0f, readoutSize, white, cached.summary);
			if (showTrim)
				text(18 + width(cached.summary, readoutSize) + 8, y - 4.0f, 10, dim, cached.trim);
			text(18, y + 11.0f, readoutSize, white, cached.floorLine);
			const float chipX = 402 - cached.chipWidth;
			draw->AddRectFilled(point(chipX, y), point(402, y + 18), result.calibrated && !mismatch ? green : amber, 4 * unit);
			text(chipX + 8, y + 3, 10, IM_COL32(20, 20, 20, 255), cached.chip);
			const float hintWidth = width("click to apply", 10);
			const float hintX = chipX - hintWidth - 8;
			const float readoutWidth = (std::max)(width(cached.summary, readoutSize),
				width(cached.floorLine, readoutSize));
			if (hintX >= 26 + readoutWidth)
				text(hintX, y + 4, 10, dim, "click to apply");
			return cached.chipWidth;
		}
	};
}

bool CalibrationMod::DrawInstrumentSelector(float unit, bool& selected) {
	const auto& io = ImGui::GetIO();
	const InstrumentPanelDrawing panel{ ImGui::GetWindowPos(), unit };
	bool changed = false;
	panel.text(12, 40, 18, InstrumentPanelDrawing::cyan, "<");
	if (panel.hit("##PreviousInstrument", 6, 35, 24, 28)) {
		selected = true;
		changed = CommitInstrumentRename() || changed;
		InstrumentPolicy::SelectPrevious(instruments_);
		instrumentPosition_ = 4;
		changed = true;
	}
	panel.text(310, 40, 18, InstrumentPanelDrawing::cyan, ">");
	if (panel.hit("##NextInstrument", 304, 35, 28, 28)) {
		selected = true;
		changed = CommitInstrumentRename() || changed;
		InstrumentPolicy::SelectNext(instruments_);
		instrumentPosition_ = 4;
		changed = true;
	}
	const bool deleteClicked = panel.hit("##DeleteInstrument", 342, 35, 40, 28);
	const bool deleteHovered = ImGui::IsItemHovered();
	panel.draw->AddRectFilled(panel.point(351, 38), panel.point(373, 60),
		deleteHovered ? IM_COL32(215, 218, 218, 255) : IM_COL32(193, 196, 196, 255), 3 * unit);
	panel.draw->AddLine(panel.point(358, 45), panel.point(366, 53), IM_COL32(32, 35, 36, 255), 1.5f * unit);
	panel.draw->AddLine(panel.point(366, 45), panel.point(358, 53), IM_COL32(32, 35, 36, 255), 1.5f * unit);
	if (deleteClicked) {
		selected = true;
		changed = CommitInstrumentRename() || changed;
		changed = InstrumentPolicy::DeleteSelected(instruments_) || changed;
		instrumentPosition_ = 4;
	}
	if (deleteHovered)
		ImGui::SetTooltip("Delete this instrument");
	if (instruments_.instruments.empty()) {
		return changed;
	}
	auto& instrument = instruments_.instruments[instruments_.selected];
	if (instrumentRenaming_) {
		ImGui::SetCursorScreenPos(panel.point(32, 36));
		ImGui::SetNextItemWidth(268 * unit);
		ImGui::SetWindowFontScale(0.9f * unit / io.FontGlobalScale);
		if (instrumentRenameFocus_) {
			ImGui::SetKeyboardFocusHere();
			instrumentRenameFocus_ = false;
		}
		const bool enterPressed = ImGui::InputText("##InstrumentName", instrumentName_.data(), instrumentName_.size(),
			ImGuiInputTextFlags_EnterReturnsTrue);
		const bool clickedAway = ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered();
		if (enterPressed || clickedAway)
			changed = CommitInstrumentRename() || changed;
		ImGui::SetWindowFontScale(unit / io.FontGlobalScale);
	}
	else {
		panel.draw->PushClipRect(panel.point(32, 35), panel.point(300, 64), true);
		panel.text(32, 40, 18, InstrumentPanelDrawing::white, instrument.name.c_str());
		panel.text(32.5f, 40, 18, InstrumentPanelDrawing::white, instrument.name.c_str());
		panel.draw->PopClipRect();
		if (panel.hit("##RenameInstrument", 30, 35, 270, 28)) {
			instrumentName_.fill(0);
			std::copy(instrument.name.begin(), instrument.name.end(), instrumentName_.begin());
			instrumentRenaming_ = true;
			instrumentRenameFocus_ = true;
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Click to rename");
	}
	return changed;
}

bool CalibrationMod::CommitInstrumentRename() {
	if (!instrumentRenaming_)
		return false;
	instrumentRenaming_ = false;
	instrumentRenameFocus_ = false;
	return InstrumentPolicy::RenameSelected(instruments_, instrumentName_.data());
}

void CalibrationMod::PublishGateParameters() {
	std::uint32_t packed = NoiseGatePolicy::kDefaultHysteresisDb | (NoiseGatePolicy::kDefaultHoldMs << 16);
	float sustainPosition = 35.0f;
	std::uint64_t selectedTrim = 0;
	std::uint64_t gateSignal = NoiseGatePolicy::kDefaultGapDb;
	if (instruments_.selected < instruments_.instruments.size()) {
		const auto& instrument = instruments_.instruments[instruments_.selected];
		const auto& result = instrument.positions[InstrumentPolicy::ActivePosition(instrument, instrumentPosition_)];
		sustainPosition = InstrumentPolicy::SustainHoldPosition(result);
		if (result.calibrated && result.hasTrim)
			selectedTrim = (1ull << 32) | std::bit_cast<std::uint32_t>(result.trimDb);
		packed = static_cast<std::uint32_t>(instrument.hysteresisDb)
			| (static_cast<std::uint32_t>(instrument.holdMs) << 16);
		gateSignal = static_cast<std::uint32_t>(instrument.gapDb);
		if (result.calibrated && std::isfinite(result.levelDb) && result.levelDb != 0.0f)
			gateSignal |= static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(result.levelDb)) << 32;
	}
	if (g_sustainHoldPosition.exchange(sustainPosition, std::memory_order_relaxed) != sustainPosition)
		LOG_INFO("(SUSTAIN HOLD) selected position threshold=" << sustainPosition << std::endl);
	if (g_selectedTrim.exchange(selectedTrim, std::memory_order_acq_rel) != selectedTrim) {
		PublishInputTrim(selectedTrim);
	}
	g_gateParameters.store(packed, std::memory_order_release);
	g_gateSignal.store(gateSignal, std::memory_order_release);
}

void CalibrationMod::QueueInstrumentApply() {
	const auto& instrument = instruments_.instruments[instruments_.selected];
	const auto position = InstrumentPolicy::ActivePosition(instrument, instrumentPosition_);
	const auto& result = instrument.positions[position];
	PublishInputTrim(result.calibrated && result.hasTrim
		? (1ull << 32) | std::bit_cast<std::uint32_t>(result.trimDb) : 0);
	const auto decision = InstrumentPolicy::DecideApply(instrument.positions[position],
		instrument.gateOffsetDb, false, 0.0f, false, 0.0f);
	if (!decision.available) {
		g_instrumentApply.store(0, std::memory_order_release);
		return;
	}
	const auto packed = static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(decision.floorDb))
		| (static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(decision.gain)) << 32);
	g_instrumentApply.store(packed, std::memory_order_release);
}

void CalibrationMod::DrawInstrumentPanel() {
	ApplyPickupDecision();
	PublishPickupConfig();
	const std::string& menu = CachedCurrentMenu();
	UpdateInstrumentCalibration(menu);
	if (!HooksEnabled() || menu != "MissionMenu") {
		g_instrumentFieldActive.store(false, std::memory_order_release);
		if (CommitInstrumentRename())
			MarkInstrumentsDirty();
		FlushInstruments(true);
		g_instrumentPanelTick.store(0, std::memory_order_release);
		return;
	}
	const auto& io = ImGui::GetIO();
	if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || io.FontGlobalScale <= 0.0f)
		return;
	FlushInstruments(false);
	const bool entering = !InstrumentPanelShown();
	g_instrumentPanelTick.store(GetTickCount(), std::memory_order_release);
	if (entering)
		LOG_INFO("(INSTRUMENT) Path/Input marker=MissionMenu" << std::endl);
	const bool readOnly = GameVersion::Current() != Framework::GameVersion::Build::September2022;
	const bool lpGateOnly = GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024;
	const bool showPlayerInputRows = GameVersion::Current() == Framework::GameVersion::Build::September2022;

	const float unit = (std::min)(io.DisplaySize.x / 1366.0f, io.DisplaySize.y / 768.0f);
	const ImVec2 origin((io.DisplaySize.x - 1366.0f * unit) * 0.5f + 896.0f * unit,
		(io.DisplaySize.y - 768.0f * unit) * 0.5f + 262.0f * unit);
	ImGui::SetNextWindowPos(origin);
	const float panelHeight = lpGateOnly ? kLearnAndPlayInstrumentPanelHeight : kInstrumentPanelHeight;
	const float emptyPanelHeight = showPlayerInputRows ? 134.0f : 112.0f;
	ImGui::SetNextWindowSize(ImVec2(414.0f * unit,
		(instruments_.instruments.empty() ? emptyPanelHeight : panelHeight) * unit));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * unit);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * unit);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(98.0f / 255, 101.0f / 255, 101.0f / 255, 215.0f / 255));
	ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(60.0f / 255, 190.0f / 255, 230.0f / 255, 1));
	constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse;
	ImGui::Begin("##InstrumentPanel", nullptr, flags);
	ImGui::SetWindowFontScale(unit / io.FontGlobalScale);
	const InstrumentPanelDrawing panel{ origin, unit };

	panel.draw->AddRectFilled(panel.point(0, 0), panel.point(414, 30), IM_COL32(60, 63, 64, 235));
	panel.text(12, 5, 18, InstrumentPanelDrawing::white, "INSTRUMENT");
	panel.text(150, 7, 16, InstrumentPanelDrawing::grey, "P1");
	// The signed-in name changes rarely; copy it a few times a second and never wait for the lock.
	static std::string profileName;
	static std::uint32_t profileNameTick = 0;
	if (!profileNameTick || GetTickCount() - profileNameTick >= 250) {
		std::unique_lock lock(g_instrumentProfileNameMutex, std::try_to_lock);
		if (lock.owns_lock()) {
			profileName = g_instrumentProfileName;
			profileNameTick = GetTickCount();
		}
	}
	panel.draw->PushClipRect(panel.point(174, 3), panel.point(290, 28), true);
	panel.text(174, 8, 14, InstrumentPanelDrawing::grey, profileName.c_str());
	panel.draw->PopClipRect();
	if (!profileName.empty()) {
		panel.hit("##SignedInProfile", 150, 3, 140, 25);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", profileName.c_str());
	}
	panel.text(298, 8, 14, InstrumentPanelDrawing::cyan, "+ Add instrument");
	const auto drawPlayerInputRows = [&](float top) {
		std::array<char, kInterfaceLineCapacity> playerOne{};
		std::array<char, kInterfaceLineCapacity> playerTwo{};
		CopyPlayerInputLine(0, playerOne.data(), playerOne.size());
		CopyPlayerInputLine(1, playerTwo.data(), playerTwo.size());
		panel.draw->PushClipRect(panel.point(12, top - 2), panel.point(402, top + 29), true);
		panel.text(12, top, 13, InstrumentPanelDrawing::grey, "P1");
		panel.text(32, top, 13, InstrumentPanelDrawing::white, playerOne.data());
		panel.text(12, top + 15, 13, InstrumentPanelDrawing::grey, "P2");
		panel.text(32, top + 15, 13, InstrumentPanelDrawing::white, playerTwo.data());
		panel.draw->PopClipRect();
	};
	bool changed = false;
	bool selected = false;
	ImGui::BeginDisabled((readOnly && !(lpGateOnly && instruments_.instruments.empty()))
		|| !instrumentFileWritable_ || instrumentCalibrationPending_);
	if (panel.hit("##AddInstrument", 294, 3, 116, 25)) {
		changed = CommitInstrumentRename();
		changed = InstrumentPolicy::AddInstrument(instruments_) || changed;
		instrumentPosition_ = 4;
	}
	ImGui::EndDisabled();
	ImGui::BeginDisabled(readOnly || !instrumentFileWritable_ || instrumentCalibrationPending_);
	if (instruments_.instruments.empty()) {
		g_selectedInstrumentAvailable.store(false, std::memory_order_release);
		if (showPlayerInputRows) {
			drawPlayerInputRows(38);
			panel.text(12, 79, 15, InstrumentPanelDrawing::grey, "Add an instrument to get started.");
			panel.text(12, 105, 12, InstrumentPanelDrawing::dim, instrumentFileStatus_.c_str());
		}
		else {
			panel.text(12, 46, 15, InstrumentPanelDrawing::grey, "Add an instrument to get started.");
			panel.text(12, 78, 12, InstrumentPanelDrawing::dim, instrumentFileStatus_.c_str());
		}
		ImGui::EndDisabled();
		if (changed)
			MarkInstrumentsDirty();
		ImGui::End();
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(3);
		return;
	}

	changed = DrawInstrumentSelector(unit, selected) || changed;
	if (instruments_.instruments.empty()) {
		g_selectedInstrumentAvailable.store(false, std::memory_order_release);
		ImGui::EndDisabled();
		if (changed)
			MarkInstrumentsDirty();
		ImGui::End();
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(3);
		return;
	}
	auto& instrument = instruments_.instruments[instruments_.selected];
	instrumentPosition_ = InstrumentPolicy::ActivePosition(instrument, instrumentPosition_);
	if (showPlayerInputRows) {
		drawPlayerInputRows(62);
	}
	else {
		std::array<char, kInterfaceLineCapacity> interfaceLine{};
		CopyPlayerInputLine(0, interfaceLine.data(), interfaceLine.size());
		panel.draw->PushClipRect(panel.point(32, 64), panel.point(402, 83), true);
		panel.text(32, 65, 15, InstrumentPanelDrawing::white, interfaceLine.data());
		panel.draw->PopClipRect();
	}
	const auto currentTick = g_currentInstrumentTick.load(std::memory_order_acquire);
	if (!instrumentDefaultInitialized_ && instruments_.selected == 0 && currentTick
		&& GetTickCount() - currentTick < 1000
		&& (g_currentInstrumentKnown.load(std::memory_order_relaxed) & 8u)) {
		instrumentDefaultInitialized_ = true;
		const bool untouched = instrument.name == "Instrument 1"
			&& std::none_of(instrument.positions.begin(), instrument.positions.end(),
				[](const auto& position) { return position.calibrated; });
		if (untouched) {
			instrument.type = g_currentInstrumentBass.load(std::memory_order_relaxed)
				? InstrumentPolicy::InstrumentType::Bass : InstrumentPolicy::InstrumentType::Guitar;
			instrument.strings = instrument.type == InstrumentPolicy::InstrumentType::Bass ? 4 : 6;
			instrument.gateOffsetDb = FloorOffset(0);
			changed = true;
		}
	}
	ImGui::EndDisabled();
	ImGui::BeginDisabled((readOnly && !lpGateOnly) || !instrumentFileWritable_ || instrumentCalibrationPending_);
	changed = panel.Settings(instrument, lpGateOnly) || changed;
	ImGui::EndDisabled();
	ImGui::BeginDisabled(readOnly || !instrumentFileWritable_ || instrumentCalibrationPending_);
	if (lpGateOnly) {
		panel.text(14, 200, 13, InstrumentPanelDrawing::grey, "Calibrate to apply the threshold.");
		panel.text(14, 218, 13, InstrumentPanelDrawing::grey, "GUARD and DECAY apply in songs.");
		panel.text(14, 236, 13, InstrumentPanelDrawing::dim, "Recalibrate after enabling or changing input or profile.");
	}
	else {
		instrumentPosition_ = panel.SwitchPosition(instrument, instrumentPosition_, selected);
		const auto pickupView = pickupWorker_.Progress();
		const bool canTurnOn = pickupView.running && pickupView.progress.autoAvailable;
		const bool autoOn = g_pickupAuto.load(std::memory_order_relaxed);
		panel.draw->PushClipRect(panel.point(14, 180), panel.point(290, 206), true);
		panel.text(14, 186, 13, InstrumentPanelDrawing::grey, PickupChipStatus(pickupView, instrument).c_str());
		panel.draw->PopClipRect();
		panel.AutoPickupButton("##PanelPickupAuto", 296, 182, 106, 22, autoOn, canTurnOn);

		bool mismatch = false;
		constexpr float chipY = 214.0f;
		const float chipWidth = panel.Result(instrument, instrumentPosition_, instruments_.selected == 0, mismatch, chipY);
		const float chipX = 402.0f - chipWidth;
		ImGui::EndDisabled();
		ImGui::BeginDisabled(readOnly || !instrumentFileWritable_);
		if (panel.hit("##Recalibrate", chipX, chipY, chipWidth, 18))
			selected = true;
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("%s%s", mismatch ? "Game calibration differs from this position. Click to apply saved values.\n" : "",
				"Apply saved calibration. Use the game's tuner and ENTER to recalibrate this position.");
	}
	ImGui::EndDisabled();
	ImGui::BeginDisabled((readOnly && !lpGateOnly) || !instrumentFileWritable_ || instrumentCalibrationPending_);
	changed = panel.NoiseGateSettings(instrument, lpGateOnly) || changed;
	ImGui::EndDisabled();
	PublishGateParameters();
	if (selected && !readOnly)
		QueueInstrumentApply();
	if (g_instrumentCalibrationStage.load(std::memory_order_acquire) == InstrumentCalibrationStage::Idle) {
		g_instrumentCalibrationOffset.store(instrument.gateOffsetDb, std::memory_order_relaxed);
		g_selectedInstrumentAvailable.store(!readOnly && instrumentFileWritable_, std::memory_order_release);
	}
	if (changed) {
		MarkInstrumentsDirty();
		if (!instrumentCalibrationPending_)
			instrumentCalibrationStatus_.clear();
	}
	const bool compact = !lpGateOnly;
	const float footerLineY = compact ? 380.0f : 460.0f;
	panel.line(footerLineY);
	panel.text(12, footerLineY + (compact ? 2.0f : 8.0f), 12, InstrumentPanelDrawing::grey, instrumentRenaming_ ? "Typing a name   Enter or click away saves"
		: !instrumentFileStatus_.empty() ? instrumentFileStatus_.c_str()
		: instrumentCalibrationStatus_.empty() ? "Mouse only   Click sliders to change" : instrumentCalibrationStatus_.c_str());
	if (!instrumentFileStatus_.empty()) {
		panel.hit("##FileStatus", 10, footerLineY + (compact ? 2.0f : 4.0f), 394, compact ? 14.0f : 22.0f);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", instrumentFileStatus_.c_str());
	}
	g_instrumentFieldActive.store(ImGui::IsAnyItemActive(), std::memory_order_release);
	ImGui::End();
	ImGui::PopStyleColor(2);
	ImGui::PopStyleVar(3);
}

void CalibrationMod::UpdateInstrumentCalibration(const std::string& menu) {
	using Stage = InstrumentPolicy::CalibrationStage;
	auto stage = g_instrumentCalibrationStage.load(std::memory_order_acquire);
	if (stage == Stage::Idle) {
		if (instrumentCalibrationPending_) {
			instrumentCalibrationPending_ = false;
			instrumentCalibrationStatus_ = "Calibration cancelled; previous result kept";
		}
		return;
	}
	if (!instrumentCalibrationPending_) {
		instrumentCalibrationIndex_ = instruments_.selected;
		instrumentCalibrationPosition_ = instrumentPosition_;
		instrumentCalibrationPending_ = true;
	}
	if (!instrumentCalibrationPending_ || stage == Stage::Publishing)
		return;

	const bool calibrationMenu = Contains(menu, GameState::calibrationMenus) || menu == "FECalibrationMeter";
	if (stage == Stage::Ready) {
		auto result = g_instrumentCalibrationResult;
		result.timestamp = static_cast<std::int64_t>(std::time(nullptr));
		g_instrumentCalibrationStage.store(Stage::Captured, std::memory_order_release);
		if (InstrumentPolicy::StoreCalibration(instruments_, instrumentCalibrationIndex_,
			instrumentCalibrationPosition_, result)) {
			SaveInstruments();
			if (instrumentFileStatus_.empty()) {
				const auto& instrument = instruments_.instruments[instrumentCalibrationIndex_];
				resultInstrumentName_ = instrument.name;
				resultInstrumentPosition_ = InstrumentPolicy::PositionName(instrument.pickupSwitch,
					instrumentCalibrationPosition_);
				resultInstrumentTick_ = g_resultTick.load(std::memory_order_acquire);
			}
			PublishGateParameters();
			instrumentCalibrationStatus_ = instrumentFileStatus_.empty() ? "Calibration saved" : "Calibration measured; file save failed";
			LOG_INFO("(INSTRUMENT) calibration captured instrument=" << instrumentCalibrationIndex_
				<< " position=" << instrumentCalibrationPosition_ << " floor=" << result.savedFloorDb
				<< " offset=" << g_instrumentCalibrationOffset.load(std::memory_order_relaxed)
				<< " timestamp=" << result.timestamp << std::endl);
		}
		return;
	}
	const bool leftCalibration = !menu.empty() && !calibrationMenu && !HasRecentCalibrationPublication();
	if ((stage == Stage::Measuring || stage == Stage::Captured) && leftCalibration) {
		const bool captured = stage == Stage::Captured;
		if (g_instrumentCalibrationStage.compare_exchange_strong(stage, Stage::Idle,
			std::memory_order_acq_rel)) {
			instrumentCalibrationPending_ = false;
			if (!captured)
				instrumentCalibrationStatus_ = "Calibration cancelled; previous result kept";
			LOG_INFO("(INSTRUMENT) calibration " << (captured ? "finished" : "cancelled; previous result kept")
				<< std::endl);
		}
	}
}

void CalibrationMod::LoadInstruments() {
	instrumentFile_ = PathNextToGame(L"RSMods.instruments.ini");
	const DWORD attributes = GetFileAttributesW(instrumentFile_.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
		return;

	std::ifstream input(instrumentFile_, std::ios::binary | std::ios::ate);
	const auto size = input ? input.tellg() : std::streampos(-1);
	if (size < 0 || size > 1024 * 1024) {
		instrumentFileWritable_ = false;
		instrumentFileStatus_ = "Instrument file unreadable; original kept";
		LOG_WARNING("(INSTRUMENT) file unreadable or too large; writes disabled" << std::endl);
		return;
	}
	std::string text(static_cast<std::size_t>(size), '\0');
	input.seekg(0);
	if (!input.read(text.data(), static_cast<std::streamsize>(text.size()))
		|| !InstrumentPolicy::Parse(text, instruments_)) {
		instrumentFileWritable_ = false;
		instrumentFileStatus_ = "Invalid instrument file; original kept";
		LOG_WARNING("(INSTRUMENT) invalid schema or profile data; writes disabled" << std::endl);
		return;
	}
	instrumentDefaultInitialized_ = true;
	LOG_INFO("(INSTRUMENT) loaded profiles=" << instruments_.instruments.size()
		<< " selected=" << instruments_.selected << std::endl);
}

// Guitar pickup training, 2022 only.
void CalibrationMod::LoadPickupTraining() {
	pickupTraining_ = {};
	pickupTrainingWritable_ = true;
	pickupTrainingFile_ = PathNextToGame(L"RSMods.pickup-training.ini");
	if (GameVersion::Current() != Framework::GameVersion::Build::September2022) {
		pickupTrainingWritable_ = false;
		LOG_INFO("(PICKUP) training skipped: pickup switching runs on the 2022 game only" << std::endl);
		return;
	}

	const DWORD attributes = GetFileAttributesW(pickupTrainingFile_.c_str());
	const bool exists = attributes != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND;
	if (exists) {
		std::ifstream input(pickupTrainingFile_, std::ios::binary | std::ios::ate);
		const auto size = input ? input.tellg() : std::streampos(-1);
		const bool sized = size >= 0 && static_cast<std::size_t>(size) <= PickupTrainingFile::kMaximumFileBytes;
		std::string text(sized ? static_cast<std::size_t>(size) : 0, '\0');
		input.seekg(0);
		const bool read = sized && input.read(text.data(), static_cast<std::streamsize>(text.size()));
		if (!read || !PickupTrainingFile::Parse(text, pickupTraining_)) {
			pickupTrainingWritable_ = false;
			LOG_WARNING("(PICKUP) training file unreadable, too large or of another version; kept as it is" << std::endl);
		}
	}

	LOG_INFO("(PICKUP) training instruments=" << pickupTraining_.instruments.size()
		<< " writable=" << pickupTrainingWritable_ << std::endl);
}

// Instruments that came without an id get one above every id the training file uses, and are saved so the two
// files stay consistent.
void CalibrationMod::AssignInstrumentIds() {
	const auto before = instruments_.nextId;
	InstrumentPolicy::AssignIds(instruments_, PickupTrainingFile::FirstFreeId(pickupTraining_));
	if (instruments_.nextId != before && instrumentDefaultInitialized_)
		MarkInstrumentsDirty();
}

// The worker owns the training while it runs; each start reads the file again, so a stop loses nothing it saved.
void CalibrationMod::StartPickupWorker() {
	if (pickupWorker_.Running() || GameVersion::Current() != Framework::GameVersion::Build::September2022)
		return;

	if (!g_inputTrimInstalled.load(std::memory_order_acquire)) {
		LOG_WARNING("(PICKUP) worker not started: the capture tap is not installed" << std::endl);
		return;
	}

	LoadPickupTraining();
	pickupWorker_.Start(std::move(pickupTraining_), pickupTrainingFile_, pickupTrainingWritable_,
		g_pickupCapture, g_pickupCaptureWanted);
	pickupTraining_ = {};
}

// HOOK (ghost song, G0/G1): the calibration action that starts the ghost song by call arms the training here first,
// then starts the song. The worker then labels the ghost chart's notes from its cell table, saves the rows per
// instrument and physical position, and records each note and one noise clip per position. Nothing calls it until
// the start-by-call route is proven.
void CalibrationMod::BeginGhostTraining() {
	pickupWorker_.ArmGhostTraining();
}

// MainThread: player one's song player and chart while a song plays, 0 in the menus and the pre-song tuner.
void CalibrationMod::PublishPickupSong() {
	if (!pickupWorker_.Running())
		return;

	const bool playing = g_gateInSong.load(std::memory_order_acquire) && !GameState::Menus::IsInPreSongTuner();
	const auto player = playing ? SongSession::GetCurrentPlayerPointer(0) : 0;
	const auto chart = player ? SongSession::GetChart(0) : 0;
	pickupWorker_.PublishSong(static_cast<std::uint32_t>(player), static_cast<std::uint32_t>(chart));
}

// MainThread: the Auto button saves the setting like the settings window does.
void CalibrationMod::ApplyPickupAutoRequest() {
	const std::uint32_t request = g_pickupAutoRequest.exchange(0, std::memory_order_acq_rel);
	if (!request)
		return;

	const auto view = pickupWorker_.Progress();
	const bool canTurnOn = view.running && view.progress.autoAvailable;
	if (request == 2 && !canTurnOn) {
		g_pickupAuto.store(false, std::memory_order_release);
		LOG_INFO("(PICKUP) Auto refused: not yet unlocked" << std::endl);
		return;
	}

	const bool on = request == 2;
	SettingEdits::Apply({ kPickupAuto, kSettingsSection, kPickupAuto, on ? "on" : "off", "Automatic Pickup Switching" });
	g_pickupAuto.store(on, std::memory_order_release);
	LOG_INFO("(PICKUP) Auto " << (on ? "on" : "off") << " from the pickup UI" << std::endl);
}

// Formats the status only when what it shows changed.
const std::string& CalibrationMod::PickupChipStatus(const PickupWorker::ProgressView& view,
	const InstrumentPolicy::Instrument& instrument) {
	const auto& progress = view.progress;
	std::uint64_t key = (view.running ? 1u : 0u) | (progress.trained ? 2u : 0u) | (progress.autoAvailable ? 4u : 0u)
		| (static_cast<std::uint64_t>(instrument.pickupSwitch == InstrumentPolicy::SwitchType::ThreeWay) << 3)
		| (static_cast<std::uint64_t>(instrument.piezo || instrument.type != InstrumentPolicy::InstrumentType::Guitar) << 4);
	for (std::size_t slot = 0; slot < progress.slots; ++slot)
		key = key * 1000003u + progress.slot[slot].songs * 7u + (progress.slot[slot].ready ? 1u : 0u)
			+ static_cast<std::uint64_t>(progress.slot[slot].weight > 0.0f) * 3u;
	if (key == pickupChipKey_)
		return pickupChipStatus_;

	pickupChipKey_ = key;
	const bool guitarPickups = !instrument.piezo && instrument.type == InstrumentPolicy::InstrumentType::Guitar;
	if (!view.running)
		pickupChipStatus_ = "Unavailable: the input capture is not hooked";
	else if (!guitarPickups)
		pickupChipStatus_ = "Guitar pickups only";
	else
		pickupChipStatus_ = PickupSession::StatusLine(progress, instrument.pickupSwitch);
	return pickupChipStatus_;
}

// Render thread. Shows in the bottom-right corner above Rocksmith's bottom button row when the F9 menu is active,
// in a song's pause menu, or when toggled via its key during a song. Never shows on MissionMenu where the
// instrument panel integrates the same Auto status and button directly.
void CalibrationMod::DrawPickupChip() {
	const std::string& menu = CachedCurrentMenu();
	const bool onMissionMenu = menu == "MissionMenu";
	const bool pausedInSong = Contains(menu, kSongPauseMenus);
	const bool inSong = g_gateInSong.load(std::memory_order_acquire);
	const bool toggledInSong = g_pickupChipOpen.load(std::memory_order_relaxed) && (inSong || pausedInSong);
	const bool shown = !onMissionMenu && (Menu::menuEnabled || pausedInSong || toggledInSong);
	const bool available = HooksEnabled() && GameVersion::Current() == Framework::GameVersion::Build::September2022
		&& instruments_.selected < instruments_.instruments.size();
	const auto& io = ImGui::GetIO();
	const bool drawable = io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f && io.FontGlobalScale > 0.0f;
	if (!shown || !available || !drawable) {
		g_pickupChipTick.store(0, std::memory_order_release);
		return;
	}

	const float unit = (std::min)(io.DisplaySize.x / 1366.0f, io.DisplaySize.y / 768.0f);
	const float chipWidth = kPickupChipWidth * unit;
	const float chipHeight = kPickupChipHeight * unit;
	const ImVec2 origin(
		io.DisplaySize.x - chipWidth - kPickupChipMarginX * unit,
		io.DisplaySize.y - chipHeight - kPickupChipBottomOffset * unit);
	g_pickupChipRect[0].store(static_cast<std::int32_t>(origin.x));
	g_pickupChipRect[1].store(static_cast<std::int32_t>(origin.y));
	g_pickupChipRect[2].store(static_cast<std::int32_t>(origin.x + chipWidth));
	g_pickupChipRect[3].store(static_cast<std::int32_t>(origin.y + chipHeight));
	g_pickupChipTick.store(GetTickCount(), std::memory_order_release);

	ImGui::SetNextWindowPos(origin);
	ImGui::SetNextWindowSize(ImVec2(chipWidth, chipHeight));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * unit);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * unit);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(98.0f / 255, 101.0f / 255, 101.0f / 255, 215.0f / 255));
	ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(60.0f / 255, 190.0f / 255, 230.0f / 255, 1));
	constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse;
	ImGui::Begin("##PickupChip", nullptr, flags);
	ImGui::SetWindowFontScale(unit / io.FontGlobalScale);
	const InstrumentPanelDrawing chip{ origin, unit };

	const auto& instrument = instruments_.instruments[instruments_.selected];
	const auto view = pickupWorker_.Progress();
	const bool autoOn = g_pickupAuto.load(std::memory_order_relaxed);
	const bool canTurnOn = view.running && view.progress.autoAvailable;
	const std::string_view position = InstrumentPolicy::PositionName(instrument.pickupSwitch,
		InstrumentPolicy::ActivePosition(instrument, instrumentPosition_));
	chip.text(12, 6, 16, InstrumentPanelDrawing::white, "PICKUP");
	chip.draw->AddText(chip.font, 16.0f * unit, chip.point(84, 6), InstrumentPanelDrawing::cyan,
		position.data(), position.data() + position.size());
	if (pickupAutoChosen_)
		chip.text(200, 8, 13, InstrumentPanelDrawing::grey, "by Auto");
	chip.text(12, 32, 13, InstrumentPanelDrawing::grey, PickupChipStatus(view, instrument).c_str());
	chip.AutoPickupButton("##PickupAuto", 296, 6, 106, 22, autoOn, canTurnOn);

	ImGui::End();
	ImGui::PopStyleColor(2);
	ImGui::PopStyleVar(3);
}

// Render thread, every frame: packs the selected instrument for the worker. No allocation, logging or locks.
void CalibrationMod::PublishPickupConfig() noexcept {
	PickupSession::Config config{};
	if (instruments_.selected < instruments_.instruments.size()) {
		const auto& instrument = instruments_.instruments[instruments_.selected];
		const std::size_t position = InstrumentPolicy::ActivePosition(instrument, instrumentPosition_);
		const bool moved = position != pickupPublishedPosition_ || instrument.id != pickupPublishedInstrument_;
		if (moved)
			pickupAutoChosen_ = false;
		pickupPublishedPosition_ = position;
		pickupPublishedInstrument_ = instrument.id;
		if (!pickupAutoChosen_)
			pickupManualPosition_ = position;

		const auto view = pickupWorker_.Progress();
		const bool canTurnOn = view.running && view.progress.autoAvailable;
		config.instrument = instrument.id;
		config.pickupSwitch = instrument.pickupSwitch;
		config.slot = static_cast<std::uint8_t>(position);
		config.autoChosen = pickupAutoChosen_;
		config.autoOn = g_pickupAuto.load(std::memory_order_relaxed) && canTurnOn;
		config.eligible = instrument.type == InstrumentPolicy::InstrumentType::Guitar && !instrument.piezo
			&& instrument.id != 0;
	}

	pickupWorker_.Publish(config);
	const std::uint32_t saves = pickupWorker_.TrainingSaves();
	if (saves != pickupTrainingSaves_ && instrumentFileWritable_)
		instrumentsDirty_ = true;
	pickupTrainingSaves_ = saves;
}

// Render thread: one atomic load a frame. Auto's switch applies only in a song and only to the instrument it was
// decided for, and never writes the game profile (QueueInstrumentApply is the player's own choice). When the song
// ends, the position goes back to the player's last choice, so a calibration after it is never labelled by Auto.
void CalibrationMod::ApplyPickupDecision() {
	const auto decision = pickupWorker_.TakeDecision();
	const bool inSong = g_gateInSong.load(std::memory_order_acquire);
	if (!inSong && pickupAutoChosen_) {
		instrumentPosition_ = pickupManualPosition_;
		pickupPublishedPosition_ = pickupManualPosition_;
		pickupAutoChosen_ = false;
		PublishGateParameters();
		return;
	}

	if (!decision || !inSong || instruments_.selected >= instruments_.instruments.size())
		return;

	const auto& instrument = instruments_.instruments[instruments_.selected];
	const bool sameInstrument = instrument.id == decision->instrument;
	const bool onSwitch = decision->slot < InstrumentPolicy::PositionCount(instrument.pickupSwitch);
	if (!sameInstrument || !onSwitch)
		return;

	instrumentPosition_ = decision->slot;
	pickupPublishedPosition_ = decision->slot;
	pickupAutoChosen_ = true;
	PublishGateParameters();
}

// A burst of clicks writes the file once, half a second after the last change.
void CalibrationMod::MarkInstrumentsDirty() {
	PublishGateParameters();
	instrumentsDirty_ = true;
	instrumentsDirtyTick_ = GetTickCount();
}

void CalibrationMod::FlushInstruments(bool now) {
	if (instrumentsDirty_ && (now || GetTickCount() - instrumentsDirtyTick_ >= 500))
		SaveInstruments();
}

void CalibrationMod::SaveInstruments() {
	instrumentsDirty_ = false;
	if (!instrumentFileWritable_)
		return;
	const std::string text = InstrumentPolicy::Serialize(instruments_);
	const auto temporary = std::filesystem::path(instrumentFile_.wstring() + L".tmp");
	HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	DWORD error = ERROR_SUCCESS;
	if (file == INVALID_HANDLE_VALUE)
		error = GetLastError();
	else {
		DWORD written = 0;
		if (!WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr))
			error = GetLastError();
		else if (written != text.size())
			error = ERROR_WRITE_FAULT;
		else if (!FlushFileBuffers(file))
			error = GetLastError();
		if (!CloseHandle(file) && error == ERROR_SUCCESS)
			error = GetLastError();
		if (error == ERROR_SUCCESS && !MoveFileExW(temporary.c_str(), instrumentFile_.c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			error = GetLastError();
		if (error != ERROR_SUCCESS)
			DeleteFileW(temporary.c_str());
	}
	if (error != ERROR_SUCCESS) {
		instrumentFileStatus_ = "Instrument save failed (" + std::to_string(error) + ")";
		LOG_WARNING("(INSTRUMENT) save failed error=" << error << "; previous file kept" << std::endl);
		return;
	}
	instrumentFileStatus_.clear();
	LOG_INFO("(INSTRUMENT) saved profiles=" << instruments_.instruments.size()
		<< " selected=" << instruments_.selected << std::endl);
}
