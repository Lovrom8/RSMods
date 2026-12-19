#include "stdafx.h"
#include "SongSession.hpp"
#include "SongTuning.hpp"
#include "LnpSiteCheck.hpp"
#include "GameReads/SongTuningReads.hpp"
#include <atomic>

#ifdef _DEBUG
#include "GameFolderPath.hpp"
#include "GameReads/RecordedReads.hpp"
#include <fstream>
#endif

namespace Setting = Settings::Setting;
using Framework::GameAddress;

namespace {
	thread_local int lpPitchRoute = -1;
	std::atomic<uintptr_t> lpPitchObjects[3]{};
	std::atomic<bool> lpPitchHooksReady{ false };
	uintptr_t lpPitchRouteOriginal = 0;
	uintptr_t lpPitchReferenceOriginal = 0;

	void __cdecl CaptureLpPitchRoute(int route) {
		lpPitchRoute = route;
	}

	void __cdecl CaptureLpPitchObject(uintptr_t object) {
		if (lpPitchRoute >= 0 && lpPitchRoute < 3)
			lpPitchObjects[lpPitchRoute].store(object, std::memory_order_release);
		lpPitchRoute = -1;
	}

	void __declspec(naked) LpPitchRouteHook() {
		__asm {
			pushfd
			pushad
			push ecx
			call CaptureLpPitchRoute
			add esp, 4
			popad
			popfd
			jmp dword ptr [lpPitchRouteOriginal]
		}
	}

	void __declspec(naked) LpPitchReferenceHook() {
		__asm {
			pushfd
			pushad
			push esi
			call CaptureLpPitchObject
			add esp, 4
			popad
			popfd
			jmp dword ptr [lpPitchReferenceOriginal]
		}
	}

	void InstallLpPitchHooks() {
		if (!GameVersion::IsLearnAndPlay()) return;
		static bool attempted = false;
		static MemUtil::PreparedPatchSet* patches = nullptr;
		if (attempted) return;
		attempted = true;
		if (!LnpSites::MatchesAll({ LnpSites::kPitchRoute, LnpSites::kPitchReference })) {
			LOG_WARNING("(TRUE TUNING) LP route or reference bytes mismatch; hooks skipped" << std::endl);
			return;
		}
		static constexpr unsigned char routeBytes[]{ 0x55, 0x8B, 0xEC, 0x56, 0x83, 0xF9, 0x05 };
		static constexpr unsigned char referenceBytes[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
		MemUtil::PreparedPatchRequest requests[2]{};
		requests[0].address = reinterpret_cast<LPVOID>(LnpSites::At(LnpSites::kPitchRoute));
		requests[0].kind = MemUtil::PreparedPatchKind::Jump;
		requests[0].expectedBytes = routeBytes;
		requests[0].replacementTarget = reinterpret_cast<uintptr_t>(&LpPitchRouteHook);
		requests[0].captureNativeEntry = true;
		requests[1].address = reinterpret_cast<LPVOID>(LnpSites::At(LnpSites::kPitchReference));
		requests[1].kind = MemUtil::PreparedPatchKind::Jump;
		requests[1].expectedBytes = referenceBytes;
		requests[1].replacementTarget = reinterpret_cast<uintptr_t>(&LpPitchReferenceHook);
		requests[1].captureNativeEntry = true;
		// Game threads may still reach these gateways during DLL teardown.
		patches = new MemUtil::PreparedPatchSet();
		if (!patches->Prepare(requests)) {
			LOG_WARNING("(TRUE TUNING) LP pitch hooks could not be prepared" << std::endl);
			return;
		}
		lpPitchRouteOriginal = reinterpret_cast<uintptr_t>(patches->NativeEntry(0));
		lpPitchReferenceOriginal = reinterpret_cast<uintptr_t>(patches->NativeEntry(1));
		const auto result = patches->Commit();
		if (result == MemUtil::PatchResult::Installed)
			lpPitchHooksReady.store(true, std::memory_order_release);
		else
			LOG_WARNING("(TRUE TUNING) LP pitch hooks not confirmed; native read retained" << std::endl);
	}

	std::optional<float> LpPitchReference() {
		if (!lpPitchHooksReady.load(std::memory_order_acquire))
			return std::nullopt;

		bool resolved = false;
		const int route = static_cast<int>(SongTuning::GetPath(&resolved));
		if (!resolved)
			return std::nullopt;

		const auto object = static_cast<GameAddress>(lpPitchObjects[route].load(std::memory_order_acquire));
		const auto managerGlobal = static_cast<GameAddress>(LnpSites::At(LnpSites::kPitchManagerGlobal));
		return SongTuningReads::ReadLpPitchReference(MemUtil::LiveMemory(), managerGlobal, route, object);
	}
}

#ifdef _DEBUG
namespace {
	// Debug builds save the game memory behind each kind of read's first success of the run, next to the game in
	// RSMods_GameDumps, for GameDumpReplayTests. The reads that call this run on MainThread and already log.
	void SaveDump(Framework::GameMemoryDump& dump, std::string_view state) {
		dump.SetFact("build", Framework::GameVersion::BuildName(GameVersion::Current()));
		const std::filesystem::path folder = PathNextToGame(L"RSMods_GameDumps");
		std::error_code ignored;
		std::filesystem::create_directories(folder, ignored);

		const std::filesystem::path path = folder / (std::string(state) + ".txt");
		std::ofstream file(path, std::ios::binary);
		file << dump.ToText();
		if (file)
			LOG_INFO("Saved a game memory dump to " << path.string() << std::endl);
		else
			LOG_WARNING("Couldn't save a game memory dump to " << path.string() << std::endl);
	}

