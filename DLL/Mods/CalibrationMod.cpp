#include "../stdafx.h"
#include "CalibrationMod.hpp"

#include "../CalibrationPolicy.hpp"
#include "../LnpSites.hpp"
#include "../DottedSlider.hpp"
#include "../Framework/InstructionPatch.hpp"
#include "../LnpSites.hpp"
#include "../SettingEdits.hpp"
#include "../VersioningStruct.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <cmath>
#include <iomanip>
#include <intrin.h>
#include <memory>
#include <sstream>
#include <endpointvolume.h>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "CalibrationModEnabled";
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
	std::uintptr_t kPromptTimerReturn = 0x005ED815;
	std::uintptr_t kRampGainReturn = 0x005ED669;
	constexpr std::size_t kFloorSampleCapacity = 512;
	constexpr std::uint32_t kPlayerCount = 2;
	constexpr std::uint32_t kProgressStride = 0x18;
	constexpr std::uint32_t kGainStride = 4;

	enum class OverlayStage : std::uint32_t {
		Inactive,
		InputGain,
		MuteStrings,
		Validation,
		Complete,
	};
	enum class CaptureMode : std::uint32_t { Unknown, Wasapi, Asio };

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

	std::atomic<std::uint32_t> g_enabled{ 0 };
	std::atomic<std::uint32_t> g_manualGain{ 1 };
	std::atomic<std::uint32_t> g_advertisedGainBits{ std::bit_cast<std::uint32_t>(1.0f) };
	std::atomic<std::uint32_t> g_advertisedGainKnown{};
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
	// The last mute reading was above the floor ceiling.
	std::atomic<std::uint32_t> g_muteNotQuiet{};
	// Neutral grey of the game's own calibration panels.
	constexpr int kPlateRed = 98;
	constexpr int kPlateGreen = 101;
	constexpr int kPlateBlue = 101;
	constexpr int kPlateAlpha = 199;
	std::atomic<std::uint32_t> g_resultGainBits{};
	std::atomic<std::uint32_t> g_resultBaseBits{};
	std::atomic<std::uint32_t> g_resultJitterBits{};
	std::atomic<std::uint32_t> g_resultFloorBits{};
	std::atomic<int> g_resultOffset{};
	std::atomic<std::uint32_t> g_resultFloorSaved{};
	std::atomic<std::uint32_t> g_overlayPlayer{};
	std::atomic<std::uint32_t> g_floorReady{};
	std::atomic<std::uint32_t> g_levelBits{ std::bit_cast<std::uint32_t>(-96.0f) };
	std::atomic<std::uint32_t> g_gainBits{ std::bit_cast<std::uint32_t>(CalibrationPolicy::kMinimumGain) };
	std::atomic<std::uint32_t> g_floorBits{ std::bit_cast<std::uint32_t>(-96.0f) };
	std::atomic<std::uint32_t> g_jitterBits{};
	std::atomic<std::uint32_t> g_progressBits{};
	std::atomic<std::uint32_t> g_peakBits{ std::bit_cast<std::uint32_t>(-96.0f) };
	std::atomic<std::uint32_t> g_peakReady{};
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
		std::size_t count = 0;
		std::size_t write = 0;
		std::uint32_t generation = 0;
		std::uint32_t lastTick = 0;
		std::uint32_t startTick = 0;
		float base = 0.0f;
		float jitter = 0.0f;
		bool ready = false;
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
		std::atomic<std::uint32_t> floorReady{};
		std::atomic<std::uint32_t> notQuiet{};
	};
	std::array<PlayerOverlay, 2> g_overlay{};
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
	};
	std::array<MuteStepState, 2> g_muteSteps{};
	std::atomic<std::uint32_t> g_floorJitterBits{};
	std::atomic<std::uint32_t> g_floorApplyPending{};
	void ApplyFloorToGame();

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

	bool HooksEnabled() noexcept {
		return g_enabled.load(std::memory_order_relaxed) != 0;
	}

	bool IsManualGain() noexcept {
		return g_manualGain.load(std::memory_order_relaxed) != 0;
	}

	bool IsManualAsio() noexcept {
		return IsManualGain()
			&& g_captureMode.load(std::memory_order_relaxed) == static_cast<std::uint32_t>(CaptureMode::Asio);
	}

	void Publish(OverlayStage stage, LevelStatus status, std::uint32_t player,
		float levelDb, float gain, float jitterDb, float progress,
		float peakDb = -96.0f, bool peakReady = false) noexcept {
		StoreFloat(g_levelBits, levelDb);
		StoreFloat(g_gainBits, gain);
		StoreFloat(g_jitterBits, jitterDb);
		StoreFloat(g_progressBits, progress);
		StoreFloat(g_peakBits, peakDb);
		g_peakReady.store(peakReady ? 1u : 0u, std::memory_order_relaxed);
		g_overlayPlayer.store(player, std::memory_order_relaxed);
		const std::uint32_t manual = IsManualGain() ? 1u : 0u;
		const std::uint32_t floorReady = g_floorReady.load(std::memory_order_relaxed) ? 1u : 0u;
		g_state.store(static_cast<std::uint32_t>(stage)
			| (static_cast<std::uint32_t>(status) << 8) | (manual << 16) | (floorReady << 17),
			std::memory_order_release);
		if (player < kPlayerCount) {
			auto& slot = g_overlay[player];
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
		reading.clipCount = g_rmsSamples[player].clipping.load(std::memory_order_acquire);
		reading.clipping = reading.clipCount != g_players[player].lastClipCount;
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

	void ResetFloorSamples() noexcept {
		g_runCompleted.store(0, std::memory_order_relaxed);
		g_floorReady.store(0, std::memory_order_relaxed);
		StoreFloat(g_floorBits, -96.0f);
		StoreFloat(g_jitterBits, 0.0f);
		StoreFloat(g_floorJitterBits, 0.0f);
		for (auto& floor : g_floors) {
			floor.count = 0;
			floor.write = 0;
			floor.ready = false;
		}
		for (auto& slot : g_overlay) {
			slot.floorReady.store(0, std::memory_order_relaxed);
			StoreFloat(slot.floorBits, -96.0f);
			StoreFloat(slot.floorJitterBits, 0.0f);
			StoreFloat(slot.jitterBits, 0.0f);
			slot.notQuiet.store(0, std::memory_order_relaxed);
		}
	}

	void BeginFirstPass(std::uint32_t player, std::uint32_t now) noexcept {
		if (CurrentStage() != OverlayStage::InputGain || now - g_lastGainTick > 1000) {
			ResetFloorSamples();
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
			state.firstPassProgress = CalibrationPolicy::ResetHold();
			StoreFloat(g_peakBits, state.firstPassProgress.detectorPeakDb);
			g_peakReady.store(0, std::memory_order_release);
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
		if (now - floor.lastTick > 1000) {
			floor.count = 0;
			floor.write = 0;
			floor.startTick = now;
		}
		floor.lastTick = now;
		const float levelDb = 20.0f * std::log10(rms);
		// A sounding string restarts the window, so the floor is measured only once the strings are quiet.
		g_muteNotQuiet.store(levelDb > CalibrationPolicy::kMuteCeilingDb ? 1u : 0u, std::memory_order_relaxed);
		g_overlay[player].notQuiet.store(levelDb > CalibrationPolicy::kMuteCeilingDb ? 1u : 0u,
			std::memory_order_relaxed);
		if (levelDb > CalibrationPolicy::kMuteCeilingDb) {
			floor.count = 0;
			floor.write = 0;
			floor.startTick = now;
			return;
		}
		// Strings still ring as the mute step begins; those readings would inflate the jitter term.
		if (now - floor.startTick < CalibrationPolicy::kMuteSettleMilliseconds)
			return;
		floor.samples[floor.write] = levelDb;
		floor.write = (floor.write + 1) % floor.samples.size();
		floor.count = (std::min)(floor.count + 1, floor.samples.size());
		const auto measurement = CalibrationPolicy::MeasureFloor(floor.samples, floor.count);
		floor.base = measurement.medianDb;
		floor.jitter = measurement.jitterDb;
		floor.ready = true;
		StoreFloat(g_floorBits, floor.base);
		StoreFloat(g_floorJitterBits, floor.jitter);
		g_floorReady.store(1, std::memory_order_release);
		auto& slot = g_overlay[player];
		StoreFloat(slot.floorBits, floor.base);
		StoreFloat(slot.floorJitterBits, floor.jitter);
		slot.floorReady.store(1, std::memory_order_release);
	}

	// The mute step may end once the floor has its quiet window; ticks while the step runs.
	bool MuteStepMayFinish(std::uint32_t player) noexcept {
		if (player >= kPlayerCount)
			return true;
		const auto now = GetTickCount();
		auto& step = g_muteSteps[player];
		if (now - step.lastTick > 500)
			step.startTick = now;
		step.lastTick = now;
		const auto& floor = g_floors[player];
		const unsigned quiet = floor.ready && now - floor.lastTick < 500 ? floor.lastTick - floor.startTick : 0;
		return CalibrationPolicy::MuteStepMayFinish(quiet, now - step.startTick);
	}

	void SampleMultiplayerFloor(std::uint32_t player) noexcept {
		SamplePlayerFloor(player);
	}

	__declspec(naked) void MultiplayerMuteP1() {
		__asm {
			pushfd
			pushad
			xor ecx, ecx
			call SamplePlayerFloor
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
			call SamplePlayerFloor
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


	void __fastcall BeginInputCall(std::uintptr_t meter, std::uint32_t player, float gain) noexcept {
		if (HooksEnabled() && player < kPlayerCount) {
			if (IsManualGain()) {
				// ASIO input treats 1.0 as unity by design; use it when the endpoint gave no reading.
				gain = g_advertisedGainKnown.load(std::memory_order_acquire)
					? LoadFloat(g_advertisedGainBits) : 1.0f;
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
		const bool clipping = reading.clipping || reading.levelDb >= 0.0f;
		if (clipping)
			state.firstPassProgress = CalibrationPolicy::ResetHold();
		const bool manual = IsManualGain();
		const float step = ramp && state.rampStepApplied ? 0.0f
			: CalibrationPolicy::GainStep(reading.gain, reading.levelDb, ReadFrameDelta(), fresh, manual);
		state.rampStepApplied = false;
		state.gainCallAttempted = true;
		const float result = CallAddToGain(player, meter, step);
		state.applyGain = !manual && result != reading.gain;

		const bool useDetectorPeak = IsManualAsio();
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
		if (g_floorApplyPending.exchange(0, std::memory_order_acq_rel))
			ApplyFloorToGame();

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

		const bool fresh = ObserveFreshSignal(state, reading) != 0;
		const bool manual = IsManualGain();
		const float delta = ReadFrameDelta();
		if (ramp) {
			state.rampStepApplied = true;
			if (fresh && !manual) {
				const float step = CalibrationPolicy::GainStep(reading.gain, reading.levelDb,
					delta, fresh, false);
				if (step != 0.0f) {
					const float updatedGain = CallAddToGain(player, meter, step);
					if (updatedGain != reading.gain)
						CallEnableInput(meter, player, updatedGain);
					reading.gain = updatedGain;
				}
			}
		}
		else if (!state.gainCallAttempted && fresh && !manual) {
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

		const bool clipping = reading.clipping || reading.levelDb >= 0.0f;
		const bool useDetectorPeak = IsManualAsio();
		const auto hold = CalibrationPolicy::AdvanceHold(state.firstPassProgress,
			reading.levelDb, delta, fresh, clipping, useDetectorPeak);
		state.firstPassProgress = hold;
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
		if (g_floorApplyPending.exchange(0, std::memory_order_acq_rel))
			ApplyFloorToGame();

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
			g_peakReady.store(0, std::memory_order_release);
			g_overlay[player].peakReady.store(0, std::memory_order_release);
			if (CalibrationPolicy::IsMutePass(validationFlag != 0, secondPassFlag != 0)) {
				SamplePlayerFloor(player);
				// Step 2 (mute): hold the game's progress until the floor has its quiet window,
				// then end the step at once.
				StoreProgress(meter, player, 0.0f, MuteStepMayFinish(player) ? 100.0f : 0.0f);
				const float rms = LoadFloat(g_rmsSamples[player].bits);
				if (std::isfinite(rms) && rms > 0.0f)
					Publish(OverlayStage::MuteStrings, LevelStatus::Adjusting, player,
						20.0f * std::log10(rms), LoadFloat(g_overlay[player].gainBits),
						LoadFloat(g_overlay[player].floorJitterBits), 0.0f);
			}
			// Step 4 is the game's second mute, where it writes the floor; ours was measured in step 2
			// and replaces that write, so the step ends at once instead of asking the player again.
			unsigned char completed = 1;
			if (!validationFlag && secondPassFlag && MemUtil::TryRead(meter + 0x31C + player, completed)
				&& !completed)
				StoreProgress(meter, player, 0.0f, 100.0f);
			return;
		}

		if (!state.validationActive) {
			state.validationProgress = CalibrationPolicy::ResetHold();
			state.validationHolding = false;
			state.validationMinimum = 0.0f;
			state.validationMaximum = 0.0f;
			state.validationActive = true;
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

		const bool fresh = ObserveFreshSignal(state, reading) != 0;
		const bool clipping = (reading.clipping || reading.levelDb >= 0.0f);
		const bool useDetectorPeak = IsManualAsio();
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
		StoreFloat(g_jitterBits, jitter);
		const LevelStatus status = CalibrationPolicy::ClassifyLevel(statusLevel,
			reading.gain, IsManualGain(), statusFresh, clipping);
		// The game writes the floor as its screen closes; what it will write is known now, so the
		// results show as soon as the panel fades.
		if (hold.accepted && !g_runCompleted.exchange(1, std::memory_order_acq_rel)) {
			const auto& floor = g_floors[player];
			const int offset = g_offsetDb[player & 1u].load(std::memory_order_relaxed);
			StoreFloat(g_resultGainBits, reading.gain);
			StoreFloat(g_resultBaseBits, floor.base);
			StoreFloat(g_resultJitterBits, floor.jitter);
			StoreFloat(g_resultFloorBits, CalibrationPolicy::FloorWithOffset(floor.base, offset, floor.jitter));
			g_resultOffset.store(offset, std::memory_order_relaxed);
			g_resultFloorSaved.store(floor.ready ? 1u : 0u, std::memory_order_relaxed);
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
			if (g_floorApplyPending.exchange(0, std::memory_order_acq_rel))
				ApplyFloorToGame();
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
		std::uintptr_t end = 0;
		std::uintptr_t storageEnd = 0;
		if (!MemUtil::TryRead(name + 0x10, end) || !MemUtil::TryRead(name + 0x14, storageEnd))
			return 0;
		std::uintptr_t chars = name;
		if (storageEnd != name + 0x10 && !MemUtil::TryRead(name, chars))
			return 0;
		std::array<char, 9> prefix{};
		if (!MemUtil::TryRead(chars, prefix))
			return 0;
		const bool multiplayer = prefix[0] == 'M';
		const std::uint32_t player = multiplayer ? (prefix[7] == '2' ? 1u : 0u)
			: (prefix[1] == '2' ? 1u : 0u);
		if (multiplayer)
			SampleMultiplayerFloor(player);
		const auto& floor = g_floors[player];
		if (!value || !floor.ready)
			return 0;
		*value = CalibrationPolicy::FloorWithOffset(floor.base,
			g_offsetDb[player & 1u].load(std::memory_order_relaxed), floor.jitter);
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

	void __cdecl FloorProfileCall(std::uint32_t player, const char* key, float value) noexcept {
		if (!HooksEnabled()) {
			reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat)(player, key, value);
			return;
		}

		if (player >= kPlayerCount)
			return;
		const auto& floor = g_floors[player];
		const int offset = g_offsetDb[player].load(std::memory_order_relaxed);
		const float floorWithMargin = CalibrationPolicy::FloorWithOffset(floor.base, offset, floor.jitter);
		if (floor.ready)
			reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat)(player, key, floorWithMargin);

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

	void ApplyFloorToGame() {
		const auto& floor = g_floors[0];
		if (!floor.ready)
			return;
		const float floorWithMargin = CalibrationPolicy::FloorWithOffset(floor.base,
			g_offsetDb[0].load(std::memory_order_acquire), floor.jitter);

		GameStringStorage name{};
		const char text[] = "P1_NoiseFloor";
		std::copy(std::begin(text), std::end(text), name.bytes.begin());
		*reinterpret_cast<std::uintptr_t*>(name.bytes.data() + 0x10) =
			reinterpret_cast<std::uintptr_t>(name.bytes.data()) + sizeof(text) - 1;
		*reinterpret_cast<std::uintptr_t*>(name.bytes.data() + 0x14) =
			reinterpret_cast<std::uintptr_t>(name.bytes.data()) + 0x10;
		CallGamePlaySoundRTPC(name.bytes.data(), floorWithMargin);

		auto setProperty = reinterpret_cast<SetPropertyFloat>(kSetPropertyFloat);
		setProperty(0, "NoiseFloor", floorWithMargin);
		setProperty(0, "NoiseFloorBass", floorWithMargin);
	}

	bool DetectRsAsioCaptureEndpoint(bool& isRsAsio) noexcept {
		isRsAsio = false;
		// RS_ASIO redirects only the game's own CoCreateInstance calls, so the system enumerator below
		// would report the Windows devices. Its input is ASIO, held at unity.
		if (GetModuleHandleW(L"RS_ASIO.dll")) {
			isRsAsio = true;
			return true;
		}

		const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		const bool uninitialize = initialized == S_OK || initialized == S_FALSE;
		if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
			return false;

		IMMDeviceEnumerator* enumerator = nullptr;
		IMMDevice* device = nullptr;
		LPWSTR id = nullptr;
		bool known = false;
		if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator)))
			&& enumerator
			&& SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device))
			&& device && SUCCEEDED(device->GetId(&id)) && id) {
			isRsAsio = std::wcsncmp(id, L"{ASIO IN ", 9) == 0;
			IAudioEndpointVolume* volume = nullptr;
			if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER,
				nullptr, reinterpret_cast<void**>(&volume))) && volume) {
				float gain = 0.0f;
				if (SUCCEEDED(volume->GetMasterVolumeLevelScalar(&gain))
					&& std::isfinite(gain) && gain >= 0.0f && gain <= 1.0f) {
					StoreFloat(g_advertisedGainBits, gain);
					g_advertisedGainKnown.store(1, std::memory_order_release);
				}
				volume->Release();
			}
			known = true;
		}

		if (id)
			CoTaskMemFree(id);
		if (device)
			device->Release();
		if (enumerator)
			enumerator->Release();
		if (uninitialize)
			CoUninitialize();
		return known;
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

	void LogOriginal(const Framework::InstructionPatch::CapturedSite& site) {
		std::ostringstream bytes;
		for (const std::uint8_t byte : site.original)
			bytes << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
				<< static_cast<unsigned>(byte) << ' ';
		LOG_INFO("(CALIBRATION) original " << site.name << " @0x" << std::hex << site.address
			<< " bytes=" << bytes.str() << std::dec << std::endl);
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
		case LevelStatus::TooLoud: return "too loud";
		case LevelStatus::TurnUp: return "turn up";
		case LevelStatus::TurnDown: return "turn down";
		case LevelStatus::Clipping: return "clipping";
		}
		return "unknown";
	}

	const char* StatusTitle(LevelStatus status) noexcept {
		switch (status) {
		case LevelStatus::TooQuiet: return "TOO QUIET";
		case LevelStatus::TooLoud: return "TOO LOUD";
		case LevelStatus::TurnUp: return "TURN UP";
		case LevelStatus::TurnDown: return "TURN DOWN";
		case LevelStatus::Clipping: return "TOO LOUD";
		default: return nullptr;
		}
	}

	bool IsWarning(LevelStatus status) noexcept {
		return status == LevelStatus::TooQuiet || status == LevelStatus::TooLoud
			|| status == LevelStatus::TurnUp || status == LevelStatus::TurnDown
			|| status == LevelStatus::Clipping;
	}
}

