#include "../stdafx.h"
#include "ExtraSongLists.hpp"
#include "../SitePatchGroup.hpp"
#include "../VersioningStruct.h"

#include <algorithm>
#include <memory>

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;
	// Installed once from MainThread and kept for the process lifetime.
	std::vector<std::unique_ptr<PatchedSiteGroup>> retainedSiteGroups;

	// Song list service +0x10 is the song lists object, whose +0x0C is the array of lists. The array's
	// vtable +0x78 returns its element count (thiscall, no arguments). The same in both builds.
	constexpr unsigned int kServiceRootOffset = 0x10;
	constexpr unsigned int kRootSongListsOffset = 0x0C;
	constexpr unsigned int kArrayCountSlot = 0x78;

	// 0 is All Songs, 1 Favorites, 2 Song List 1.
	constexpr unsigned int kFirstSongListId = 2;
	constexpr unsigned int kStockOptionCount = 8;
	// All Songs, Favorites and the GUI's 20 song lists.
	constexpr unsigned int kMaxOptionCount = 22;

	using ArrayCountFn = unsigned int(__thiscall*)(uintptr_t array);

	// Number of song lists in the loaded profile, or -1 when there is none to read.
	int SongListCount() {
		uintptr_t service = 0;
		uintptr_t root = 0;
		uintptr_t songLists = 0;
		uintptr_t vtable = 0;
		uintptr_t countFn = 0;
		if (!MemUtil::TryRead(Offsets::ptr_songListService.GetValue(), service) || !service)
			return -1;
		if (!MemUtil::TryRead(service + kServiceRootOffset, root) || !root)
			return -1;
		if (!MemUtil::TryRead(root + kRootSongListsOffset, songLists) || !songLists)
			return -1;
		if (!MemUtil::TryRead(songLists, vtable) || !vtable)
			return -1;
		if (!MemUtil::TryRead(vtable + kArrayCountSlot, countFn) || !countFn)
			return -1;

		return static_cast<int>(reinterpret_cast<ArrayCountFn>(countFn)(songLists));
	}

	unsigned int __cdecl OptionCount() {
		const int songLists = SongListCount();
		if (songLists < 0)
			return kStockOptionCount;

		const unsigned int options = kFirstSongListId + static_cast<unsigned int>(songLists);
		return std::clamp(options, kStockOptionCount, kMaxOptionCount);
	}

	// Whether a Non-Stop Play id above the stock range names a song list the profile has.
	int __stdcall IsUsableExtraSongList(unsigned int id) {
		const int songLists = SongListCount();
		return songLists >= 0 && id - kFirstSongListId < static_cast<unsigned int>(songLists);
	}

	// Replaces "inc ebx; cmp ebx, 8; jb top" in the loop that pushes the option ids.
	void __declspec(naked) OptionIdsLoopHook() {
		__asm {
			inc ebx
			push eax
			push ecx
			push edx
			call OptionCount
			cmp ebx, eax
			// pop leaves the flags alone.
			pop edx
			pop ecx
			pop eax
			jb NextId

			push offset Offsets::ptr_nspSongListIdsLoopExit
			jmp MemUtil::JumpToVersioned

		NextId:
			push offset Offsets::ptr_nspSongListIdsLoopTop
			jmp MemUtil::JumpToVersioned
		}
	}

	// Replaces "mov ecx, [ebp-60h]; inc ecx; mov [ebp-60h], ecx; cmp ecx, 8; jnz top" in the loop that
	// labels each option. The game's labeling call already names any list.
	void __declspec(naked) OptionLabelsLoopHook() {
		__asm {
			mov ecx, [ebp - 0x60]
			inc ecx
			mov [ebp - 0x60], ecx
			push eax
			push edx
			push ecx
			call OptionCount
			pop ecx
			cmp ecx, eax
			pop edx
			pop eax
			jb NextLabel

			push offset Offsets::ptr_nspSongListLabelsLoopExit
			jmp MemUtil::JumpToVersioned

		NextLabel:
			push offset Offsets::ptr_nspSongListLabelsLoopTop
			jmp MemUtil::JumpToVersioned
		}
	}

	// Replaces "cmp eax, 7; ja empty" in the pool builder; EAX is the chosen id. 0 and 1 keep the jump
	// table, 2 to 7 go where the table sends them, higher ids too when the list exists, and anything else
	// still gets the empty pool. The 7 is a literal: inline asm would read a named constant as memory.
	void __declspec(naked) PoolSongListHook() {
		__asm {
			cmp eax, 1
			jbe UseTable
			cmp eax, 7
			jbe UseSongList

			push eax
			push ecx
			push edx
			push eax
			call IsUsableExtraSongList
			test eax, eax
			pop edx
			pop ecx
			pop eax
			jz UseEmptyPool

		UseSongList:
			push offset Offsets::ptr_nspPoolSongList
			jmp MemUtil::JumpToVersioned

		UseTable:
			push offset Offsets::ptr_nspPoolDispatch
			jmp MemUtil::JumpToVersioned

		UseEmptyPool:
			push offset Offsets::ptr_nspPoolEmpty
			jmp MemUtil::JumpToVersioned
		}
	}

	// A site whose whole original instructions are replaced by a jump to hook, the same bytes in both builds.
	template <std::size_t Size>
	SiteDescriptor<Size> JumpSite(const char* name, std::uintptr_t address, void (*hook)(),
		const BytePattern<Size>& original) {
		std::array<std::uint8_t, Size> jump{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(hook), jump))
			address = 0;
		return MakeSite(name, address, VersionedPattern<Size>{ original, original }, jump);
	}
}

void ExtraSongLists::Install() {
	const auto ids = JumpSite("option ids loop", Offsets::ptr_nspSongListIdsLoop.GetValue(), &OptionIdsLoopHook,
		ExactPattern(MakeBytes(0x43, 0x83, 0xFB, 0x08, 0x72, 0xD8)));
	const auto labels = JumpSite("option labels loop", Offsets::ptr_nspSongListLabelsLoop.GetValue(), &OptionLabelsLoopHook,
		ExactPattern(MakeBytes(0x8B, 0x4D, 0xA0, 0x41, 0x89, 0x4D, 0xA0, 0x83, 0xF9, 0x08, 0x0F, 0x85, 0x8A, 0xFE, 0xFF, 0xFF)));
	const auto pool = JumpSite("pool switch", Offsets::ptr_nspPoolSongListSwitch.GetValue(), &PoolSongListHook,
		ExactPattern(MakeBytes(0x83, 0xF8, 0x07, 0x0F, 0x87, 0x94, 0x01, 0x00, 0x00)));
	SitePatch::InstallRetained(retainedSiteGroups, "SONG LISTS", "Non-Stop Play extra song lists",
		CaptureSites(ReadSite, ids, labels, pool));
}
