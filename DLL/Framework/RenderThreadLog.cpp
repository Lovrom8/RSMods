#include "RenderThreadLog.hpp"

#include <cstdio>

namespace Framework {
	RenderThreadLog::RenderThreadLog() {
		for (size_t i = 0; i < kSlots; i++)
			slots[i].sequence.store(i, std::memory_order_relaxed);
	}

	bool RenderThreadLog::Write(const char* owner, const char* format, ...) {
		va_list arguments;
		va_start(arguments, format);
		const bool written = WriteV(owner, format, arguments);
		va_end(arguments);

		return written;
	}

	bool RenderThreadLog::WriteV(const char* owner, const char* format, va_list arguments) {
		// Claim the next slot; a slot still holding an unread line means the queue is full.
		size_t position = writePosition.load(std::memory_order_relaxed);
		Slot* slot = nullptr;
		for (;;) {
			slot = &slots[position % kSlots];
			const size_t sequence = slot->sequence.load(std::memory_order_acquire);
			const bool free = sequence == position;
			const bool full = sequence < position;
			if (full)
				return false;

			if (free && writePosition.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
				break;

			if (!free)
				position = writePosition.load(std::memory_order_relaxed);
		}

		slot->owner = owner;
		vsnprintf(slot->text.data(), slot->text.size(), format, arguments);

		slot->sequence.store(position + 1, std::memory_order_release);
		return true;
	}

	RenderThreadLog& RenderLog() {
		static RenderThreadLog instance;

		return instance;
	}
}
