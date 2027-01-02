#include "../stdafx.h"
#include "WaitOnMissedNotesMod.hpp"
#include "../GameReads/MissedNoteReads.hpp"
#include "../GameReads/SongSessionReads.hpp"
#include "../SongSession.hpp"
#include "../WaitOnMissedNotesPolicy.hpp"

#include <atomic>
#include <sstream>
#include <span>
#include <stdexcept>

using Framework::GameAddress;
using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
namespace Policy = WaitOnMissedNotesPolicy;
namespace Reads = MissedNoteReads;

namespace {
	constexpr char kEnabled[] = "WaitOnMissedNotes";
	constexpr char kTag[] = "WAIT ON MISSED NOTES";

	// The song game's vtable slot for the function that sets and clears its pause and freeze flags.
	constexpr GameAddress kDispatchFlagsSlot = 0x20;

	using TickFn = int(__fastcall*)(void* self, void* edx);
	using FlagsFn = void(__fastcall*)(GameAddress game, void* edx, int set, int clear);

	// The game's addresses, written on MainThread before the slot is committed and only read afterwards.
	struct GameSites {
		// Taken on MainThread, so the hook never runs the reader's first-use initialisation.
		const Framework::GameMemory* memory = nullptr;
		TickFn tick = nullptr;
		std::uintptr_t dispatchFlags = 0;
		std::uintptr_t onsetNote = 0;
		GameAddress sessionRoot = 0;
		GameAddress learnASongPlayer = 0;
		GameAddress countersType = 0;
		GameAddress missedBeatType = 0;
	};
	GameSites g_sites;

	// MainThread arms and disarms; the hook reads it.
	std::atomic<bool> g_armed{ false };
	// MainThread requests a tracked-game reset on song exit, disable or re-enable; the hook consumes it.
	std::atomic<bool> g_resetRequested{ false };

	// The hook counts; MainThread logs each wait and reports the totals when the song ends.
	std::atomic<std::uint32_t> g_waits{ 0 };
	std::atomic<std::uint32_t> g_resumes{ 0 };
	std::atomic<std::uint32_t> g_failedCalls{ 0 };

	// The notes of the latest wait, one byte each with 0xFF for none, stored before g_waits counts the wait.
	constexpr std::uint64_t kNoHeldNotes = ~0ull;
	std::atomic<std::uint64_t> g_heldNotes{ kNoHeldNotes };

	std::uint64_t PackNotes(const Policy::NoteTarget& target) {
		std::uint64_t packed = kNoHeldNotes;
		for (std::size_t i = 0; i < target.count; ++i) {
			const std::uint64_t shift = 8 * i;
			packed &= ~(0xFFull << shift);
			packed |= static_cast<std::uint64_t>(target.notes[i]) << shift;
		}

		return packed;
	}

	std::string DescribeNotes(std::uint64_t packed) {
		std::ostringstream text;
		for (std::size_t i = 0; i < Policy::kMaxNotes; ++i) {
			const std::uint64_t note = (packed >> (8 * i)) & 0xFF;
			if (note != 0xFF)
				text << ' ' << note;
		}

		return text.str();
	}

	// The Learn a Song game the hook follows, with its two components. Game thread only.
	struct TrackedGame {
		GameAddress game = 0;
		GameAddress counters = 0;
		GameAddress missedBeat = 0;
		Policy::Waiter waiter;
	};
	TrackedGame g_tracked;

	void ClearTrackedAddresses() {
		g_tracked.game = 0;
		g_tracked.counters = 0;
		g_tracked.missedBeat = 0;
	}

	// The slot store. Never reset after it commits: the game can be inside the hook at any time.
	MemUtil::PreparedPatchSet g_slotPatch;
	bool g_installed = false;

	bool CallPauseFreezeFlagSetter(std::uintptr_t function, GameAddress game, int set, int clear) {
		__try {
			reinterpret_cast<FlagsFn>(function)(game, nullptr, set, clear);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}

		return true;
	}

