#pragma once

#include "../GameReads/NoteJudgedReads.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

// Carries judged notes from the game's thread to one reader without a lock or an allocation on either side.
class NoteJudgedQueue {
public:
	using NoteJudged = NoteJudgedReads::NoteJudged;
	static constexpr size_t kCapacity = 512;

	// Never waits: the note is dropped and counted when the queue is full or another thread is mid-push.
	void Push(const NoteJudged& note) {
		if (pushing_.test_and_set(std::memory_order_acquire)) {
			dropped_.fetch_add(1, std::memory_order_relaxed);
			return;
		}

		const size_t tail = tail_.load(std::memory_order_relaxed);
		const bool full = tail - head_.load(std::memory_order_acquire) == kCapacity;
		if (full) {
			dropped_.fetch_add(1, std::memory_order_relaxed);
		}
		else {
			notes_[tail % kCapacity] = note;
			tail_.store(tail + 1, std::memory_order_release);
		}

		pushing_.clear(std::memory_order_release);
	}

	// Call from one thread only.
	std::optional<NoteJudged> Pop() {
		const size_t head = head_.load(std::memory_order_relaxed);
		if (head == tail_.load(std::memory_order_acquire))
			return std::nullopt;

		const NoteJudged note = notes_[head % kCapacity];
		head_.store(head + 1, std::memory_order_release);
		return note;
	}

	// The notes dropped since the last call.
	size_t TakeDropped() { return dropped_.exchange(0, std::memory_order_relaxed); }

private:
	// Both indices only grow; a power of two keeps the slot right when they wrap.
	static_assert((kCapacity & (kCapacity - 1)) == 0);
	std::array<NoteJudged, kCapacity> notes_{};
	std::atomic<size_t> head_{ 0 };
	std::atomic<size_t> tail_{ 0 };
	std::atomic<size_t> dropped_{ 0 };
	std::atomic_flag pushing_ = ATOMIC_FLAG_INIT;
};