void CalibrationMod::InstallSustainHold() {
	InstallSustainHoldComparison();
}

SettingDefs CalibrationMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, kEnabled, "Measured Input Calibration", kSettingsSection,
			"Mod Settings", "on")
			.Hint("Steers input gain from the live detector level and saves a measured noise floor.")
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::Numeric(kOffset, "Noise Floor Offset")
			.Ini(kSettingsSection, kOffset)
			.Default("0")
			.Range(CalibrationPolicy::kMinimumFloorOffsetDb, CalibrationPolicy::kMaximumFloorOffsetDb)
			.Category("Mod Settings")
			.Hint("Adjusts the measured floor and jitter by whole decibels during calibration.")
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
	};
}

bool CalibrationMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void CalibrationMod::OnInitialize(ModContext& c) {
	const int margins[2] = { CalibrationPolicy::ClampFloorOffset(c.Int(kOffset)),
		CalibrationPolicy::ClampFloorOffset(c.Int(kOffsetP2)) };
	for (int i = 0; i < 2; ++i) {
		g_offsetDb[i].store(margins[i], std::memory_order_relaxed);
		g_requestedOffsetDb[i].store(margins[i], std::memory_order_relaxed);
	}

	bool isRsAsio = false;
	const bool knownEndpoint = DetectRsAsioCaptureEndpoint(isRsAsio);
	const CaptureMode captureMode = !knownEndpoint ? CaptureMode::Unknown
		: isRsAsio ? CaptureMode::Asio : CaptureMode::Wasapi;
	g_captureMode.store(static_cast<std::uint32_t>(captureMode), std::memory_order_release);
	g_manualGain.store((!knownEndpoint || isRsAsio) ? 1u : 0u, std::memory_order_relaxed);
	LOG_INFO("(CALIBRATION) gain path=" << (IsManualGain() ? "manual" : "software")
		<< (knownEndpoint ? " endpoint checked" : " endpoint unavailable")
		<< " input=" << CaptureModeName(captureMode) << std::endl);

	c.Menu().RegisterOverlay("calibration-meter", 15, [this] { DrawOverlay(); });
}

