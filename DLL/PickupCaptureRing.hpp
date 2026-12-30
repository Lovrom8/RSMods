#pragma once

// Player one's raw mono float capture, handed from the game's capture thread to the pickup worker. One producer and
// one consumer, no locks: Push never allocates, waits or logs, and drops what does not fit, counting it. Portable.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace PickupCapture {
	class Ring {
	public:
		// About 1.4 s at 48 kHz; the worker drains it every few milliseconds.
		static constexpr std::size_t kCapacity = 65536;

		// Capture thread only.
		void Push(std::span<const float> samples, std::uint32_t sampleRate) noexcept {
			if (samples.empty())
				return;

			if (sampleRate >= 8000u && sampleRate <= 192000u)
				sampleRate_.store(sampleRate, std::memory_order_relaxed);

			const std::uint32_t write = write_.load(std::memory_order_relaxed);
			const std::uint32_t read = read_.load(std::memory_order_acquire);
			const std::size_t used = static_cast<std::size_t>(write - read);
			const std::size_t room = kCapacity - (std::min)(used, kCapacity);
			const std::size_t count = (std::min)(samples.size(), room);
			if (count < samples.size())
				dropped_.fetch_add(static_cast<std::uint32_t>(samples.size() - count), std::memory_order_relaxed);
			if (!count)
				return;

			const std::size_t start = write & kMask;
			const std::size_t first = (std::min)(count, kCapacity - start);
			std::memcpy(samples_.data() + start, samples.data(), first * sizeof(float));
			std::memcpy(samples_.data(), samples.data() + first, (count - first) * sizeof(float));
			write_.store(write + static_cast<std::uint32_t>(count), std::memory_order_release);
		}

		// Worker only: moves up to out.size() of the oldest samples into out and returns how many.
		std::size_t Drain(std::span<float> out) noexcept {
			const std::uint32_t read = read_.load(std::memory_order_relaxed);
			const std::uint32_t write = write_.load(std::memory_order_acquire);
			const std::size_t count = (std::min)(static_cast<std::size_t>(write - read), out.size());
			if (!count)
				return 0;

			const std::size_t start = read & kMask;
			const std::size_t first = (std::min)(count, kCapacity - start);
			std::memcpy(out.data(), samples_.data() + start, first * sizeof(float));
			std::memcpy(out.data() + first, samples_.data(), (count - first) * sizeof(float));
			read_.store(read + static_cast<std::uint32_t>(count), std::memory_order_release);
			return count;
		}

		std::uint32_t SampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }

		// Samples Push could not fit, since construction. A change means the stream has a gap.
		std::uint32_t Dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

	private:
		static constexpr std::size_t kMask = kCapacity - 1;
		static_assert((kCapacity & kMask) == 0, "the capacity is a power of two");

		std::array<float, kCapacity> samples_{};
		std::atomic<std::uint32_t> write_{ 0 };
		std::atomic<std::uint32_t> read_{ 0 };
		std::atomic<std::uint32_t> sampleRate_{ 48000 };
		std::atomic<std::uint32_t> dropped_{ 0 };
	};
}