	// Records with record() until it first succeeds, then saves that dump once.
	template <typename Record>
	void SaveDumpOnce(std::atomic<bool>& saved, std::string_view state, Record record) {
		if (saved.load(std::memory_order_relaxed))
			return;

		std::optional<Framework::GameMemoryDump> dump = record();
		if (!dump || saved.exchange(true))
			return;

		SaveDump(*dump, state);
	}

	std::atomic<bool> chartTuningSaved{ false };
	std::atomic<bool> tunerTuningSaved{ false };
	std::atomic<bool> trueTuningSaved{ false };
}
#endif

std::optional<std::array<byte, 6>> SongTuning::GetCurrentTuning(bool verbose, unsigned playerIndex) {
	const uintptr_t chart = SongSession::GetChart(playerIndex);
	const auto tuning = SongTuningReads::ReadChartTuning(MemUtil::LiveMemory(), static_cast<GameAddress>(chart));

	// A chart swapped while it was read may have given the old song's strings.
	if (!tuning || chart != SongSession::GetChart(playerIndex))
		return std::nullopt;

	if (verbose) {
		for (size_t i = 0; i < tuning->size(); ++i)
			LOG_INFO("String" << i << " - " << static_cast<int>(static_cast<signed char>((*tuning)[i])) << std::endl);
	}

#ifdef _DEBUG
	SaveDumpOnce(chartTuningSaved, RecordedReads::kChartTuning, [playerIndex] {
		return RecordedReads::RecordChartTuning(MemUtil::LiveMemory(), SongSession::Layout(), playerIndex);
	});
#endif

	return *tuning;
}

namespace {
	// The tuner menu builds the arrangement's tuning when it opens: six ints, low string first, in semitones from E standard
	// (the same values the song's tuning definition uses). The tuner's name text ("C STANDARD", "CUSTOM TUNING") is computed
	// from these, so reading them directly works for every tuning, named or not.
	//
	// The tuner's per-frame tick is hooked with a vtable slot swap to learn which tuner object is live, and, once per tuner, to ask
	// the game which instrument the player is on. Nothing in the game is changed; the six ints are read from the object.
	constexpr uintptr_t off_tunerPlayer = 0x1F8;		// The tuner's player index, what the game passes to its own instrument lookups.
	constexpr uintptr_t tunerTickSlotIndex = 6;			// The tick's slot in the tuner menu's vtable.
	constexpr ULONGLONG tunerTickFreshMs = 500;			// A tuner that hasn't ticked this recently isn't the open menu.
	constexpr int guitarClassBass = 2;					// The game's player guitar class: 1 Standard (guitar), 2 Bass, 0xFF unknown.

