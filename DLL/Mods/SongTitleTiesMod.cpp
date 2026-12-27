#include "../stdafx.h"
#include "SongTitleTiesMod.hpp"

#include "../MemUtil.hpp"
#include "SongTitleTies.hpp"

#include <array>
#include <bit>

using Framework::GameVersion::Site;
using Framework::ModContext;

namespace {
	constexpr char kGroup[] = "(SONG TIES) Newest first among equal titles";

	// bool(row a, row b), cdecl: "does a come before b" by the sort key at +0x18. TITLE and ARTIST share it.
	constexpr Site kComparator{ "title comparator", 0x00729E10, 0x00306B90 };
	constexpr std::array<unsigned char, 15> kComparatorBytes = {
		0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x0C, 0x8B, 0x55, 0x08, 0x83, 0xC0, 0x18, 0x83, 0xC2, 0x18
	};

	// Where the game's sort tables hold it. The rows of both lists start with the song key.
	constexpr std::array<Site, 4> kSlots = { {
		{ "Learn a Song TITLE", 0x01199580, 0x00D99530 },
		{ "Learn a Song ARTIST", 0x0119958C, 0x00D9953C },
		{ "Score Attack TITLE", 0x011990B0, 0x00D99060 },
		{ "Score Attack ARTIST", 0x011990BC, 0x00D9906C },
	} };

	using Comparator = bool(__cdecl*)(uintptr_t a, uintptr_t b);
	using PointerBytes = std::array<unsigned char, sizeof(void*)>;

	// Set before the slots are written and never changed after.
	Comparator g_stock = nullptr;
	bool g_installed = false;
	MemUtil::PreparedPatchSet g_patches;

	// Runs on the song lists' threads.
	bool __cdecl NewestFirstComparator(uintptr_t a, uintptr_t b) {
		return SongTitleTies::ComesBefore(a, b, g_stock, &SongTitleTies::IsNewerRow);
	}

	bool PrepareSlots(uintptr_t stock) {
		const auto stockBytes = std::bit_cast<PointerBytes>(stock);
		const auto ourBytes = std::bit_cast<PointerBytes>(&NewestFirstComparator);

		std::array<MemUtil::PreparedPatchRequest, kSlots.size()> requests{};
		for (size_t i = 0; i < kSlots.size(); ++i) {
			const uintptr_t slot = GameVersion::Resolve(kSlots[i]);
			if (!slot)
				return false;

			requests[i].address = reinterpret_cast<LPVOID>(slot);
			requests[i].kind = MemUtil::PreparedPatchKind::PointerStore;
			requests[i].expectedBytes = stockBytes;
			requests[i].replacementBytes = ourBytes;
			requests[i].length = sizeof(void*);
		}

		return g_patches.Prepare(requests);
	}
}

namespace SongTitleTies {
	uintptr_t InstalledComparator(uintptr_t stock) {
		const bool replaced = g_installed && stock == reinterpret_cast<uintptr_t>(g_stock);
		return replaced ? reinterpret_cast<uintptr_t>(&NewestFirstComparator) : stock;
	}
}

// Before any mod's OnEnabled, so the ARTIST sort's album groups see the slot as it will stay.
void SongTitleTiesMod::OnInitialize(ModContext&) {
	const uintptr_t stock = GameVersion::Resolve(kComparator);
	if (g_installed || !stock)
		return;

	if (!MemUtil::MatchesBytes(stock, kComparatorBytes)) {
		LOG_WARNING("(SONG TIES) The title comparator did not match; equal titles keep the game's order" << std::endl);
		return;
	}

	g_stock = reinterpret_cast<Comparator>(stock);
	const bool prepared = PrepareSlots(stock);
	const auto result = prepared ? g_patches.Commit() : MemUtil::PatchResult::Original;
	g_patches.Report(kGroup);
	g_installed = result == MemUtil::PatchResult::Installed;

	// After an incomplete rollback the game can still hold our pointer, so the set is kept.
	if (!g_installed && result != MemUtil::PatchResult::RollbackIncomplete)
		g_patches.Reset();
}

static Framework::ModRegistrar<SongTitleTiesMod> _songTitleTiesModReg;
