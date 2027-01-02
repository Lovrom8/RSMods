#include "../stdafx.h"
#include "SongListSort.hpp"
#include "SongTitleTiesMod.hpp"

#include "../EngineString.hpp"

#include <atomic>
#include <bit>
#include <cstring>
#include <span>

namespace {
	using namespace SongListSort;
	using Framework::GameVersion::Site;

	constexpr size_t kSortCount = 12;

	using PointerBytes = std::array<unsigned char, sizeof(void*)>;

	// Set before a sort's branches are installed and never cleared, because a list thread can still be inside one
	// after its patch is rolled back.
	std::array<std::atomic<const Grouping*>, kSortCount> groupings{};

	// Where the two branches rejoin the game's own code.
	uintptr_t headingWritten = 0;
	uintptr_t headingNotNeeded = 0;
	uintptr_t rowTextDone = 0;

	// The game's string routines, so every string we hand back is built by its own allocator.
	uintptr_t constructFromCStr = 0;
	uintptr_t assignRange = 0;
	uintptr_t assignCopy = 0;
	uintptr_t destroyString = 0;

	// --- Writing the text ---

	void AssignHeading(uintptr_t destination, const char* text) {
		EngineString scratch{};
		void* slot = &scratch;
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
	}

	// assignRange takes its two arguments on the stack and cleans them itself.
	void AssignRowText(uintptr_t destination, const char* text) {
		const char* finish = text + strlen(text);
		const uintptr_t assign = assignRange;
		__asm {
			push finish
			push text
			mov eax, destination
			call assign
		}
	}

	// Returns 0 when song continues previous's group, so the list draws no heading.
	int __cdecl WriteHeading(uint32_t sort, uintptr_t song, uintptr_t previous, uintptr_t destination) {
		const Grouping* grouping = groupings[sort].load(std::memory_order_acquire);
		if (grouping->sameGroup(song, previous))
			return 0;

		Heading scratch{};
		AssignHeading(destination, grouping->heading(song, scratch));
		return 1;
	}

	void __cdecl WriteRowText(uint32_t sort, uintptr_t song, uintptr_t destination) {
		const Grouping* grouping = groupings[sort].load(std::memory_order_acquire);
		Heading scratch{};
		AssignRowText(destination, grouping->heading(song, scratch));
	}

	// --- The two display branches ---

	// Reached through the heading jump table, inside the frame of the game's heading check: ECX is the sort, ESI the song whose
	// heading is drawn, EAX the one before it and EDI the heading string. Only EBP and the stack matter to the
	// epilogues we rejoin, so the scratch registers are ours to use.
	__declspec(naked) void HeadingBranch() {
		__asm {
			push edi
			push eax
			push esi
			push ecx
			call WriteHeading
			add esp, 16
			test eax, eax
			jz same
			jmp dword ptr [headingWritten]
		same:
			jmp dword ptr [headingNotNeeded]
		}
	}

	// Reached through the row text jump table: EAX is the sort, ECX the song and the section string sits at
	// ESP+0x11C, so its address is taken before anything is pushed.
	__declspec(naked) void RowTextBranch() {
		__asm {
			lea edx, [esp + 0x11C]
			push edx
			push ecx
			push eax
			call WriteRowText
			add esp, 12
			jmp dword ptr [rowTextDone]
		}
	}

	// --- Where everything is ---

	// A pointer in one of the game's tables and the stock value it must hold before anything is written: a VA for
	// September 2022, an RVA for Learn & Play.
	struct PointerSlot {
		Site address;
		uintptr_t september2022Stock;
		uintptr_t learnAndPlayStock;
	};

	// The comparator, the heading branch and the row text branch, in that order.
	constexpr size_t kSlotsPerSort = 3;

	struct SortSlots {
		Sort sort;
		std::array<PointerSlot, kSlotsPerSort> slots;
	};

	constexpr SortSlots kSorts[] = {
		{ Sort::Artist, { {
			{ { "ARTIST comparator", 0x0119958C, 0x00D9953C }, 0x00729E10, 0x00306B90 },
			{ { "ARTIST heading branch", 0x00659370, 0x0025A190 }, 0x0065922C, 0x0025A04C },
			{ { "ARTIST row text branch", 0x00654BDC, 0x002559EC }, 0x00653C36, 0x00254A46 },
		} } },
		{ Sort::Source, { {
			{ { "SOURCE comparator", 0x011995F8, 0x00D995A8 }, 0x00576040, 0x00177670 },
			{ { "SOURCE heading branch", 0x00659394, 0x0025A1B4 }, 0x006591DF, 0x00259FFF },
			{ { "SOURCE row text branch", 0x00654C00, 0x00255A10 }, 0x006541AE, 0x00254FBE },
		} } },
	};

	const SortSlots* SlotsFor(Sort sort) {
		for (const SortSlots& entry : kSorts) {
			if (entry.sort == sort)
				return &entry;
		}

		return nullptr;
	}

	// The game code the branches call and rejoin. Checked but never written, so a moved epilogue or string routine
	// fails the install instead of sending the game to the wrong instruction.
	constexpr unsigned char kConstructBytes[] = { 0x8D, 0x46, 0x10, 0x89, 0x30, 0x89, 0x46, 0x14 };
	constexpr unsigned char kAssignRangeBytes[] = { 0x55, 0x8B, 0xEC, 0x51, 0x53, 0x8B, 0x5D, 0x0C };
	constexpr unsigned char kAssignCopyBytes[] = { 0x3B, 0xC6, 0x74, 0x16, 0x8B, 0x50, 0x10 };
	constexpr unsigned char kDestroyBytes[] = { 0x8B, 0x41, 0x14, 0x8D, 0x51, 0x10, 0x3B, 0xC2 };
	constexpr unsigned char kHeadingWrittenBytes[] = { 0xB0, 0x01, 0x5E, 0x8B, 0x4D, 0xFC };
	constexpr unsigned char kHeadingNotNeededBytes[] = { 0x8B, 0x4D, 0xFC, 0x33, 0xCD, 0x32, 0xC0, 0x5E };
	constexpr unsigned char kRowTextDoneBytes[] = { 0x8D, 0x94, 0x24, 0x34, 0x01, 0x00, 0x00 };