	using TunerTickFn = int(__fastcall*)(void* self, void* edx);
	TunerTickFn originalTunerTick = nullptr;
	uintptr_t tunerVtable = 0;
	std::atomic<uintptr_t> liveTuner = 0;
	std::atomic<ULONGLONG> liveTunerTickMs = 0;
	std::atomic<bool> tunerPlayerOnBass = false;

	// The game's player guitar class lookup takes the player index on the stack in one version and in ECX in the other, and
	// leaves the stack to the caller in both. Passing it both ways works for either.
	__declspec(naked) int __cdecl CallResolveGuitarClass(uintptr_t /*function*/, int /*player*/) {
		__asm {
			mov ecx, [esp + 8]			// player
			push ecx
			call dword ptr [esp + 8]	// function (shifted by the push)
			add esp, 4
			ret
		}
	}

	// thiscall with no stack arguments; the original returns a value in EAX, which is passed through.
	int __fastcall Hook_TunerTick(void* self, void* edx) {
		const uintptr_t tuner = reinterpret_cast<uintptr_t>(self);
		const ULONGLONG now = GetTickCount64();

		// A new tuner was opened: look up the instrument once. This is the game thread, and the tick itself makes the same call.
		if (tuner != liveTuner.load(std::memory_order_relaxed) || now - liveTunerTickMs.load(std::memory_order_relaxed) > tunerTickFreshMs) {
			const uintptr_t resolveGuitarClass = Offsets::func_resolveGuitarClass;
			const int player = *reinterpret_cast<const int*>(tuner + off_tunerPlayer);
			tunerPlayerOnBass.store(resolveGuitarClass && CallResolveGuitarClass(resolveGuitarClass, player) == guitarClassBass, std::memory_order_relaxed);
		}

		liveTuner.store(tuner, std::memory_order_relaxed);
		liveTunerTickMs.store(now, std::memory_order_relaxed);
		return originalTunerTick(self, edx);
	}
}

/// <returns>Was the player on bass when the tuner last opened? False if no tuner has opened yet.</returns>
bool SongTuning::IsPlayerOnBass() {
	return tunerPlayerOnBass.load(std::memory_order_relaxed);
}

namespace {
	// The route lookup takes the player in EAX (Sept 2022) or on the stack (Dec 2024) and leaves the stack to the caller
	// in both, so passing it both ways works for either, like CallResolveGuitarClass.
	unsigned char CallPlayerRoute(uintptr_t address, unsigned player, bool* ok) {
		*ok = false;
		unsigned char route = 0xFF;
		__try {
			__asm {
				mov eax, player
				push eax
				call address
				add esp, 4
				mov route, al
			}
			*ok = true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {}
		return route;
	}
}

/// <summary>
/// The player's arrangement route, straight from the game. Unlike IsPlayerOnBass it doesn't need a tuner to have opened,
/// so it's right on a song started without one, and on bass whether the game emulates it on a guitar or not.
/// </summary>
SongTuning::Path SongTuning::GetPath(bool* resolved, unsigned playerIndex) {
	*resolved = false;
	const uintptr_t address = Offsets::func_playerRoute;
	if (!SongTuningReads::PlayerRouteLooksRight(MemUtil::LiveMemory(), static_cast<GameAddress>(address)))
		return Path::Unknown;

	const unsigned char route = CallPlayerRoute(address, playerIndex, resolved);
	if (!*resolved)
		return Path::Unknown;

	switch (route) {
	case 0: return Path::Lead;
	case 1: return Path::Rhythm;
	case 2: return Path::Bass;
	default:
		*resolved = false;
		return Path::Unknown;
	}
}

/// <returns>Is the player on a bass arrangement, so the tuning has four strings? Falls back to the last tuner's answer.</returns>
bool SongTuning::IsOnBassPath() {
	bool resolved = false;
	const Path path = GetPath(&resolved);
	return resolved ? path == Path::Bass : IsPlayerOnBass();
}

/// <summary>
/// Hooks the single-player tuner menu's per-frame tick so GetTuningAtTuner can find the open tuner.
/// </summary>
void SongTuning::InstallTunerHook() {
	InstallLpPitchHooks();
	if (originalTunerTick)
		return;

	const uintptr_t slot = Offsets::ptr_tunerTickSlot;
	const uintptr_t tick = Offsets::func_tunerTick;
	if (!slot || !tick) {
		LOG_WARNING("(TUNING) Tuner tuning reads aren't supported on this game version" << std::endl);
		return;
	}
	const auto slotTarget = MemUtil::LiveMemory().Read<GameAddress>(static_cast<GameAddress>(slot));
	if (!slotTarget || *slotTarget != tick) {
		LOG_WARNING("(TUNING) Tuner tick slot doesn't hold the expected function, tuner tuning reads are off" << std::endl);
		return;
	}

	originalTunerTick = reinterpret_cast<TunerTickFn>(tick);
	tunerVtable = slot - tunerTickSlotIndex * sizeof(uintptr_t);
	const uintptr_t hook = reinterpret_cast<uintptr_t>(&Hook_TunerTick);
	const auto result = MemUtil::WritePatch(reinterpret_cast<LPVOID>(slot), &hook, sizeof(hook));
	switch (result) {
	case MemUtil::PatchResult::Installed:
		LOG_INFO("(TUNING) Hooked the tuner tick" << std::endl);
		break;
	case MemUtil::PatchResult::Original:
		LOG_WARNING("(TUNING) Tuner tick hook was not installed; original slot confirmed" << std::endl);
		return;
	case MemUtil::PatchResult::RollbackIncomplete:
		LOG_ERROR("(TUNING) Tuner tick hook outcome is indeterminate; callback state retained" << std::endl);
		return;
	}
}

/// <summary>
/// Gets the tuning of the arrangement the open (single-player) tuner is asking for.
/// </summary>
/// <returns>The tuning, or a default Tuning() (every string 69) when no tuner is open or it can't be read.</returns>
Tuning SongTuning::GetTuningAtTuner(bool logFailures) {
	const uintptr_t tuner = liveTuner.load(std::memory_order_relaxed);
	if (!originalTunerTick || !tuner || GetTickCount64() - liveTunerTickMs.load(std::memory_order_relaxed) > tunerTickFreshMs) {
		if (logFailures)
			LOG_WARNING("Invalid Tuning: GetTuningAtTuner - no single-player tuner is open" << std::endl);
		return Tuning();
	}

	using Status = SongTuningReads::TunerRead::Status;
	const auto read = SongTuningReads::ReadTunerTuning(MemUtil::LiveMemory(), static_cast<GameAddress>(tuner), static_cast<GameAddress>(tunerVtable));
	switch (read.status) {
	case Status::Read:
		break;
	case Status::Unreadable:
		if (logFailures)
			LOG_WARNING("Invalid Pointer: GetTuningAtTuner - the tuner object isn't readable" << std::endl);
		return Tuning();
	case Status::NoTuning:
		if (logFailures)
			LOG_WARNING("Invalid Tuning: GetTuningAtTuner - the open tuner has no tuning to show" << std::endl);
		return Tuning();
	case Status::OutOfRange:
		if (logFailures)
			LOG_WARNING("Invalid Tuning: GetTuningAtTuner - string " << read.badString << " offset " << read.badOffset << " is out of range" << std::endl);
		return Tuning();
	}

#ifdef _DEBUG
	SaveDumpOnce(tunerTuningSaved, RecordedReads::kTunerTuning, [tuner] {
		return RecordedReads::RecordTunerTuning(MemUtil::LiveMemory(), static_cast<GameAddress>(tuner), static_cast<GameAddress>(tunerVtable));
	});
#endif

	// Same byte encoding as the in-song tuning (-5 is 251), so the rest of SongTuning handles both alike.
	const auto& strings = read.strings;
	return Tuning(strings[0], strings[1], strings[2], strings[3], strings[4], strings[5]);
}

/// <returns>Should we Display The Extended Range Colors?</returns>
bool SongTuning::IsExtendedRangeSong(bool* resolved) {
	if (resolved) *resolved = false;
	if (!Settings::IsOn(Setting::ExtendedRangeEnabled)) {
		if (resolved) *resolved = true;
		return false;
	}

	const auto currentTuning = GetCurrentTuning();
	static bool reportedTuning = false;
	if (!currentTuning) {
		if (!reportedTuning) {
			reportedTuning = true;
			LOG_WARNING("Extended Range could not read the song tuning" << std::endl);
		}
		return false;
	}
	reportedTuning = false;

	const auto& strings = *currentTuning;
	auto tuning = Tuning(strings[0], strings[1], strings[2], strings[3], strings[4], strings[5]);
	int lowestTuning = GetHighestLowestString(tuning)[1];

	// When a charter makes a bad bass tuning, and leaves the last two strings blank, let's fix that.
	if (Settings::IsOn(Setting::ExtendedRangeFixBassTuning)) {
		tuning.strB = tuning.strG;
		tuning.highE = tuning.strG;
	}
	const bool dropTuning = IsSongInDrop(tuning);

	// The reference must be readable before the bass fix can be decided.
	bool referenceResolved = false;
	const int reference = GetTrueTuning(&referenceResolved);
	if (!referenceResolved) return false;
	if (resolved) *resolved = true;

	// Bass below C standard fix (A220 range)
	if (reference <= 260)
		lowestTuning -= 12;

	// Does the user's settings allow us to toggle on drop tunings (ER on B, trigger on C# Drop B)
	if (Settings::IsOn(Setting::ExtendedRangeDropTuning) && lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode) && dropTuning) {
		LOG_INFO("Successful: IsExtendedRangeSong in DROP where " << lowestTuning << " is less than, or equal to, " << Settings::GetModSetting(Setting::ExtendedRangeMode) << std::endl);
		return true;
	}

