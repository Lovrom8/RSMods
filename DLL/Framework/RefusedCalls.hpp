#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace Framework {
	// Calls that were refused because they came from the wrong thread, kept until MainThread can log them. The same call
	// from the same place is kept once, so a plugin that makes it on every audio packet gets one line. Two threads making it
	// for the first time together may get two.
	class RefusedCalls {
	public:
		static constexpr std::size_t kMost = 64;

		// Any thread, an audio thread included: it doesn't allocate, lock or log. `function` has to outlive the game and
		// `caller` is the address the call returns to. Once kMost are kept, further ones are left out.
		void Add(const char* function, const void* caller) noexcept {
			for (Slot& slot : slots_) {
				const void* taken = nullptr;
				if (slot.caller.compare_exchange_strong(taken, caller)) {
					slot.function.store(function, std::memory_order_release);
					return;
				}
				if (taken == caller && slot.function.load(std::memory_order_acquire) == function)
					return;
			}
		}

		// MainThread. Hands each call it hasn't handed over yet to report(function, caller).
		template <typename Report>
		void TakeNew(Report&& report) {
			for (Slot& slot : slots_) {
				const char* function = slot.function.load(std::memory_order_acquire);
				if (!function || slot.taken)
					continue;

				slot.taken = true;
				report(function, slot.caller.load());
			}
		}

	private:
		struct Slot {
			std::atomic<const void*> caller{ nullptr };
			// Set last, so a slot with one is complete.
			std::atomic<const char*> function{ nullptr };
			// MainThread's own.
			bool taken = false;
		};

		std::array<Slot, kMost> slots_;
	};
}
