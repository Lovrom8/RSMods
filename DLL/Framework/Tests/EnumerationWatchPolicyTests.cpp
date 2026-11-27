#include "../../Mods/EnumerationWatchPolicy.hpp"

#include <chrono>
#include <iostream>

namespace {
	int failures = 0;

	void Check(bool condition, const char* what) {
		if (!condition) {
			++failures;
			std::cerr << "FAIL: " << what << "\n";
		}
	}
}

int main() {
	using namespace std::chrono_literals;
	using EnumerationWatchPolicy::Clock;
	using EnumerationWatchPolicy::IsRelevantChange;
	using EnumerationWatchPolicy::IsSettled;

	Check(IsRelevantChange(L"custom.PSARC", false), "case-insensitive custom psarc suffix");
	Check(IsRelevantChange(L"arrangement_p.psarc", false), "_p psarc suffix");
	Check(!IsRelevantChange(L"song.psarc.bak", false), "suffix must end the name");
	Check(!IsRelevantChange(L"readme.txt", false), "non-psarc file ignored");
	Check(IsRelevantChange(L"song-folder", true), "directory records are relevant");

	const Clock::time_point lastRelevant{};
	Check(!IsSettled(lastRelevant, lastRelevant + 1999ms), "settle waits for two quiet seconds");
	Check(IsSettled(lastRelevant, lastRelevant + 2s), "settle at two quiet seconds");
	Check(!IsSettled(lastRelevant + 1500ms, lastRelevant + 2500ms), "later event resets settle time");

	if (failures == 0)
		std::cout << "Enumeration watcher policy checks ALL PASS\n";
	return failures == 0 ? 0 : 1;
}