	// Does the user's settings allow us to toggle Extended Range Mode for this tuning
	if (lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode) && (!dropTuning || lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode) - 2)) {
		LOG_INFO("Successful: IsExtendedRangeSong in standard where " << lowestTuning << " is less than, or equal to, " << Settings::GetModSetting(Setting::ExtendedRangeMode) << " minus 2. Drop Tuned: " << std::boolalpha << dropTuning << std::endl);
		return true;
	}

	LOG_INFO("Failed: IsExtendedRangeSong. Drop at " << Settings::GetModSetting(Setting::ExtendedRangeMode) << " but received " << lowestTuning << " with drop tuning " << Settings::ReturnSettingValue(Setting::ExtendedRangeDropTuning) << std::endl);
	return false;
}

/// <returns>Should we Display The Extended Range Colors In The Tuner?</returns>
bool SongTuning::IsExtendedRangeTuner(bool* resolved) {
	if (resolved) *resolved = false;
	if (!Settings::IsOn(Setting::ExtendedRangeEnabled)) {
		if (resolved) *resolved = true;
		return false;
	}

	const bool inTuner = MemUtil::LiveMemory().FollowChain(Offsets::GameAddressOf(Offsets::ptr_tuningText), Offsets::ptr_tuningTextOffsets).has_value();

	// Either null or is not in a pre-song tuner, which is the normal case everywhere else, so report
	// each outage once instead of on every retry.
	static bool reportedPointer = false;
	if (!inTuner) {
		if (!reportedPointer) {
			reportedPointer = true;
			LOG_WARNING("Invalid Pointer: IsExtendedRangeTuner" << std::endl);
		}
		return false;
	}
	reportedPointer = false;

	// Let the reason print only alongside the first report, so a closed tuner doesn't log a pair every retry.
	static bool reportedTuning = false;
	Tuning tunerSongTuning = GetTuningAtTuner(!reportedTuning);

	// Tuning Not Found
	if (tunerSongTuning.lowE == 69) {
		if (!reportedTuning) {
			reportedTuning = true;
			LOG_WARNING("Invalid Tuning: IsExtendedRangeTuner" << std::endl);
		}
		return false;
	}
	reportedTuning = false;

	bool referenceResolved = false;
	const int reference = GetTrueTuning(&referenceResolved);
	if (!referenceResolved) return false;
	if (resolved) *resolved = true;

	int lowestTuning = tunerSongTuning.lowE;

	// Bass below C standard fix (A220 range)
	if (reference <= 260)
		lowestTuning -= 12;

	bool inDrop = IsSongInDrop(tunerSongTuning);

	// The games stores tunings in unsigned chars (bytes) so we need to convert it to our int Extended Range toggle.
	if (lowestTuning > 24)
		lowestTuning -= 256;

	// Does the user's settings allow us to toggle on drop tunings (ER on B, trigger on C# Drop B)
	if (Settings::IsOn(Setting::ExtendedRangeDropTuning) && inDrop && lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode)) {
		LOG_INFO("Successful: IsExtendedRangeTuner in DROP where " << lowestTuning << " is less than, or equal to, " << Settings::GetModSetting(Setting::ExtendedRangeMode) << std::endl);
		return true;
	}

	// Does the user's settings allow us to toggle Extended Range Mode for this tuning
	if (lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode) && (!inDrop || lowestTuning <= Settings::GetModSetting(Setting::ExtendedRangeMode) - 2)) {
		LOG_INFO("Successful: IsExtendedRangeTuner in standard where " << lowestTuning << " is less than, or equal to, " << Settings::GetModSetting(Setting::ExtendedRangeMode) << " minus 2. Drop Tuned: " << std::boolalpha << inDrop << std::endl);
		return true;
	}

	LOG_INFO("Failed: IsExtendedRangeTuner. Drop at " << Settings::GetModSetting(Setting::ExtendedRangeMode) << " but received " << lowestTuning << " with drop tuning " << Settings::ReturnSettingValue(Setting::ExtendedRangeDropTuning) << std::endl);
	return false;
}

