#pragma once

#include "TuningSortPolicy.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// The portable framework tests include this header, and only MSVC knows __cdecl.
#if defined(_MSC_VER)
#define TUNING_SORT_CDECL __cdecl
#else
#define TUNING_SORT_CDECL
#endif

// The C ABI between RSMods' tuning sort and RSXR, version 1. Each tree declares the structs itself; there is no shared
// header, so the sizes and offsets are pinned here.
namespace TuningSortInterface {
	inline constexpr std::uint32_t kVersion = 1;

	// Bit 0 of RsmodsTuningSortInfo::flags: RSMods owns the sort key entry's hook, so another mod registers an
	// adjuster instead of hooking the entry itself.
	inline constexpr std::uint32_t kOwnsSortEntry = 1;

	// What xinput1_3.dll's GetTuningSortInfo returns: a static, read-only struct. Only flags changes, once, from 0 to
	// kOwnsSortEntry after the hook is committed.
	struct RsmodsTuningSortInfo {
		std::uint32_t size;
		std::uint32_t version;
		std::int32_t stockSumLimit;
		std::uint32_t flags;
	};

	static_assert(sizeof(RsmodsTuningSortInfo) == 16);
	static_assert(offsetof(RsmodsTuningSortInfo, version) == 4);
	static_assert(offsetof(RsmodsTuningSortInfo, stockSumLimit) == 8);
	static_assert(offsetof(RsmodsTuningSortInfo, flags) == 12);

	// What dinput8.dll's rsxr_get_tuning_sort_info returns: RSXR's static struct, read once at install.
	struct RsxrTuningSortInfo {
		std::uint32_t size;
		std::uint32_t version;
		std::uint32_t entryJumpTarget;
		std::int32_t movedSumFloor;
	};

	static_assert(sizeof(RsxrTuningSortInfo) == 16);
	static_assert(offsetof(RsxrTuningSortInfo, version) == 4);
	static_assert(offsetof(RsxrTuningSortInfo, entryJumpTarget) == 8);
	static_assert(offsetof(RsxrTuningSortInfo, movedSumFloor) == 12);

	// Called before the game's sort key function, while the tuning is still alive: 0 for a row the other mod leaves
	// alone, else an opaque value for Adjust. The other mod reads the tuning here because the game's function releases it.
	using RsxrSortClassifyFn = std::uint32_t(TUNING_SORT_CDECL*)(const void* tuning);

	// Called after the game's function, only for a row Classify answered for: the sum to use, at or above the stock
	// limit and below 0x01000000, or gameSum unchanged.
	using RsxrSortAdjustFn = std::int32_t(TUNING_SORT_CDECL*)(std::uint32_t classification, std::int32_t gameSum);

	// How the sort key entry looks when the hook is installed: untouched, hooked by an RSXR that vouches for its
	// jump, or anything else.
	enum class SortEntry { Stock, Chained, Unknown };

	inline constexpr std::size_t kEntryBytes = 22;
	using EntryBytes = std::array<unsigned char, kEntryBytes>;

