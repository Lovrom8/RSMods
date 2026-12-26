#include "../stdafx.h"
#include "SongSourceAuthorGroupsMod.hpp"

#include "../EngineString.hpp"
#include "../MemUtil.hpp"
#include "SongSources.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <span>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using SongSources::Group;
using SongSources::GroupOf;
using SongSources::ReadEntryString;

// Groups custom songs by package author inside the stock SOURCE sort, with a native section heading
// per author. The stock SOURCE record (index 10) is pointed at our comparator and two display branches.
// A sort of our own would need a thirteenth record, and so a relocated registry and four relocated jump
// tables, which collides with SongDatesMod.
//
// The groups come from SongSources. Each heading carries the group's song count from its scan, not the
// filtered list.

namespace {
	constexpr char kEnabled[] = "AddAuthorSort";
	constexpr char kTag[] = "SOURCE AUTHORS";

	// The song entry's sort name, the field the stock title and artist comparators use.
	constexpr uintptr_t kEntrySortName = 0x18;

	// Where our two display branches rejoin the game's own code.
	uintptr_t dividerWrote = 0;
	uintptr_t dividerSame = 0;
	uintptr_t rowTextBack = 0;

	// The game's string routines, so every string we hand back is built by its own allocator.
	uintptr_t constructFromCStr = 0;
	uintptr_t assignRange = 0;
	uintptr_t assignCopy = 0;
	uintptr_t destroyString = 0;

	// --- The SOURCE sort's comparator ---

	bool SortNameLess(uintptr_t a, uintptr_t b) {
		char nameA[256]{};
		char nameB[256]{};
		if (!ReadEntryString(a + kEntrySortName, nameA, sizeof(nameA))
			|| !ReadEntryString(b + kEntrySortName, nameB, sizeof(nameB)))
			return false;

		return _stricmp(nameA, nameB) < 0;
	}

	// The registry's comparators are plain cdecl "does a come before b" predicates. Groups order by rank
	// and then by name; a tie falls back to the sort name, so two songs by one author keep a stable place.
	bool __cdecl AuthorLess(uintptr_t a, uintptr_t b) {
		const Group* groupA = GroupOf(a);
		const Group* groupB = GroupOf(b);
		if (groupA->rank != groupB->rank)
			return groupA->rank < groupB->rank;

		const int byAuthor = _stricmp(groupA->label.c_str(), groupB->label.c_str());
		if (byAuthor != 0)
			return byAuthor < 0;

		return SortNameLess(a, b);
	}

	// --- The heading and row text ---

	// Writes the author into the heading the song list draws above a group, building the game's own
	// string first so its allocator owns the text, exactly as the "by last played" heading does.
	// Returns 0, for no heading, when the song continues the previous one's group.
	int __cdecl WriteDivider(uintptr_t song, uintptr_t previous, uintptr_t destination) {
		const Group* group = GroupOf(song);
		if (group == GroupOf(previous))
			return 0;

		EngineString scratch{};
		void* slot = &scratch;
		const char* text = group->heading.c_str();
		const uintptr_t construct = constructFromCStr;
		const uintptr_t copy = assignCopy;
		const uintptr_t destroy = destroyString;
		__asm {
			mov edx, text
			mov esi, slot
			call construct
			mov eax, slot
			mov esi, destination
			call copy
			mov ecx, slot
			call destroy
		}

		return 1;
	}

	// Writes the author into the per-row section text the list view data carries.
	void __cdecl WriteRowText(uintptr_t song, uintptr_t destination) {
		const char* text = GroupOf(song)->heading.c_str();
		const char* finish = text + strlen(text);
		const uintptr_t assign = assignRange;

		// assignRange takes its two arguments on the stack and cleans them itself.
		__asm {
			push finish
			push text
			mov eax, destination
			call assign
		}
	}

	// --- The two display branches ---

	// Reached through the divider jump table's index 10 entry, inside IsDividerNecessary's frame: ESI is the
	// song whose heading is drawn, EAX the one before it and EDI the heading string. Only EBP and the
	// stack matter to the epilogues we rejoin, so the scratch registers are ours to use.
	__declspec(naked) void DividerBranch() {
		__asm {
			push edi
			push eax
			push esi
			call WriteDivider
			add esp, 12
			test eax, eax
			jz same
			jmp dword ptr [dividerWrote]
		same:
			jmp dword ptr [dividerSame]
		}
	}

