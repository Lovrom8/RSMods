#include "../RenderThreadLog.hpp"

#include <iostream>
#include <string>
#include <thread>
#include <vector>

using Framework::RenderThreadLog;

namespace {
	int g_failures = 0;

	void Check(const std::string& name, bool ok) {
		if (ok) {
			std::cout << "[PASS] " << name << "\n";
		}
		else {
			std::cout << "[FAIL] " << name << "\n";
			++g_failures;
		}
	}

	std::vector<std::string> DrainAll(RenderThreadLog& log) {
		std::vector<std::string> lines;
		log.Drain([&](const char* owner, const char* text) {
			lines.push_back(std::string(owner) + ": " + text);
		});

		return lines;
	}

	void LinesComeOutInOrder() {
		RenderThreadLog log;
		log.Write("A", "first %d", 1);
		log.Write("B", "second %s", "line");

		const auto lines = DrainAll(log);
		Check("two lines drained", lines.size() == 2);
		Check("first line formatted", lines.size() == 2 && lines[0] == "A: first 1");
		Check("second line keeps its owner", lines.size() == 2 && lines[1] == "B: second line");
		Check("nothing left after a drain", DrainAll(log).empty());
	}

	void FullQueueDropsLines() {
		RenderThreadLog log;
		for (size_t i = 0; i < RenderThreadLog::kSlots; i++)
			log.Write("A", "%u", static_cast<unsigned int>(i));

		Check("write past capacity is dropped", !log.Write("A", "dropped"));
		Check("every slot drained", DrainAll(log).size() == RenderThreadLog::kSlots);
		Check("slots reused after a drain", log.Write("A", "again") && DrainAll(log).size() == 1);
	}

	void LongLinesAreCut() {
		RenderThreadLog log;
		const std::string longText(RenderThreadLog::kLineLength * 2, 'x');
		log.Write("A", "%s", longText.c_str());

		const auto lines = DrainAll(log);
		Check("long line cut to the slot", lines.size() == 1 && lines[0].size() == 3 + RenderThreadLog::kLineLength - 1);
	}

	void ConcurrentWritersLoseNothingThatFits() {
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

		Check("every accepted line drained once", drained == static_cast<size_t>(accepted.load()));
	}
}

int main() {
	LinesComeOutInOrder();
	FullQueueDropsLines();
	LongLinesAreCut();
	ConcurrentWritersLoseNothingThatFits();

	if (g_failures) {
		std::cout << g_failures << " failure(s)\n";
		return 1;
	}

	std::cout << "All RenderThreadLog tests passed\n";
	return 0;
}
