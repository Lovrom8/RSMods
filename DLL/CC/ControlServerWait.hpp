#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <stop_token>

namespace CrowdControl::Waits {
	class StopAwareWait {
	public:
		bool WaitFor(std::stop_token stop, std::chrono::milliseconds duration) {
			// The callback is destroyed after the lock, so it cannot wait on a held mutex.
			std::stop_callback wakeOnStop(stop, [this] {
				std::lock_guard lock(mutex_);
				condition_.notify_all();
			});

			std::unique_lock lock(mutex_);
			condition_.wait_for(lock, duration, [&stop] { return stop.stop_requested(); });
			return stop.stop_requested();
		}

	private:
		std::mutex mutex_;
		std::condition_variable condition_;
	};

	class ReconnectSignal {
	public:
		using Generation = std::uint64_t;

		Generation Current() const noexcept {
			return generation_.load(std::memory_order_acquire);
		}

		void Signal() noexcept {
			generation_.fetch_add(1, std::memory_order_release);
			generation_.notify_all();
		}

		void Wait(std::stop_token stop, Generation observed) noexcept {
			std::stop_callback wakeOnStop(stop, [this] { Signal(); });
			while (!stop.stop_requested()) {
				if (generation_.load(std::memory_order_acquire) != observed)
					return;

				generation_.wait(observed, std::memory_order_acquire);
			}
		}

	private:
		std::atomic<Generation> generation_{};
	};
}