	// Reached through the row text jump table's index 10 entry: ECX is the song entry and the section string
	// sits at ESP+0x11C, so the destination is taken before anything is pushed.
	__declspec(naked) void RowTextBranch() {
		__asm {
			lea eax, [esp + 0x11C]
			push eax
			push ecx
			call WriteRowText
			add esp, 8
			jmp dword ptr [rowTextBack]
		}
	}

	// --- The game code the branches call and rejoin ---

	constexpr unsigned char kConstructBytes[] = { 0x8D, 0x46, 0x10, 0x89, 0x30, 0x89, 0x46, 0x14 };
	constexpr unsigned char kAssignRangeBytes[] = { 0x55, 0x8B, 0xEC, 0x51, 0x53, 0x8B, 0x5D, 0x0C };
	constexpr unsigned char kAssignCopyBytes[] = { 0x3B, 0xC6, 0x74, 0x16, 0x8B, 0x50, 0x10 };
	constexpr unsigned char kDestroyBytes[] = { 0x8B, 0x41, 0x14, 0x8D, 0x51, 0x10, 0x3B, 0xC2 };
	constexpr unsigned char kDividerWroteBytes[] = { 0xB0, 0x01, 0x5E, 0x8B, 0x4D, 0xFC };
	constexpr unsigned char kDividerSameBytes[] = { 0x8B, 0x4D, 0xFC, 0x33, 0xCD, 0x32, 0xC0, 0x5E };
	constexpr unsigned char kRowTextBackBytes[] = { 0x8D, 0x94, 0x24, 0x34, 0x01, 0x00, 0x00 };

	// Checked but never written, so a moved epilogue or string routine fails the install instead of
	// sending the game to the wrong instruction.
	struct CodeSite {
		Framework::GameVersion::Site site;
		std::span<const unsigned char> bytes;
		uintptr_t* address;
	};

	const CodeSite kCodeSites[] = {
		{ { "string from c-str", 0x004079A0, 0x000078F0 }, kConstructBytes, &constructFromCStr },
		{ { "string assign range", 0x00407840, 0x00007790 }, kAssignRangeBytes, &assignRange },
		{ { "heading string assign", 0x00407580, 0x000074D0 }, kAssignCopyBytes, &assignCopy },
		{ { "string destroy", 0x0085C810, 0x00555910 }, kDestroyBytes, &destroyString },
		{ { "heading written", 0x00659344, 0x0025A164 }, kDividerWroteBytes, &dividerWrote },
		{ { "heading not needed", 0x00659357, 0x0025A177 }, kDividerSameBytes, &dividerSame },
		{ { "row text done", 0x00653DD3, 0x00254BE3 }, kRowTextBackBytes, &rowTextBack },
	};

	// Checks every site even after a mismatch, so the log names them all.
	bool FindCode() {
		bool allFound = true;
		for (const CodeSite& code : kCodeSites) {
			*code.address = GameVersion::CheckedSite(kTag, code.site, code.bytes.data(), nullptr, code.bytes.size());
			if (!*code.address)
				allFound = false;
		}

		return allFound;
	}

	// --- The three SOURCE (index 10) pointers we replace ---

	// The comparator in SOURCE's registry record and the index 10 entries of the divider and row text
	// jump tables, each with the stock pointer it must hold before anything is written.
	struct PointerSlot {
		Framework::GameVersion::Site slot;
		uintptr_t september2022Stock;
		uintptr_t learnAndPlayStockRva;
		uintptr_t replacement;
	};

	const PointerSlot kPointerSlots[] = {
		{ { "SOURCE comparator", 0x011995F8, 0x00D995A8 }, 0x00576040, 0x00177670,
			reinterpret_cast<uintptr_t>(&AuthorLess) },
		{ { "SOURCE divider branch", 0x00659394, 0x0025A1B4 }, 0x006591DF, 0x00259FFF,
			reinterpret_cast<uintptr_t>(&DividerBranch) },
		{ { "SOURCE row text branch", 0x00654C00, 0x00255A10 }, 0x006541AE, 0x00254FBE,
			reinterpret_cast<uintptr_t>(&RowTextBranch) },
	};

	using PointerBytes = std::array<unsigned char, sizeof(void*)>;

