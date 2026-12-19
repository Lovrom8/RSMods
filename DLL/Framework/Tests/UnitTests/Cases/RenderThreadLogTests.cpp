#include "Framework/RenderThreadLog.hpp"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

using Framework::RenderThreadLog;

namespace {
	std::vector<std::string> DrainAll(RenderThreadLog& log) {
		std::vector<std::string> lines;
		log.Drain([&](const char* owner, const char* text) {
			lines.push_back(std::string(owner) + ": " + text);
		});

		return lines;
	}
}

TEST(RenderThreadLog, LinesComeOutInOrder) {
	RenderThreadLog log;
	log.Write("A", "first %d", 1);
	log.Write("B", "second %s", "line");

	const auto lines = DrainAll(log);
	EXPECT_TRUE(lines.size() == 2) << "two lines drained";
	EXPECT_TRUE(lines.size() == 2 && lines[0] == "A: first 1") << "first line formatted";
	EXPECT_TRUE(lines.size() == 2 && lines[1] == "B: second line") << "second line keeps its owner";
	EXPECT_TRUE(DrainAll(log).empty()) << "nothing left after a drain";
}

TEST(RenderThreadLog, FullQueueDropsLines) {
	RenderThreadLog log;
	for (size_t i = 0; i < RenderThreadLog::kSlots; i++)
		log.Write("A", "%u", static_cast<unsigned int>(i));

	EXPECT_TRUE(!log.Write("A", "dropped")) << "write past capacity is dropped";
	EXPECT_TRUE(DrainAll(log).size() == RenderThreadLog::kSlots) << "every slot drained";
	EXPECT_TRUE(log.Write("A", "again") && DrainAll(log).size() == 1) << "slots reused after a drain";
}

TEST(RenderThreadLog, LongLinesAreCut) {
	RenderThreadLog log;
	const std::string longText(RenderThreadLog::kLineLength * 2, 'x');
	log.Write("A", "%s", longText.c_str());

	const auto lines = DrainAll(log);
	EXPECT_TRUE(lines.size() == 1 && lines[0].size() == 3 + RenderThreadLog::kLineLength - 1) << "long line cut to the slot";
}

// Joins every thread it starts before it returns.
TEST(RenderThreadLog, ConcurrentWritersLoseNothingThatFits) {
	RenderThreadLog log;
	constexpr int kThreads = 4;
	constexpr int kPerThread = 1000;
	std::atomic<int> accepted{ 0 };
	size_t drained = 0;

	std::vector<std::thread> writers;
	for (int t = 0; t < kThreads; t++) {
		writers.emplace_back([&] {
			for (int i = 0; i < kPerThread; i++) {
				if (log.Write("W", "%d", i))
					accepted++;
			}
		});
	}

	std::atomic<bool> done{ false };
	std::thread reader([&] {
		while (!done.load())
			drained += DrainAll(log).size();
	});

	for (auto& writer : writers)
		writer.join();
	done = true;
	reader.join();
	drained += DrainAll(log).size();

	EXPECT_TRUE(drained == static_cast<size_t>(accepted.load())) << "every accepted line drained once";
}