	// The game's getter for player one's latest onset (EAX = 0): the onset note the lesson scripts compare with
	// the note they wait on, or -1. It returns a new onset once, then -1 until the next one.
	std::int32_t CallOnsetNote(std::uintptr_t function) {
		std::int32_t note = Policy::kNoNote;
		__try {
			__asm {
				mov ecx, function
				xor eax, eax
				call ecx
				mov note, eax
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return Policy::kNoNote;
		}

		return note;
	}

	// Calls the game's flag setter after checking that the game's vtable still points at it, and reports
	// whether the freeze flag ended up as wanted.
	bool SetFreeze(const Framework::GameMemory& memory, GameAddress game, bool freeze) {
		const auto vtable = memory.ReadPointer(game, 0);
		const auto function = vtable ? memory.Read<GameAddress>(*vtable + kDispatchFlagsSlot) : std::nullopt;
		if (!function || *function != g_sites.dispatchFlags)
			return false;

		const int set = freeze ? Reads::kFreezeFlag : 0;
		const int clear = freeze ? 0 : Reads::kFreezeFlag;
		if (!CallPauseFreezeFlagSetter(*function, game, set, clear))
			return false;

		const auto flags = Reads::GameFlags(memory, game);
		return flags && ((*flags & Reads::kFreezeFlag) != 0) == freeze;
	}

	// The session's active game when it is a single player Learn a Song game, else 0.
	GameAddress ActiveLearnASongGame(const Framework::GameMemory& memory) {
		const GameAddress game = SongSessionReads::ActiveGame(memory, g_sites.sessionRoot);
		const bool learnASong = SongSessionReads::Pointer(memory, game, 0) == g_sites.learnASongPlayer;
		return learnASong ? game : 0;
	}

	// Finds the game's components once; a game still being built may not have them yet.
	void Follow(const Framework::GameMemory& memory, GameAddress game) {
		if (game != g_tracked.game) {
			g_tracked.game = game;
			g_tracked.counters = 0;
			g_tracked.missedBeat = 0;
			g_tracked.waiter.Reset();
		}

		if (!g_tracked.counters)
			g_tracked.counters = SongSessionReads::FindComponent(memory, game, g_sites.countersType);
		if (!g_tracked.missedBeat)
			g_tracked.missedBeat = SongSessionReads::FindComponent(memory, game, g_sites.missedBeatType);
	}

	bool Apply(const Framework::GameMemory& memory, GameAddress game, Policy::Action action) {
		if (action == Policy::Action::None)
			return true;

		const bool freeze = action == Policy::Action::Freeze;
		if (!SetFreeze(memory, game, freeze)) {
			g_failedCalls.fetch_add(1, std::memory_order_relaxed);
			if (freeze)
				g_tracked.waiter.Release();
			return false;
		}

		if (freeze)
			g_heldNotes.store(PackNotes(g_tracked.waiter.Target()), std::memory_order_relaxed);

		auto& counter = freeze ? g_waits : g_resumes;
		counter.fetch_add(1, std::memory_order_release);
		return true;
	}

	// One step of the wait, after the game's own Tick. Reads a few cached addresses, allocates nothing and never logs.
	void StepWait() {
		const bool reset = g_resetRequested.exchange(false, std::memory_order_acquire);
		const bool armed = g_armed.load(std::memory_order_relaxed);
		if (!armed && !g_tracked.waiter.Holding()) {
			ClearTrackedAddresses();
			g_tracked.waiter.Reset();
			return;
		}

		const auto& memory = *g_sites.memory;
		const GameAddress game = ActiveLearnASongGame(memory);
		const auto flags = Reads::GameFlags(memory, game);
		if (reset || !armed || !game || !flags) {
			// Only the same live game can still own our freeze.
			const auto resume = [&memory, game] {
				return game && (game != g_tracked.game || Apply(memory, game, Policy::Action::Resume));
			};
			if (!g_tracked.waiter.Reset(resume)) {
				g_resetRequested.store(true, std::memory_order_release);
				return;
			}

			ClearTrackedAddresses();
			if (!armed || !game || !flags)
				return;
		}

		Follow(memory, game);

		Policy::Frame frame;
		frame.armed = armed;
		frame.paused = (*flags & Reads::kPauseFlag) != 0;
		frame.frozenElsewhere = !g_tracked.waiter.Holding() && (*flags & Reads::kFreezeFlag) != 0;
		frame.missedTotal = Reads::MissedTotal(memory, g_tracked.counters);

		const auto missedNote = [&memory] { return Reads::MissedNote(memory, g_tracked.missedBeat); };
		const auto onsetNote = [] { return CallOnsetNote(g_sites.onsetNote); };
		Apply(memory, game, Policy::Step(g_tracked.waiter, frame, missedNote, onsetNote));
	}

	int __fastcall LearnASongTick(void* self, void* edx) {
		const int result = g_sites.tick(self, edx);
		StepWait();
		return result;
	}

	bool ResolveSites() {
		g_sites.dispatchFlags = GameVersion::CheckedSite(kTag, "pause and freeze flag setter", SeptSites::kPauseFreezeFlagSetter,
			LnpSites::kPauseFreezeFlagSetter);
		g_sites.onsetNote = GameVersion::CheckedSite(kTag, "latest onset note getter", SeptSites::kOnsetNote, LnpSites::kOnsetNote);
		const bool tick = GameVersion::CheckedSite(kTag, "Learn a Song Tick", SeptSites::kLasGameTick,
			LnpSites::kLasGameTick) != 0;
		const bool missedBeat = GameVersion::CheckedSite(kTag, "missed note store", SeptSites::kMissedBeatStore,
			LnpSites::kMissedBeatStore) != 0;
		const bool chordRead = GameVersion::CheckedSite(kTag, "note rating chord read", SeptSites::kNoteTimingChordRead,
			LnpSites::kNoteTimingChordRead) != 0;

		g_sites.memory = &MemUtil::LiveMemory();
		g_sites.sessionRoot = static_cast<GameAddress>(Offsets::ptr_sessionRoot.GetValue());
		g_sites.learnASongPlayer = static_cast<GameAddress>(Offsets::ptr_learnASongPlayerVTable.GetValue());
		g_sites.countersType = static_cast<GameAddress>(Offsets::ptr_learnASongCountersVTable.GetValue());
		g_sites.missedBeatType = static_cast<GameAddress>(Offsets::ptr_missedBeatComponentVTable.GetValue());
		const bool types = g_sites.sessionRoot && g_sites.learnASongPlayer && g_sites.countersType
			&& g_sites.missedBeatType;
		return g_sites.dispatchFlags && g_sites.onsetNote && tick && missedBeat && chordRead && types;
	}

	// Points the Learn a Song Tick slot at our hook. The slot's bytes must be the stock Tick pointer.
	void Install() {
		if (!ResolveSites())
			throw std::runtime_error("Wait on missed notes: the game's code does not match this build");

		const std::uintptr_t slot = GameVersion::CheckedSite(kTag, "Learn a Song Tick slot", SeptSites::kLasGameTickSlot,
			LnpSites::kLasGameTickSlot);
		std::uint32_t stock = 0;
		if (!slot || !MemUtil::TryRead(slot, stock) || !stock)
			throw std::runtime_error("Wait on missed notes: the Learn a Song Tick slot does not match this build");

		const std::uint32_t hook = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&LearnASongTick));
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(slot);
		request.kind = MemUtil::PreparedPatchKind::PointerStore;
		request.expectedBytes = std::span<const unsigned char>(reinterpret_cast<const unsigned char*>(&stock), sizeof(stock));
		request.replacementBytes = std::span<const unsigned char>(reinterpret_cast<const unsigned char*>(&hook), sizeof(hook));
		request.length = sizeof(stock);

