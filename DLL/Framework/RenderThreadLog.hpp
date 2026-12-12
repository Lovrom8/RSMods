#pragma once

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstddef>

namespace Framework {
	// Log lines from threads that must not allocate, log or lock, such as the render thread or a hook.
	// A writer formats into one of a fixed set of slots; MainThread writes the lines out on its tick.
	// Bounded multi-producer, single-consumer queue: each slot's sequence number says whether it is
	// free for the next writer or holds a line for the reader. A line that finds every slot taken
	// is dropped.
	class RenderThreadLog {
	public:
		static constexpr size_t kSlots = 64;
		static constexpr size_t kLineLength = 512;

		RenderThreadLog();

		RenderThreadLog(const RenderThreadLog&) = delete;
		RenderThreadLog& operator=(const RenderThreadLog&) = delete;

		// Any thread. owner must be a string literal or otherwise outlive the line. Returns false when
		// the line was dropped because every slot is taken.
		bool Write(const char* owner, const char* format, ...);
		bool WriteV(const char* owner, const char* format, va_list arguments);

		// MainThread. Hands each waiting line to sink(owner, text), oldest first.
		template <typename Sink>
		void Drain(Sink&& sink);

	private:
		struct Slot {
			std::atomic<size_t> sequence{ 0 };
			const char* owner = nullptr;
			std::array<char, kLineLength> text{};
		};

		std::array<Slot, kSlots> slots;
		std::atomic<size_t> writePosition{ 0 };
		size_t readPosition = 0;
	};

	template <typename Sink>
	void RenderThreadLog::Drain(Sink&& sink) {
		for (;;) {
			Slot& slot = slots[readPosition % kSlots];
			const bool written = slot.sequence.load(std::memory_order_acquire) == readPosition + 1;
			if (!written)
				return;

			sink(slot.owner, slot.text.data());

			slot.sequence.store(readPosition + kSlots, std::memory_order_release);
			readPosition++;
		}
	}

	RenderThreadLog& RenderLog();
}
