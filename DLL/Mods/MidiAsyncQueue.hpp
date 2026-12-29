#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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
		uint64_t attemptGeneration = 0;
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

	// Keeps retired players until their revert commands have been queued.
	template<typename Player>
	class RevertRetryQueue {
	public:
		void Add(Player&& player) {
			pending.push_back(std::move(player));
		}

		template<typename Retry>
		void RetryPending(Retry&& retry) {
			for (auto& player : pending)
				retry(player);

			std::erase_if(pending, [](const Player& player) { return !player.tuned; });
		}

		bool Empty() const noexcept {
			return pending.empty();
		}

		bool CanClose(bool outputQueueEmpty) const noexcept {
			return pending.empty() && outputQueueEmpty;
		}

	private:
		std::vector<Player> pending;
	};

	// A failed worker launch can be retried by the next request.
	template<typename Launch>
	bool TryStartWorker(bool& started, Launch&& launch) noexcept {
		if (started)
			return true;

		try {
			std::forward<Launch>(launch)();
		}
		catch (const std::system_error&) {
			return false;
		}

		started = true;
		return true;
	}

	// Tracks the newest failed tuning attempt for each seat.
	class SeatFailureTracker {
	public:
		static constexpr int kMaxSeats = 32;

		void RecordFailure(int seat, uint64_t generation) noexcept {
			if (seat < 0 || seat >= kMaxSeats || generation == 0)
				return;

			auto& failed = generations[static_cast<size_t>(seat)];
			uint64_t previous = failed.load(std::memory_order_relaxed);
			while (previous < generation && !failed.compare_exchange_weak(previous, generation,
				std::memory_order_release, std::memory_order_relaxed)) {
			}
		}

		bool ConsumeFailure(int seat, uint64_t generation) noexcept {
			if (seat < 0 || seat >= kMaxSeats)
				return false;

			return generations[static_cast<size_t>(seat)].exchange(0, std::memory_order_acq_rel)
				== generation && generation != 0;
		}

		void Clear() noexcept {
			for (auto& generation : generations)
				generation.store(0, std::memory_order_release);
		}

	private:
		std::array<std::atomic<uint64_t>, kMaxSeats> generations{};
	};
}
