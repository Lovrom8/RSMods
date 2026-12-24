// The calls refused on other threads, on their way to MainThread's log.
#include "Framework/RefusedCalls.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

using Framework::RefusedCalls;

namespace {
	std::array<char, 128> g_places;

	std::vector<std::string> TakeNew(RefusedCalls& calls) {
		std::vector<std::string> taken;
		calls.TakeNew([&](const char* function, const void* caller) {
			taken.push_back(function + std::string("@") + std::to_string(static_cast<const char*>(caller) - g_places.data()));
		});
		return taken;
	}
}

TEST(RefusedCalls, HandsOverEachCallOnce) {
	RefusedCalls calls;
	EXPECT_TRUE(TakeNew(calls).empty());

	calls.Add("hud.set", &g_places[1]);
	calls.Add("hud.set", &g_places[1]);
	calls.Add("hud.set", &g_places[2]);
	EXPECT_EQ(TakeNew(calls), (std::vector<std::string>{ "hud.set@1", "hud.set@2" }));

	calls.Add("hud.set", &g_places[1]);
	EXPECT_TRUE(TakeNew(calls).empty());
}

TEST(RefusedCalls, TellsFunctionsCalledFromOnePlaceApart) {
	RefusedCalls calls;
	calls.Add("hud.set", &g_places[1]);
	calls.Add("game.song", &g_places[1]);
	EXPECT_EQ(TakeNew(calls), (std::vector<std::string>{ "hud.set@1", "game.song@1" }));
}

TEST(RefusedCalls, LeavesOutWhatDoesNotFit) {
	RefusedCalls calls;
	for (const char& place : g_places)
		calls.Add("hud.set", &place);
	EXPECT_EQ(TakeNew(calls).size(), RefusedCalls::kMost);
}

TEST(RefusedCalls, LosesNoneThatThreadsAddTogether) {
	constexpr std::size_t kThreads = 4;
	constexpr std::size_t kEach = RefusedCalls::kMost / kThreads;
	RefusedCalls calls;
	std::atomic<std::size_t> running{ kThreads };
	std::vector<std::thread> threads;
	for (std::size_t thread = 0; thread < kThreads; ++thread) {
		threads.emplace_back([&, thread] {
			for (std::size_t i = 0; i < kEach; ++i)
				calls.Add("hud.set", &g_places[thread * kEach + i]);
			--running;
		});
	}

	// MainThread takes them while they are still being added.
	std::vector<std::string> taken;
	const auto takeMore = [&] {
		const std::vector<std::string> more = TakeNew(calls);
		taken.insert(taken.end(), more.begin(), more.end());
	};
	while (running > 0)
		takeMore();
	for (std::thread& thread : threads)
		thread.join();
	takeMore();

	std::ranges::sort(taken);
	EXPECT_EQ(taken.size(), RefusedCalls::kMost);
	EXPECT_EQ(std::ranges::adjacent_find(taken), taken.end());
}
