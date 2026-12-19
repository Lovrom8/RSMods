// Proxy.hpp needs the Windows types, so the case exists on Windows only. Every thread a case starts is
// joined before it returns.
#if defined(_WIN32)

#define NOMINMAX
#include <Windows.h>

#include "Proxy.hpp"

#include <atomic>
#include <thread>
#include <vector>

namespace {
	void ChecksParallelInitialization(bool loadResult, const char* name) {
		std::once_flag once;
		bool initialized = false;
		std::atomic<unsigned> attempts = 0;
		std::atomic<bool> inconsistent = false;
		std::vector<std::thread> callers;
		for (int i = 0; i < 8; ++i) {
			callers.emplace_back([&] {
				const bool result = Proxy::detail::InitializeOnce(once, initialized, [&] {
					attempts.fetch_add(1, std::memory_order_relaxed);
					std::this_thread::yield();
					return loadResult;
				});
				if (result != loadResult)
					inconsistent.store(true, std::memory_order_relaxed);
			});
		}
		for (auto& caller : callers)
			caller.join();

		EXPECT_TRUE(attempts.load(std::memory_order_relaxed) == 1
			&& !inconsistent.load(std::memory_order_relaxed) && initialized == loadResult) << name;
		EXPECT_TRUE(Proxy::detail::InitializeOnce(once, initialized, [&] {
			attempts.fetch_add(1, std::memory_order_relaxed);
			return !loadResult;
		}) == loadResult && attempts.load(std::memory_order_relaxed) == 1) << "later call reuses result";
	}
}

TEST(ProxyLazyLoad, ParallelFirstCallsInitializeOnce) {
	ChecksParallelInitialization(true, "parallel first calls initialize once");
}

TEST(ProxyLazyLoad, LoadFailureIsRemembered) {
	ChecksParallelInitialization(false, "load failure is remembered");
}

#endif