	inline constexpr std::array<unsigned char, 6> kStockPrologue = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x68 };
	inline constexpr std::size_t kJumpBytes = 5;
	inline constexpr std::size_t kTailStart = 6;

	// Bytes 6 to 21 of the game's function, which RSXR's jump leaves alone: A1 ?? ?? ?? ?? 33 C5 89 45 F8 8B 4D 08 8B
	// 45 0C. The four bytes after A1 are the security cookie's address, which Learn & Play relocates.
	inline constexpr std::array<unsigned char, kEntryBytes - kTailStart> kTail = {
		0xA1, 0x00, 0x00, 0x00, 0x00, 0x33, 0xC5, 0x89, 0x45, 0xF8, 0x8B, 0x4D, 0x08, 0x8B, 0x45, 0x0C };
	inline constexpr std::size_t kTailAddressFirst = 1;
	inline constexpr std::size_t kTailAddressLast = 4;

	constexpr bool IsStockPrologue(const EntryBytes& bytes) {
		for (std::size_t i = 0; i < kStockPrologue.size(); ++i) {
			if (bytes[i] != kStockPrologue[i])
				return false;
		}

		return true;
	}

	// RSXR's struct counts only when it is a version 1 or later layout, names the jump, and promises sums above ours.
	constexpr bool IsUsableRsxrInfo(const RsxrTuningSortInfo* info) {
		return info && info->size >= sizeof(RsxrTuningSortInfo) && info->version == kVersion
			&& info->entryJumpTarget != 0 && info->movedSumFloor >= TuningSortPolicy::kLargestStockSum;
	}

	// A near jump (E9) at the entry whose target is exactly the one RSXR declared.
	constexpr bool JumpsTo(const EntryBytes& bytes, std::uintptr_t entryAddress, std::uint32_t target) {
		if (bytes[0] != 0xE9)
			return false;

		const std::uint32_t relative = static_cast<std::uint32_t>(bytes[1]) | static_cast<std::uint32_t>(bytes[2]) << 8
			| static_cast<std::uint32_t>(bytes[3]) << 16 | static_cast<std::uint32_t>(bytes[4]) << 24;
		const std::uint32_t resolved = static_cast<std::uint32_t>(entryAddress) + kJumpBytes + relative;
		return resolved == target;
	}

	constexpr bool TailIsTheGames(const EntryBytes& bytes) {
		for (std::size_t i = 0; i < kTail.size(); ++i) {
			const bool address = i >= kTailAddressFirst && i <= kTailAddressLast;
			if (!address && bytes[kTailStart + i] != kTail[i])
				return false;
		}

		return true;
	}

	// An entry we may redirect the callers of: the game's own, or RSXR's jump when RSXR's export vouches for it. A jump
	// nobody vouches for stays unknown.
	constexpr SortEntry ClassifySortEntry(const EntryBytes& bytes, std::uintptr_t entryAddress,
		const RsxrTuningSortInfo* info) {
		if (IsStockPrologue(bytes))
			return SortEntry::Stock;

		const bool vouched = IsUsableRsxrInfo(info) && JumpsTo(bytes, entryAddress, info->entryJumpTarget);
		if (vouched && TailIsTheGames(bytes))
			return SortEntry::Chained;

		return SortEntry::Unknown;
	}

	// The registered adjuster and the flag that lets one register. Every method is a lock-free read or write, so the
	// sort hook can call it from any thread.
	class AdjusterRegistry {
	public:
		// Marks the entry as RSMods' to hook; a registration before this is refused.
		void SetOwnsEntry() noexcept { ownsEntry_.store(true, std::memory_order_release); }

		// 1 when taken, 0 when refused: a wrong version, a null function, no hook of ours, or one already taken.
		std::int32_t Register(std::uint32_t version, RsxrSortClassifyFn classify, RsxrSortAdjustFn adjust) noexcept {
			const bool acceptable = version == kVersion && classify && adjust
				&& ownsEntry_.load(std::memory_order_acquire);
			if (!acceptable)
				return 0;

			int expected = kEmpty;
			if (!state_.compare_exchange_strong(expected, kFilling, std::memory_order_acq_rel))
				return 0;

			classify_ = classify;
			adjust_ = adjust;
			state_.store(kTaken, std::memory_order_release);
			return 1;
		}

		std::uint32_t Classify(const void* tuning) const noexcept {
			if (state_.load(std::memory_order_acquire) != kTaken)
				return 0;

			return classify_(tuning);
		}

		// An answer below the stock limit is not a move, so the game's sum stays.
		std::int32_t Adjust(std::uint32_t classification, std::int32_t gameSum) const noexcept {
			if (classification == 0 || state_.load(std::memory_order_acquire) != kTaken)
				return gameSum;

			const std::int32_t adjusted = adjust_(classification, gameSum);
			return TuningSortPolicy::IsStockSum(adjusted) ? gameSum : adjusted;
		}

	private:
		static constexpr int kEmpty = 0;
		static constexpr int kFilling = 1;
		static constexpr int kTaken = 2;

		std::atomic<bool> ownsEntry_{ false };
		std::atomic<int> state_{ kEmpty };
		RsxrSortClassifyFn classify_ = nullptr;
		RsxrSortAdjustFn adjust_ = nullptr;
	};
}

#undef TUNING_SORT_CDECL
