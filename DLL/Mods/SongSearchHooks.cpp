#include "../stdafx.h"
#include "SongSearchHooks.hpp"
#include "../LnpSiteCheck.hpp"
#include "../MemUtil.hpp"
#include "../Framework/SearchTypingGate.hpp"

namespace {
	// A song list's Tick, vtable slot 6, on each supported build. Learn & Play addresses are RVAs.
	struct TickRow {
		const char* name;
		uintptr_t septemberSlot;
		uintptr_t septemberTick;
		std::array<unsigned char, 9> septemberPrologue;
		LnpSites::Span lnpSlot;
		LnpSites::Span lnpTick;
	};

	// Non-Stop Play's and Tone Designer's Ticks open with a direct call to Learn a Song's, which bypasses that
	// slot's hook. The shops poll the search keyboard themselves.
	constexpr std::array<TickRow, 5> kRows = { {
		{ "Non-Stop Play", 0x011B9958, 0x0067CA10, { 0x53, 0x56, 0x8B, 0xF1, 0xE8, 0xE7, 0x3A, 0xFD, 0xFF },
			LnpSites::kNonStopPlayTickSlot, LnpSites::kNonStopPlayTick },
		{ "Score Attack", 0x011BBE68, 0x0069D720, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x5C },
			LnpSites::kScoreAttackTickSlot, LnpSites::kScoreAttackTick },
		{ "Shop Gear", 0x011BCAD0, 0x006B5160, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x20 },
			LnpSites::kShopGearTickSlot, LnpSites::kShopGearTick },
		{ "Shop Packs", 0x011BCCD0, 0x006BFAB0, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x20 },
			LnpSites::kShopPacksTickSlot, LnpSites::kShopPacksTick },
		{ "Tone Designer", 0x011C0FD0, 0x00733930, { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x4C },
			LnpSites::kToneDesignerTickSlot, LnpSites::kToneDesignerTick },
	} };

	using TickFn = int(__fastcall*)(void*, void*);

	// Set before the slots are written, read by the hooks.
	std::array<TickFn, kRows.size()> g_originalTicks{};
	MemUtil::PreparedPatchSet g_patches;

	// Each Tick is thiscall with no stack arguments and a plain ret.
	template <size_t Row>
	int __fastcall TickHook(void* self, void* edx) {
		if (!self)
			return g_originalTicks[Row](self, edx);

		SearchTypingGate::BeginTick(SearchTypingGate::IsSearchOpen(self));
		const int result = g_originalTicks[Row](self, edx);
		SearchTypingGate::EndTick();

		return result;
	}

	const std::array<uintptr_t, kRows.size()> kHooks = {
		reinterpret_cast<uintptr_t>(&TickHook<0>),
		reinterpret_cast<uintptr_t>(&TickHook<1>),
		reinterpret_cast<uintptr_t>(&TickHook<2>),
		reinterpret_cast<uintptr_t>(&TickHook<3>),
		reinterpret_cast<uintptr_t>(&TickHook<4>),
	};

	struct LiveRow {
		uintptr_t slot = 0;
		uintptr_t tick = 0;
		std::vector<unsigned char> slotBytes;
	};

	// The row's addresses on the running build, and the slot bytes the patch expects;
	// nothing when its Tick does not match.
	std::optional<LiveRow> Locate(const TickRow& row, bool learnAndPlay) {
		LiveRow live;
		if (learnAndPlay) {
			live.slot = LnpSites::At(row.lnpSlot);
			live.tick = LnpSites::At(row.lnpTick);
			const auto base = static_cast<std::uint32_t>(LnpSites::Base());
			const bool matches = LnpSites::Matches(row.lnpTick)
				&& LnpSites::Expand(row.lnpSlot.bytes, base, live.slotBytes);
			return matches ? std::optional(std::move(live)) : std::nullopt;
		}

		live.slot = row.septemberSlot;
		live.tick = row.septemberTick;
		const auto* tickBytes = reinterpret_cast<const unsigned char*>(&live.tick);
		live.slotBytes.assign(tickBytes, tickBytes + sizeof(live.tick));
		if (!MemUtil::MatchesBytes(live.tick, row.septemberPrologue))
			return std::nullopt;

		return live;
	}

	using LiveRows = std::array<LiveRow, kRows.size()>;

	// Every row on the running build; nothing when any Tick does not match.
	std::optional<LiveRows> LocateAll(bool learnAndPlay) {
		LiveRows live{};
		for (size_t row = 0; row < kRows.size(); ++row) {
			auto located = Locate(kRows[row], learnAndPlay);
			if (!located) {
				LOG_WARNING("(SEARCH) " << kRows[row].name << " Tick did not match; no search hooks" << std::endl);
				return std::nullopt;
			}
			live[row] = std::move(*located);
		}

		return live;
	}

	// Stages each slot's switch from its Tick to the hook; the slot bytes are checked here.
	bool PrepareSlots(const LiveRows& live) {
		std::array<MemUtil::PreparedPatchRequest, kRows.size()> requests{};
		for (size_t row = 0; row < kRows.size(); ++row) {
			requests[row].address = reinterpret_cast<LPVOID>(live[row].slot);
			requests[row].kind = MemUtil::PreparedPatchKind::PointerStore;
			requests[row].expectedBytes = live[row].slotBytes;
			requests[row].replacementBytes = std::span<const unsigned char>(
				reinterpret_cast<const unsigned char*>(&kHooks[row]), sizeof(uintptr_t));
			requests[row].length = sizeof(uintptr_t);
		}

		if (g_patches.Prepare(requests))
			return true;

		g_patches.Report("(SEARCH) Song-list search hooks");
		g_patches.Reset();
		return false;
	}

	// The hooks call through g_originalTicks, so it is filled before any slot points at them.
	void CommitSlots(const LiveRows& live) {
		for (size_t row = 0; row < kRows.size(); ++row)
			g_originalTicks[row] = reinterpret_cast<TickFn>(live[row].tick);

		const auto result = g_patches.Commit();
		g_patches.Report("(SEARCH) Song-list search hooks");
		if (result != MemUtil::PatchResult::Installed && result != MemUtil::PatchResult::RollbackIncomplete)
			g_patches.Reset();
	}
}

namespace SongSearchHooks {
	void Install() {
		const auto build = GameVersion::Current();
		const bool learnAndPlay = build == Framework::GameVersion::Build::LearnAndPlayDec2024;
		if (build != Framework::GameVersion::Build::September2022 && !learnAndPlay)
			return;

		const auto live = LocateAll(learnAndPlay);
		if (!live || !PrepareSlots(*live))
			return;

		CommitSlots(*live);
	}
}
