#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <utility>

namespace MidiAsync {
	struct ShortMidiMessage {
		std::array<uint8_t, 3> data{};
		uint8_t length = 0;
		int seat = 0;
	};

	struct MidiOutCommand {
		static constexpr size_t kMaxDeviceNameLength = 63;

		int port = -1;
		int seat = -1;
		std::array<char, kMaxDeviceNameLength + 1> deviceName{};
		uint32_t packet = 0;

		void SetDeviceName(std::string_view name) noexcept {
			const size_t copyLen = std::min(name.size(), kMaxDeviceNameLength);
			for (size_t i = 0; i < copyLen; ++i)
				deviceName[i] = name[i];
			deviceName[copyLen] = '\0';
		}

		std::string_view DeviceNameView() const noexcept {
			size_t len = 0;
			while (len < kMaxDeviceNameLength && deviceName[len] != '\0')
				++len;

			return std::string_view(deviceName.data(), len);
		}
	};

	// Fixed-capacity ring buffer with an atomic empty fast-path.
	// PushDropOldest overwrites the oldest entry when full; TryPush fails closed without dropping.
	template<typename T, size_t Capacity>
	class BoundedRingBuffer {
		static_assert(Capacity > 0, "BoundedRingBuffer capacity must be positive");

	public:
		bool EmptyFast() const noexcept {
			return count.load(std::memory_order_acquire) == 0;
		}

		size_t Size() const noexcept {
			return count.load(std::memory_order_acquire);
		}

		bool TryPush(const T& item) {
			std::scoped_lock lock(mutex);
			if (size == Capacity)
				return false;

			buffer[tail] = item;
			tail = (tail + 1) % Capacity;
			++size;
			count.store(size, std::memory_order_release);
			return true;
		}

		void PushDropOldest(const T& item) {
			std::scoped_lock lock(mutex);
			if (size == Capacity) {
				head = (head + 1) % Capacity;
				--size;
				dropped.fetch_add(1, std::memory_order_relaxed);
			}

			buffer[tail] = item;
			tail = (tail + 1) % Capacity;
			++size;
			count.store(size, std::memory_order_release);
		}

		bool TryPop(T& out) {
			if (EmptyFast())
				return false;

			std::scoped_lock lock(mutex);
			if (size == 0)
				return false;

			out = buffer[head];
			head = (head + 1) % Capacity;
			--size;
			count.store(size, std::memory_order_release);
			return true;
		}

		template<typename Fn>
		size_t Drain(Fn&& fn, unsigned& outDropped) {
			if (EmptyFast() && dropped.load(std::memory_order_relaxed) == 0) {
				outDropped = 0;
				return 0;
			}

			std::array<T, Capacity> local{};
			size_t taken = 0;
			{
				std::scoped_lock lock(mutex);
				while (size > 0) {
					local[taken++] = buffer[head];
					head = (head + 1) % Capacity;
					--size;
				}
				count.store(0, std::memory_order_release);
				outDropped = dropped.exchange(0, std::memory_order_relaxed);
			}

			for (size_t i = 0; i < taken; ++i)
				fn(local[i]);

			return taken;
		}

		void Clear() {
			std::scoped_lock lock(mutex);
			head = 0;
			tail = 0;
			size = 0;
			count.store(0, std::memory_order_release);
			dropped.store(0, std::memory_order_relaxed);
		}

		unsigned TakeDropped() noexcept {
			return dropped.exchange(0, std::memory_order_relaxed);
		}

	private:
		mutable std::mutex mutex;
		std::array<T, Capacity> buffer{};
		size_t head = 0;
		size_t tail = 0;
		size_t size = 0;
		std::atomic<size_t> count{ 0 };
		std::atomic<unsigned> dropped{ 0 };
	};

	// Coalesces desired MIDI input port updates via a monotonic generation counter.
	class PortGenerationCoalescer {
	public:
		bool SetDesiredPorts(std::array<int, 2> ports) noexcept {
			if (ports == desiredPorts)
				return false;

			desiredPorts = ports;
			++generation;
			return true;
		}

		bool HasPendingUpdate(uint64_t appliedGeneration) const noexcept {
			return generation != appliedGeneration;
		}

		std::pair<std::array<int, 2>, uint64_t> Snapshot() const noexcept {
			return { desiredPorts, generation };
		}

		uint64_t Generation() const noexcept {
			return generation;
		}

	private:
		std::array<int, 2> desiredPorts{ -1, -1 };
		uint64_t generation = 0;
	};

	// Tracks per-seat worker output failures so MainThread can reset stale tuned state.
	class SeatFailureTracker {
	public:
		static constexpr int kMaxSeats = 32;

		void RecordFailure(int seat) noexcept {
			if (seat < 0 || seat >= kMaxSeats)
				return;

			mask.fetch_or(1u << static_cast<unsigned>(seat), std::memory_order_release);
		}

		bool ConsumeFailure(int seat) noexcept {
			if (seat < 0 || seat >= kMaxSeats)
				return false;

			const uint32_t bit = 1u << static_cast<unsigned>(seat);
			return (mask.fetch_and(~bit, std::memory_order_acq_rel) & bit) != 0;
		}

		void Clear() noexcept {
			mask.store(0, std::memory_order_release);
		}

	private:
		std::atomic<uint32_t> mask{ 0 };
	};
}