	struct PointerPatch {
		uintptr_t address = 0;
		PointerBytes stock{};
		PointerBytes replacement{};
	};
	using PointerPatches = std::array<PointerPatch, std::size(kPointerSlots)>;

	uintptr_t StockPointer(const PointerSlot& slot) {
		return GameVersion::IsLearnAndPlay()
			? GameVersion::ModuleBase() + slot.learnAndPlayStockRva : slot.september2022Stock;
	}

	// Checks every slot even after a mismatch, so the log names them all.
	bool FindPointers(PointerPatches& found) {
		bool allFound = true;
		for (size_t i = 0; i < found.size(); ++i) {
			const PointerSlot& slot = kPointerSlots[i];
			PointerPatch& patch = found[i];
			patch.stock = std::bit_cast<PointerBytes>(StockPointer(slot));
			patch.replacement = std::bit_cast<PointerBytes>(slot.replacement);

			patch.address = GameVersion::CheckedSite(kTag, slot.slot, patch.stock.data(), nullptr, patch.stock.size());
			if (!patch.address)
				allFound = false;
		}

		return allFound;
	}

	// Keeps its own copy of the stock pointers to roll back to.
	MemUtil::PreparedPatchSet patches;

	bool PreparePointers(const PointerPatches& pointers) {
		std::array<MemUtil::PreparedPatchRequest, std::size(kPointerSlots)> requests{};
		for (size_t i = 0; i < requests.size(); ++i) {
			requests[i].address = reinterpret_cast<LPVOID>(pointers[i].address);
			requests[i].kind = MemUtil::PreparedPatchKind::PointerStore;
			requests[i].expectedBytes = pointers[i].stock;
			requests[i].replacementBytes = pointers[i].replacement;
			requests[i].length = sizeof(void*);
		}

		return patches.Prepare(requests);
	}

	bool ReplacePointers(const PointerPatches& pointers) {
		const bool prepared = PreparePointers(pointers);
		const MemUtil::PatchResult result = prepared ? patches.Commit() : MemUtil::PatchResult::Original;
		if (result == MemUtil::PatchResult::Installed)
			return true;

		patches.Report(kTag);

		// A partial rollback leaves our pointers live, so the mod still has to serve them.
		if (result == MemUtil::PatchResult::RollbackIncomplete)
			return true;

		patches.Reset();
		return false;
	}
}

SettingDefs SongSourceAuthorGroupsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Group Custom Songs by Author in SOURCE")
			.Default("on")
			.Hint("Groups custom songs by their package author inside the SOURCE sort, with a heading per author.\n"
				"The name comes from each custom package's toolkit.version; official songs are grouped by "
				"source (RS:R DLC, RS:R, RS1 DLC, RS1).\n"
				"Packages are read as the game starts, so turning this on takes effect after restarting the game.")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool SongSourceAuthorGroupsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void SongSourceAuthorGroupsMod::OnEnabled(ModContext&) {
	if (installed)
		return;

	const bool mapped = GameVersion::IsSeptember2022() || GameVersion::IsLearnAndPlay();
	if (!mapped) {
		LOG_INFO("(" << kTag << ") This build is not mapped; author groups are off" << std::endl);
		return;
	}

	// Nothing is written until everything we call, rejoin and overwrite matches.
	PointerPatches pointers;
	const bool codeFound = FindCode();
	const bool pointersFound = FindPointers(pointers);
	if (!codeFound || !pointersFound) {
		LOG_WARNING("(" << kTag << ") Game code didn't match; author groups are off" << std::endl);
		return;
	}

	if (!ReplacePointers(pointers)) {
		LOG_WARNING("(" << kTag << ") SOURCE sort couldn't be patched; author groups are off" << std::endl);
		return;
	}

	installed = true;
	LOG_INFO("(" << kTag << ") Author groups enabled in the SOURCE sort" << std::endl);

	SongSources::StartScan();
}

void SongSourceAuthorGroupsMod::OnDisabled(ModContext&) {
	if (!installed)
		return;

	if (patches.Rollback() != MemUtil::PatchResult::Original) {
		patches.Report(kTag);
		return;
	}

	patches.Reset();
	installed = false;
	LOG_INFO("(" << kTag << ") Author groups removed from the SOURCE sort" << std::endl);
}

static Framework::ModRegistrar<SongSourceAuthorGroupsMod> _songSourceAuthorGroupsModReg;