void CalibrationMod::OnEnabled(ModContext&) {
	if (!InstallHooks())
		throw std::runtime_error("Calibration hooks unavailable");
	g_enabled.store(1, std::memory_order_release);
}

void CalibrationMod::OnDisabled(ModContext&) {
	g_enabled.store(0, std::memory_order_release);
}

void CalibrationMod::OnSettingsChanged(ModContext& c) {
	g_requestedOffsetDb[0].store(CalibrationPolicy::ClampFloorOffset(c.Int(kOffset)),
		std::memory_order_release);
	g_requestedOffsetDb[1].store(CalibrationPolicy::ClampFloorOffset(c.Int(kOffsetP2)),
		std::memory_order_release);
}

void CalibrationMod::OnTick(ModContext&) {
	if (!HooksEnabled())
		return;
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
		g_floorApplyPending.store(1, std::memory_order_release);
		LOG_INFO("(CALIBRATION) P" << (player + 1) << " floor offset=" << requested << " dB"
			<< (g_floorReady.load(std::memory_order_relaxed) ? " applied to measured floor" : " pending floor measurement")
			<< std::endl);
	}

	const std::uint32_t state = g_state.load(std::memory_order_acquire);
	if (state != lastLoggedState_ && CurrentStage() != OverlayStage::Inactive) {
		lastLoggedState_ = state;
		LOG_INFO("(CALIBRATION) stage=" << StageName(CurrentStage())
			<< " status=" << StatusName(CurrentStatus())
			<< " level=" << std::fixed << std::setprecision(1) << LoadFloat(g_levelBits)
			<< " floor=" << (g_floorReady.load(std::memory_order_relaxed)
				? LoadFloat(g_floorBits) : -96.0f)
			<< " gain=" << std::setprecision(3) << LoadFloat(g_gainBits)
			<< " path=" << (IsManualGain() ? "manual" : "software") << std::endl);
	}
}