	struct CodeSite {
		Site site;
		std::span<const unsigned char> bytes;
		uintptr_t* address;
	};

	const CodeSite kCodeSites[] = {
		{ { "string from c-str", 0x004079A0, 0x000078F0 }, kConstructBytes, &constructFromCStr },
		{ { "string assign range", 0x00407840, 0x00007790 }, kAssignRangeBytes, &assignRange },
		{ { "heading string assign", 0x00407580, 0x000074D0 }, kAssignCopyBytes, &assignCopy },
		{ { "string destroy", 0x0085C810, 0x00555910 }, kDestroyBytes, &destroyString },
		{ { "heading written", 0x00659344, 0x0025A164 }, kHeadingWrittenBytes, &headingWritten },
		{ { "heading not needed", 0x00659357, 0x0025A177 }, kHeadingNotNeededBytes, &headingNotNeeded },
		{ { "row text done", 0x00653DD3, 0x00254BE3 }, kRowTextDoneBytes, &rowTextDone },
	};

	uintptr_t Checked(const char* logTag, const Site& site, std::span<const unsigned char> bytes) {
		return GameVersion::CheckedSite(logTag, site, bytes.data(), nullptr, bytes.size());
	}

	// Checks every site even after a mismatch, so the log names them all.
	bool FindGameCode(const char* logTag) {
		bool allFound = true;
		for (const CodeSite& code : kCodeSites) {
			*code.address = Checked(logTag, code.site, code.bytes);
			if (!*code.address)
				allFound = false;
		}

		return allFound;
	}

	// Once, because a sort that is already installed keeps using what the first call found.
	bool GameCodeFound(const char* logTag) {
		static const bool found = FindGameCode(logTag);
		return found;
	}

	// What the slot holds before a takeover: the game's pointer, or the tie-breaking comparator that replaced it.
	uintptr_t StockPointer(const PointerSlot& slot) {
		const uintptr_t stock = GameVersion::IsLearnAndPlay()
			? GameVersion::ModuleBase() + slot.learnAndPlayStock : slot.september2022Stock;

		return SongTitleTies::InstalledComparator(stock);
	}

	struct PointerPatch {
		uintptr_t address = 0;
		PointerBytes stock{};
		PointerBytes replacement{};
	};
	using PointerPatches = std::array<PointerPatch, kSlotsPerSort>;

	// Checks every slot even after a mismatch, so the log names them all.
	bool FindPointers(const Grouping& grouping, PointerPatches& found) {
		const SortSlots* target = SlotsFor(grouping.sort);
		if (!target)
			return false;

		const std::array<uintptr_t, kSlotsPerSort> replacements = {
			reinterpret_cast<uintptr_t>(grouping.comesBefore),
			reinterpret_cast<uintptr_t>(&HeadingBranch),
			reinterpret_cast<uintptr_t>(&RowTextBranch),
		};

		bool allFound = true;
		for (size_t i = 0; i < found.size(); ++i) {
			const PointerSlot& slot = target->slots[i];
			PointerPatch& patch = found[i];
			patch.stock = std::bit_cast<PointerBytes>(StockPointer(slot));
			patch.replacement = std::bit_cast<PointerBytes>(replacements[i]);

			patch.address = Checked(grouping.logTag, slot.address, patch.stock);
			if (!patch.address)
				allFound = false;
		}

		return allFound;
	}

	bool PreparePointers(const PointerPatches& pointers, MemUtil::PreparedPatchSet& patches) {
		std::array<MemUtil::PreparedPatchRequest, kSlotsPerSort> requests{};
		for (size_t i = 0; i < requests.size(); ++i) {
			requests[i].address = reinterpret_cast<LPVOID>(pointers[i].address);
			requests[i].kind = MemUtil::PreparedPatchKind::PointerStore;
			requests[i].expectedBytes = pointers[i].stock;
			requests[i].replacementBytes = pointers[i].replacement;
			requests[i].length = sizeof(void*);
		}

		return patches.Prepare(requests);
	}
}

namespace SongListSort {
	bool Takeover::Install(const Grouping& grouping) {
		// Nothing is written until everything we call, rejoin and overwrite matches.
		PointerPatches pointers{};
		const bool codeFound = GameCodeFound(grouping.logTag);
		const bool pointersFound = FindPointers(grouping, pointers);
		if (!codeFound || !pointersFound)
			return false;

		groupings[static_cast<size_t>(grouping.sort)].store(&grouping, std::memory_order_release);
		const bool prepared = PreparePointers(pointers, patches_);
		const MemUtil::PatchResult result = prepared ? patches_.Commit() : MemUtil::PatchResult::Original;
		if (result == MemUtil::PatchResult::Installed)
			return true;

		patches_.Report(grouping.logTag);

		// A partial rollback leaves our pointers live, so the mod still has to serve them.
		if (result == MemUtil::PatchResult::RollbackIncomplete)
			return true;

		patches_.Reset();
		return false;
	}

	bool Takeover::Remove(const Grouping& grouping) {
		if (patches_.Rollback() != MemUtil::PatchResult::Original) {
			patches_.Report(grouping.logTag);
			return false;
		}

		patches_.Reset();
		return true;
	}
}
