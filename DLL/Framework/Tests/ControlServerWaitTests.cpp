#include "../../CC/ControlServerWait.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <stop_token>
#include <thread>

using namespace std::chrono_literals;

namespace {
	constexpr std::size_t kWaiterCount = 4;
	constexpr auto kStressDuration = 3s;
	constexpr auto kTimeout = 5s;

	[[noreturn]] void FailOnTimeout(const char* message) {
		std::printf("FAIL: %s\n", message);
		std::fflush(stdout);
		std::_Exit(1);
	}

	void RequestReconnect(CrowdControl::Waits::ReconnectSignal& signal) {
		signal.Signal();
	}
}

int main() {
	std::array<CrowdControl::Waits::StopAwareWait, kWaiterCount> timedWaits{};
	std::array<std::atomic<std::uint64_t>, kWaiterCount> timedWakeCounts{};
	CrowdControl::Waits::ReconnectSignal reconnectSignal;
	std::atomic<std::uint64_t> reconnectWakeCount{};
	std::stop_source stopSource;
	std::mutex progressMutex;
	std::condition_variable progressChanged;
	std::size_t readyCount = 0;
	std::size_t completedCount = 0;
	std::array<std::thread, kWaiterCount + 1> waiters{};

	const auto markReady = [&] {
		{
			std::lock_guard lock(progressMutex);
			++readyCount;
		}
		progressChanged.notify_all();
	};
	const auto markCompleted = [&] {
		{
			std::lock_guard lock(progressMutex);
			++completedCount;
		}
		progressChanged.notify_all();
	};

	for (std::size_t index = 0; index < kWaiterCount; ++index) {
		waiters[index] = std::thread([&, index] {
			markReady();
			while (!stopSource.stop_requested()) {
				if (timedWaits[index].WaitFor(stopSource.get_token(), 5ms))
					break;

				timedWakeCounts[index].fetch_add(1, std::memory_order_relaxed);
			}
			markCompleted();
		});
	}

	waiters.back() = std::thread([&] {
		markReady();
		auto observed = reconnectSignal.Current();
		while (!stopSource.stop_requested()) {
			reconnectSignal.Wait(stopSource.get_token(), observed);
			const auto current = reconnectSignal.Current();
			if (current != observed)
				reconnectWakeCount.fetch_add(current - observed, std::memory_order_relaxed);
			observed = current;
		}
		markCompleted();
	});

	{
		std::unique_lock lock(progressMutex);
		if (!progressChanged.wait_for(lock, 2s, [&] { return readyCount == waiters.size(); }))
			FailOnTimeout("waiters did not start");
	}

	std::uint64_t reconnectRequests = 0;
	const auto stressEnd = std::chrono::steady_clock::now() + kStressDuration;
	while (std::chrono::steady_clock::now() < stressEnd) {
		RequestReconnect(reconnectSignal);
		++reconnectRequests;
		std::this_thread::sleep_for(1ms);
	}

	stopSource.request_stop();
	{
		std::unique_lock lock(progressMutex);
		if (!progressChanged.wait_for(lock, kTimeout, [&] { return completedCount == waiters.size(); }))
			FailOnTimeout("waiters did not exit before the timeout");
	}

	for (auto& waiter : waiters)
		waiter.join();

	std::uint64_t timedWakeCount = 0;
	for (const auto& count : timedWakeCounts)
		timedWakeCount += count.load(std::memory_order_relaxed);

	if (reconnectRequests == 0 || reconnectWakeCount.load(std::memory_order_relaxed) == 0 || timedWakeCount == 0) {
		std::puts("FAIL: stress loop did not exercise every wait path");
		return 1;
	}

	std::printf("Reconnect stress passed: %llu requests, %llu reconnect wakes, %llu timed wakes\n",
		static_cast<unsigned long long>(reconnectRequests),
		static_cast<unsigned long long>(reconnectWakeCount.load(std::memory_order_relaxed)),
		static_cast<unsigned long long>(timedWakeCount));
	return 0;
}