bool CalibrationMod::InstallHooks() {
	if (patches_)
		return hooksInstalled_;

	if (GameVersion::Current() == Framework::GameVersion::Build::Unknown) {
		LOG_WARNING("(CALIBRATION) hooks unavailable on this executable" << std::endl);
		return false;
	}

	const auto resolve = [](const char* name, std::uintptr_t va, std::uintptr_t rva) {
		return Framework::GameVersion::Resolve({ name, va, rva },
			GameVersion::Current(), GameVersion::ModuleBase());
	};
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
	kPromptTimerReturn = resolve("kPromptTimerReturn", 0x005ED815, 0x1EE2D5);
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
	MemUtil::PreparedPatchRequest rmsTap{};
	if (GameVersion::Current() == Framework::GameVersion::Build::LearnAndPlayDec2024) {
		std::vector<unsigned char> expanded;
		if (!LnpSites::Expand(LnpSites::kCalibrationRms.bytes,
			static_cast<std::uint32_t>(GameVersion::ModuleBase()), expanded) || expanded.size() != 9)
			return false;
		std::copy(expanded.begin(), expanded.end(), rmsOriginal.begin());
	}
	rmsTap.address = reinterpret_cast<void*>(resolve("pre-clamp RMS", 0x004DE8AD, 0x0DF53D));
	rmsTap.kind = MemUtil::PreparedPatchKind::Jump;
	rmsTap.expectedBytes = rmsOriginal;
	rmsTap.replacementTarget = reinterpret_cast<std::uintptr_t>(&ObserveUnclampedRms);
	rmsTap.length = rmsOriginal.size();
	if (!patches->Append(rmsTap)) {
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


	for (const auto& site : captured.sites)
		LogOriginal(site);
	LogOriginal({ "pre-clamp RMS", reinterpret_cast<std::uintptr_t>(rmsTap.address),
		std::vector<std::uint8_t>(rmsOriginal.begin(), rmsOriginal.end()), {} });

	const MemUtil::PatchResult result = patches->Commit();
	if (result == MemUtil::PatchResult::Installed) {
		patches_ = std::move(patches);
		hooksInstalled_ = true;
		LOG_INFO("(CALIBRATION) installed 2022 hooks" << std::endl);
		return true;
	}

	patches->Report("Calibration");
	if (result == MemUtil::PatchResult::RollbackIncomplete)
		patches_ = std::move(patches);
	LOG_WARNING("(CALIBRATION) hook installation failed; feature remains off" << std::endl);
	return false;
}

// After the calibration screen closes, show what was saved for 12 seconds.
void CalibrationMod::DrawResults(std::uint32_t screenLastSeen) {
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
	const float width = 420.0f * unit;
	ImGui::SetNextWindowPos(ImVec2(menuLeft + (menuWidth - width) * 0.5f, 24.0f * unit), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * unit, 9.0f * unit));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(kPlateRed / 255.0f, kPlateGreen / 255.0f, kPlateBlue / 255.0f, kPlateAlpha / 255.0f));
	ImGui::Begin("##RSModsCalibrationResults", nullptr, flags);
	ImGui::SetWindowFontScale(unit / io.FontGlobalScale);

	const float gain = LoadFloat(g_resultGainBits);
	const bool floorSaved = g_resultFloorSaved.load(std::memory_order_relaxed) != 0;
	const ImVec4 highlight(1.0f, 0.86f, 0.32f, 1.0f);
	const ImVec4 warning(1.0f, 0.42f, 0.36f, 1.0f);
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
		row("Input", nullptr, "%s", CaptureModeName(static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire))));
		if (IsManualGain())
			row("Gain", nullptr, "%.0f%%  (your interface knob sets the level)", gain * 100.0f);
		else
			row("Gain", nullptr, "%.0f%%", gain * 100.0f);
		if (floorSaved) {
			row("Noise floor", &highlight, "%.1f dBFS", LoadFloat(g_resultFloorBits));
			row("  measured", nullptr, "%.1f dBFS", LoadFloat(g_resultBaseBits));
			row("  jitter", nullptr, "+%.1f dB", LoadFloat(g_resultJitterBits));
			row("  your offset", nullptr, "%+d dB", g_resultOffset.load(std::memory_order_relaxed));
		}
		else {
			row("Noise floor", &warning, "not measured, previous value kept");
			row("", nullptr, "input stayed above %.0f dBFS:", CalibrationPolicy::kMuteCeilingDb);
			row("", nullptr, "strings still sounding or a noisy interface");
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
	const auto menu = enabled ? GameState::ReadCurrentMenu() : std::string{};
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
	const std::uint32_t age = GetTickCount() - lastSeen;
	const float fadeTarget = lastSeen && age < 600
		? age <= 250 ? 1.0f : 1.0f - static_cast<float>(age - 250) / 350.0f
		: 0.0f;
	const float fadeStep = (std::min)(1.0f, io.DeltaTime / 0.2f);
	visibility_ = fadeTarget < visibility_ ? fadeTarget : (std::min)(fadeTarget, visibility_ + fadeStep);
	if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || io.FontGlobalScale <= 0.0f)
		return;
	if (visibility_ <= 0.001f) {
		DrawResults(lastSeen);
		return;
	}

	const float menuWidth = (std::min)(io.DisplaySize.x, io.DisplaySize.y * (16.0f / 9.0f));
	const float menuLeft = (io.DisplaySize.x - menuWidth) * 0.5f;
	const float unit = menuWidth / 1366.0f;
	const float width = (std::min)(540.0f * unit, menuWidth - 92.0f * unit);
	// Keep the panel in the blank upper-left area between the meter and checklist.
	DrawPlayerPanel(g_overlayPlayer.load(std::memory_order_relaxed) & 1u, "##RSModsCalibrationMeter",
		menuLeft + 68.0f * unit, 172.0f * unit, width, unit, visibility_, false);
}

