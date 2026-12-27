#pragma once

#include "TuningSortPolicy.hpp"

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

	// Called before the game's sort key function, while the tuning is still alive: 0 for a row the other mod leaves
	// alone, else an opaque value for Adjust. The other mod reads the tuning here because the game's function releases it.
	using RsxrSortClassifyFn = std::uint32_t(TUNING_SORT_CDECL*)(const void* tuning);

	// Called after the game's function, only for a row Classify answered for: the sum to use, at or above the stock
	// limit and below 0x01000000, or gameSum unchanged.
	using RsxrSortAdjustFn = std::int32_t(TUNING_SORT_CDECL*)(std::uint32_t classification, std::int32_t gameSum);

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