/// <summary>
/// Gets the highest tuned string, and the lowest tuned string.
/// </summary>
/// <returns>[0] - Highest, [1] - Lowest</returns>
std::array<int, 2> SongTuning::GetHighestLowestString(bool bass) {
	const auto currentTuning = GetCurrentTuning();
	if (!currentTuning)
		return { 666, 666 };

	const auto& strings = *currentTuning;
	const auto tuning = Tuning(strings[0], strings[1], strings[2], strings[3], strings[4], strings[5]);
	return GetHighestLowestString(tuning, bass);
}

/// <summary>
/// Gets the highest tuned string, and the lowest tuned string.
/// </summary>
/// <returns>[0] - Highest, [1] - Lowest</returns>
std::array<int, 2> SongTuning::GetHighestLowestString(Tuning tuningOverride, bool bass) {
	int highestTuning = 0;
	int lowestTuning = 256;

	if (tuningOverride.lowE == 69) {
		return { 666, 666 };
	}

	int numberOfStrings = (bass || (Settings::IsOn(Setting::ExtendedRangeFixBassTuning) && (tuningOverride.strB == 0 || tuningOverride.strB == 12) && (tuningOverride.highE == 0 || tuningOverride.highE == 12))) ? 4 : 6; // When a charter makes a bad bass tuning, and leaves the last two strings blank, let's fix that.

	bool bassOctaveEffect = GetTrueTuning() == 220;

	// If the song is in A220, we need to remove 12 from the bass tuning to get the real tuning.
	if (bassOctaveEffect) {
		tuningOverride.lowE -= 12;
		tuningOverride.strA -= 12;
		tuningOverride.strD -= 12;
		tuningOverride.strG -= 12;
		tuningOverride.strB -= 12;
		tuningOverride.highE -= 12;
	}

	int string_lowE = tuningOverride.lowE <= 24 ? tuningOverride.lowE + 256 : tuningOverride.lowE;
	int string_A = tuningOverride.strA <= 24 ? tuningOverride.strA + 256 : tuningOverride.strA;
	int string_D = tuningOverride.strD <= 24 ? tuningOverride.strD + 256 : tuningOverride.strD;
	int string_G = tuningOverride.strG <= 24 ? tuningOverride.strG + 256 : tuningOverride.strG;
	int string_B = tuningOverride.strB <= 24 ? tuningOverride.strB + 256 : tuningOverride.strB;
	int string_highE = tuningOverride.highE <= 24 ? tuningOverride.highE + 256 : tuningOverride.highE;

	// Get the highest tuning used.
	highestTuning = string_lowE > highestTuning ? string_lowE : highestTuning;
	highestTuning = string_A > highestTuning ? string_A : highestTuning;
	highestTuning = string_D > highestTuning ? string_D : highestTuning;
	highestTuning = string_G > highestTuning ? string_G : highestTuning;

	// Get the lowest tuning used
	lowestTuning = string_lowE < lowestTuning ? string_lowE : lowestTuning;
	lowestTuning = string_A < lowestTuning ? string_A : lowestTuning;
	lowestTuning = string_D < lowestTuning ? string_D : lowestTuning;
	lowestTuning = string_G < lowestTuning ? string_G : lowestTuning;

	if (numberOfStrings == 6) {
		// Get the highest tuning used (guitar).
		highestTuning = string_B > highestTuning ? string_B : highestTuning;
		highestTuning = string_highE > highestTuning ? string_highE : highestTuning;

		// Get the lowest tuning used (guitar).
		lowestTuning = string_B < lowestTuning ? string_B : lowestTuning;
		lowestTuning = string_highE < lowestTuning ? string_highE : lowestTuning;
	}

	// Is the song done in A220? If so, we need to add the effect back to our highest / lowest tunings.
	if (bassOctaveEffect) {
		highestTuning += 12;
		lowestTuning += 12;
	}

	// Change tuning number (255 = Eb Standard, 254 D Standard, etc) to drop number (-1 = Eb Standard, -2 D Standard, etc).
	if (highestTuning != 0)
		highestTuning -= 256;
	if (lowestTuning != 0)
		lowestTuning -= 256;

	return { highestTuning, lowestTuning };
}