void CalibrationMod::DrawPlayerPanel(std::uint32_t player, const char* windowId, float left, float top,
	float width, float unit, float visibility, bool multiplayer) {
	const ImGuiIO& io = ImGui::GetIO();
	const float fontScale = unit / io.FontGlobalScale;
	ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(width, 145.0f * unit), ImGuiCond_Always);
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
	const float levelDb = LoadFloat(slot.levelBits) + CalibrationPolicy::kDetectorToInputRmsDb;
	const float heldDetectorDb = LoadFloat(slot.peakBits);
	const bool playingStage = stage == OverlayStage::InputGain || stage == OverlayStage::Validation
		|| stage == OverlayStage::Complete;
	const bool peakReady = active && IsManualAsio() && playingStage
		&& slot.peakReady.load(std::memory_order_acquire) != 0;
	const float floorDb = LoadFloat(slot.floorBits);
	const float gain = LoadFloat(slot.gainBits);
	const bool signalJitterReady = stage == OverlayStage::Validation
		|| stage == OverlayStage::Complete;
	const bool jitterReady = floorReady || signalJitterReady;
	const float jitter = signalJitterReady ? LoadFloat(slot.jitterBits) : LoadFloat(slot.floorJitterBits);
	const float progress = LoadFloat(slot.progressBits);
	// Live estimates until the mute pass measures the floor: the floor snaps down to any quieter frame and
	// rises 1 dB/s, like the game's own tracker; jitter is the smoothed deviation from the smoothed level.
	struct LiveEstimate {
		float floorDb = 0.0f;
		float meanDb = -96.0f;
		float jitterDb = 0.0f;
		ULONGLONG lastTick = 0;
	};
	static std::array<LiveEstimate, kPlayerCount> liveEstimates{};
	LiveEstimate& live = liveEstimates[player];
	const ULONGLONG nowTick = GetTickCount64();
	const float liveDt = live.lastTick
		? (std::min)(0.25f, static_cast<float>(nowTick - live.lastTick) / 1000.0f) : 0.0f;
	live.lastTick = nowTick;
	const float rms = LoadFloat(g_rmsSamples[player].bits);
	const bool liveValid = active && std::isfinite(rms) && rms > 0.0f;
	if (liveValid && liveDt > 0.0f) {
		const float rawDb = 20.0f * std::log10(rms);
		live.floorDb = (std::min)(live.floorDb + liveDt, rawDb);
		const float smoothing = (std::min)(1.0f, liveDt / 0.5f);
		live.meanDb += (rawDb - live.meanDb) * smoothing;
		live.jitterDb += (std::fabs(rawDb - live.meanDb) - live.jitterDb) * smoothing;
	}
	const char* warning = StatusTitle(status);
	const char* inputMode = CaptureModeName(
		static_cast<CaptureMode>(g_captureMode.load(std::memory_order_acquire)));
	char title[64]{};
	char stateTitle[48]{};
	const bool notQuiet = stage == OverlayStage::MuteStrings
		&& slot.notQuiet.load(std::memory_order_relaxed);
	if (warning)
		std::snprintf(stateTitle, sizeof(stateTitle), "%s", warning);
	else if (notQuiet)
		std::snprintf(stateTitle, sizeof(stateTitle), "NOT QUIET: ABOVE %.0f dBFS",
			CalibrationPolicy::kMuteCeilingDb);
	else if (stage == OverlayStage::MuteStrings)
		std::snprintf(stateTitle, sizeof(stateTitle), "MUTE STRINGS");
	else if (stage == OverlayStage::Validation)
		std::snprintf(stateTitle, sizeof(stateTitle), "PLAY NORMALLY  %.0f%%", progress);
	else if (stage == OverlayStage::Complete)
		std::snprintf(stateTitle, sizeof(stateTitle), "CALIBRATION COMPLETE");
	else
		std::snprintf(stateTitle, sizeof(stateTitle), "INPUT CALIBRATION");
	if (multiplayer)
		std::snprintf(title, sizeof(title), "P%u  %s  |  %s MODE", player + 1, stateTitle, inputMode);
	else
		std::snprintf(title, sizeof(title), "%s  |  %s MODE", stateTitle, inputMode);

	const float safeGain = std::isfinite(gain)
		? std::clamp(gain, CalibrationPolicy::kMinimumGain, CalibrationPolicy::kMaximumGain)
		: CalibrationPolicy::kMinimumGain;
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const auto alpha = [&](int value) { return static_cast<int>(value * visibility); };
	const ImU32 white = IM_COL32(255, 255, 255, alpha(255));
	const ImU32 red = IM_COL32(255, 72, 64, alpha(255));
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

	shadowedText(ImVec2(contentLeft, contentTop), IsWarning(status) || notQuiet ? red : white, title, 0.72f);
	const float gainColumnWidth = 122.0f * unit;
	const float gainColumnLeft = contentLeft + contentWidth - gainColumnWidth;
	char gainText[48]{};
	const int gainPercent = static_cast<int>(safeGain * 100.0f + 0.5f);
	if (active)
		std::snprintf(gainText, sizeof(gainText), "GAIN %d%%", gainPercent);
	else
		std::snprintf(gainText, sizeof(gainText), "GAIN --");

	char levelText[40]{};
	char floorText[40]{};
	char jitterText[40]{};
	char heldText[32]{};
	if (active)
		std::snprintf(levelText, sizeof(levelText), "%.1f dBFS", levelDb);
	else
		std::snprintf(levelText, sizeof(levelText), "--");
	if (peakReady)
		std::snprintf(heldText, sizeof(heldText), "%.1f dB", heldDetectorDb);
	else
		std::snprintf(heldText, sizeof(heldText), "--");
	if (floorReady)
		std::snprintf(floorText, sizeof(floorText), "%.1f dBFS", floorDb);
	else if (liveValid)
		std::snprintf(floorText, sizeof(floorText), "~%.1f dBFS", live.floorDb);
	else
		std::snprintf(floorText, sizeof(floorText), "--");
	if (jitterReady)
		std::snprintf(jitterText, sizeof(jitterText), "%.1f dB", jitter);
	else if (liveValid)
		std::snprintf(jitterText, sizeof(jitterText), "~%.1f dB", live.jitterDb);
	else
		std::snprintf(jitterText, sizeof(jitterText), "--");

	const float metricY = contentTop + 17.0f * unit;
	const float dataWidth = contentWidth - gainColumnWidth - 12.0f * unit;
	char targetText[32]{};
	std::snprintf(targetText, sizeof(targetText), "%.0f dBFS",
		CalibrationPolicy::kTargetDb + CalibrationPolicy::kDetectorToInputRmsDb);
	shadowedText(ImVec2(contentLeft, metricY), white, levelText, 0.94f);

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
	const bool tooHot = status == LevelStatus::TooLoud || status == LevelStatus::TurnDown
		|| status == LevelStatus::Clipping;
	const ImU32 fill = tooHot ? IM_COL32(220, 64, 58, alpha(255))
		: status == LevelStatus::Settling ? IM_COL32(60, 200, 240, alpha(255))
		: IM_COL32(225, 190, 65, alpha(255));
	drawList->AddRectFilled(barMin, barMax, trough, rounding);
	const float targetLowDb = CalibrationPolicy::kWindowLowDb
		+ CalibrationPolicy::kDetectorToInputRmsDb;
	const float targetHighDb = CalibrationPolicy::kWindowHighDb
		+ CalibrationPolicy::kDetectorToInputRmsDb;
	const float targetLeft = positionForDb(targetLowDb);
	const float targetRight = positionForDb(targetHighDb);
	const float targetLabelWidth = ImGui::CalcTextSize(targetText).x * 0.62f;
	shadowedText(ImVec2(positionForDb(CalibrationPolicy::kTargetDb
		+ CalibrationPolicy::kDetectorToInputRmsDb) - targetLabelWidth * 0.5f,
		barMin.y - fontSize * 0.62f - 2.0f * unit), dim, targetText, 0.62f);
	if (active) {
		drawList->PushClipRect(barMin, ImVec2(positionForDb(levelDb), barMax.y), true);
		drawList->AddRectFilled(barMin, barMax, fill, rounding);
		drawList->PopClipRect();
	}

	drawList->AddRectFilled(ImVec2(targetRight, barMin.y), barMax,
		IM_COL32(230, 64, 58, alpha(120)), rounding);
	if (barMax.x - targetRight > 48.0f * unit)
		shadowedText(ImVec2(targetRight + 3.0f * unit, barMin.y + 0.5f * unit), white,
			"TOO HOT", 0.55f);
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
	if (peakReady) {
		// The marker uses the existing display estimate and is not a raw sample-peak reading.
		const float peakX = positionForDb(heldDetectorDb + CalibrationPolicy::kDetectorToInputRmsDb);
		drawList->AddLine(ImVec2(peakX, barMin.y - 3.0f * unit),
			ImVec2(peakX, barMax.y + 2.0f * unit), white, 1.5f * unit);
		drawList->AddTriangleFilled(ImVec2(peakX, barMin.y - 2.0f * unit),
			ImVec2(peakX - 4.0f * unit, barMin.y - 8.0f * unit),
			ImVec2(peakX + 4.0f * unit, barMin.y - 8.0f * unit), white);
	}
	if (floorReady) {
		const float floorX = positionForDb(floorDb);
		drawList->AddLine(ImVec2(floorX, barMin.y - 2.0f * unit),
			ImVec2(floorX, barMax.y + 2.0f * unit), IM_COL32(255, 218, 80, alpha(255)), 2.0f * unit);
	}
	if (status == LevelStatus::Clipping)
		drawList->AddCircleFilled(ImVec2(barMax.x - 4.0f * unit, (barMin.y + barMax.y) * 0.5f),
			5.0f * unit, red);
	char floorInfo[160]{};
	std::snprintf(floorInfo, sizeof(floorInfo), "HELD DETECTOR %s   NOISE FLOOR %s   JITTER %s",
		heldText, floorText, jitterText);
	shadowedText(ImVec2(contentLeft, contentTop + 72.0f * unit), dim, floorInfo, 0.78f);
	const float controlsTop = contentTop + 91.0f * unit;
	int margin = g_requestedOffsetDb[player & 1u].load(std::memory_order_acquire);
	char caption[96]{};
	if (floorReady)
		std::snprintf(caption, sizeof(caption), "NOISE FLOOR OFFSET  %+d dB   SAVED FLOOR %.1f dBFS", margin,
			CalibrationPolicy::FloorWithOffset(floorDb, margin, LoadFloat(slot.floorJitterBits)));
	else
		std::snprintf(caption, sizeof(caption), "NOISE FLOOR OFFSET  %+d dB  (-12 to +12)", margin);
	const float sliderWidth = dataWidth;
	ImGui::SetWindowFontScale(fontScale * 0.78f);
	ImGui::SetCursorScreenPos(ImVec2(contentLeft, controlsTop));
	if (DottedSlider::Draw(player == 0 ? "##RSModsCalibrationFloorOffsetP1" : "##RSModsCalibrationFloorOffsetP2", &margin,
		CalibrationPolicy::kMinimumFloorOffsetDb, CalibrationPolicy::kMaximumFloorOffsetDb,
		caption, DottedSlider::Style{ unit, visibility }, sliderWidth))
		g_requestedOffsetDb[player & 1u].store(CalibrationPolicy::ClampFloorOffset(margin), std::memory_order_release);

	const float gainPosition = (safeGain - CalibrationPolicy::kMinimumGain)
		/ (CalibrationPolicy::kMaximumGain - CalibrationPolicy::kMinimumGain);
	const float gainTrackTop = contentTop + 27.0f * unit;
	const float gainTrackBottom = contentTop + 99.0f * unit;
	const float gainTrackX = gainColumnLeft + 80.0f * unit;
	const float gainMarkerY = gainTrackBottom - gainPosition * (gainTrackBottom - gainTrackTop);
	const ImVec2 gainTrackMin(gainTrackX - 5.0f * unit, gainTrackTop);
	const ImVec2 gainTrackMax(gainTrackX + 5.0f * unit, gainTrackBottom);
	drawList->AddRectFilled(gainTrackMin, gainTrackMax, trough, 4.0f * unit);
	if (active)
		drawList->AddRectFilled(ImVec2(gainTrackMin.x, gainMarkerY), gainTrackMax,
			IM_COL32(60, 200, 240, alpha(230)), 4.0f * unit);
	for (int i = 0; i <= 4; ++i) {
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
	if (active)
		drawList->AddLine(ImVec2(gainTrackX - 10.0f * unit, gainMarkerY),
			ImVec2(gainTrackX + 10.0f * unit, gainMarkerY), white, 2.5f * unit);
	shadowedText(ImVec2(gainColumnLeft + 35.0f * unit, gainTrackBottom + 9.0f * unit),
		dim, gainText, 0.65f);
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