		g_sites.tick = reinterpret_cast<TickFn>(static_cast<std::uintptr_t>(stock));
		if (!g_slotPatch.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1))) {
			g_slotPatch.Report("(WAIT ON MISSED NOTES) Learn a Song Tick slot");
			g_slotPatch.Reset();
			throw std::runtime_error("Wait on missed notes: the Learn a Song Tick slot does not match this build");
		}

		const auto result = g_slotPatch.Commit();
		g_slotPatch.Report("(WAIT ON MISSED NOTES) Learn a Song Tick slot");
		if (result != MemUtil::PatchResult::Installed)
			throw std::runtime_error("Wait on missed notes: the Learn a Song Tick slot could not be patched");

		g_installed = true;
	}
}

SettingDefs WaitOnMissedNotesMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Wait on Missed Notes")
			.Default("off")
			.Hint("In Learn a Song and Riff Repeater, the song stops on a note you miss and goes on when you play it, "
				"the way the lessons wait. The miss still counts in your accuracy. Pausing ends the wait.")
			.Heading(Framework::SettingHeading::Practice),
	};
}

bool WaitOnMissedNotesMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void WaitOnMissedNotesMod::OnEnabled(ModContext&) {
	if (!g_installed)
		Install();

	g_resetRequested.store(true, std::memory_order_release);
	g_armed.store(true, std::memory_order_relaxed);
}

// Logs each wait and resume the hook made since the last tick, with the song clock it stopped or went on at.
void WaitOnMissedNotesMod::OnSongTick(ModContext&) {
	const std::uint32_t waits = g_waits.load(std::memory_order_acquire);
	const std::uint32_t resumes = g_resumes.load(std::memory_order_acquire);
	if (waits == loggedWaits_ && resumes == loggedResumes_)
		return;

	const float songTime = SongSession::GetSongTime();
	if (waits != loggedWaits_)
		LOG_DEBUG("(" << kTag << ") wait " << waits << " at song time " << songTime << " on notes"
			<< DescribeNotes(g_heldNotes.load(std::memory_order_relaxed)) << std::endl);
	if (resumes != loggedResumes_)
		LOG_DEBUG("(" << kTag << ") resume " << resumes << " at song time " << songTime << std::endl);

	loggedWaits_ = waits;
	loggedResumes_ = resumes;
}

void WaitOnMissedNotesMod::OnSongExit(ModContext&) {
	const std::uint32_t waits = g_waits.load(std::memory_order_acquire);
	const std::uint32_t resumes = g_resumes.load(std::memory_order_acquire);
	const std::uint32_t failed = g_failedCalls.exchange(0, std::memory_order_relaxed);
	if (waits || failed)
		LOG_INFO("(" << kTag << ") " << waits << " waits, " << resumes << " resumed, " << failed << " freeze calls refused" << std::endl);

	g_resetRequested.store(true, std::memory_order_release);
	g_waits.fetch_sub(waits, std::memory_order_relaxed);
	g_resumes.fetch_sub(resumes, std::memory_order_relaxed);
	loggedWaits_ = 0;
	loggedResumes_ = 0;
}

void WaitOnMissedNotesMod::OnDisabled(ModContext&) {
	g_armed.store(false, std::memory_order_relaxed);
	g_resetRequested.store(true, std::memory_order_release);
}

static Framework::ModRegistrar<WaitOnMissedNotesMod> _waitOnMissedNotesModReg;