/// <param name="tuning"> - Song Tuning</param>
/// <returns>Are we playing in Drop tuning? ex: D Drop C</returns>
bool SongTuning::IsSongInDrop(Tuning tuning) {
	int NEGATE_DROP = tuning.lowE + 2;
	return tuning.strA == NEGATE_DROP && tuning.strD == NEGATE_DROP && tuning.strG == NEGATE_DROP && tuning.strB == NEGATE_DROP && tuning.highE == NEGATE_DROP;
}

/// <param name="tuning"> - Song Tuning</param>
/// <returns>Are we playing in Standard tuning? ex: E Standard</returns>
bool SongTuning::IsSongInStandard(Tuning tuning) {
	int COMMON_TUNING = tuning.lowE;
	return tuning.strA == COMMON_TUNING && tuning.strD == COMMON_TUNING && tuning.strG == COMMON_TUNING && tuning.strB == COMMON_TUNING && tuning.highE == COMMON_TUNING;
}

/// <returns>True Tuning. ex: A440, A432</returns>
int SongTuning::GetTrueTuning() {
	bool resolved = false;
	const int trueTuning = GetTrueTuning(&resolved);
	// Callers have always taken 440 as the could-not-read answer.
	return resolved ? trueTuning : 440;
}

int SongTuning::GetTrueTuning(bool* resolved) {
	if (resolved) *resolved = false;
	if (GameVersion::IsLearnAndPlay()) {
		if (const auto reference = LpPitchReference()) {
			if (resolved) *resolved = true;
			return static_cast<int>(floor(*reference));
		}
	}

	const auto trueTuning = SongTuningReads::ReadTrueTuning(MemUtil::LiveMemory(), Offsets::GameAddressOf(Offsets::ptr_trueTuning), Offsets::ptr_trueTuningOffsets);
	if (!trueTuning)
		return 440;

#ifdef _DEBUG
	SaveDumpOnce(trueTuningSaved, RecordedReads::kTrueTuning, [] {
		return RecordedReads::RecordTrueTuning(MemUtil::LiveMemory(), Offsets::GameAddressOf(Offsets::ptr_trueTuning), Offsets::ptr_trueTuningOffsets);
	});
#endif

	if (resolved) *resolved = true;
	return *trueTuning;
}
