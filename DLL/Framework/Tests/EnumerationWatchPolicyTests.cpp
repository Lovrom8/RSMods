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
	using EnumerationWatchPolicy::ChangeAction;
	using EnumerationWatchPolicy::Clock;
	using EnumerationWatchPolicy::IsRelevantChange;
	using EnumerationWatchPolicy::IsSettled;
	using EnumerationWatchPolicy::ShouldRefreshSongList;

	Check(IsRelevantChange(L"custom.PSARC", false, ChangeAction::Added),
		"case-insensitive custom psarc suffix");
	Check(IsRelevantChange(L"arrangement_p.psarc", false, ChangeAction::Modified), "_p psarc suffix");
	Check(IsRelevantChange(L"gone.psarc", false, ChangeAction::Removed), "deleted psarc suffix");
	Check(!IsRelevantChange(L"song.psarc.bak", false, ChangeAction::Added), "suffix must end the name");
	Check(!IsRelevantChange(L"readme.txt", false, ChangeAction::Removed), "non-psarc file ignored");
	Check(IsRelevantChange(L"SongPack", false, ChangeAction::Removed), "deleted folder without attributes");
	Check(IsRelevantChange(L"SongPack", false, ChangeAction::RenamedOldName),
		"moved-out folder without attributes");
	Check(IsRelevantChange(L"parent.ext\\Song Pack", false, ChangeAction::RenamedOldName),
		"extension check uses only the last component");
	Check(!IsRelevantChange(L"SongPack.zip", false, ChangeAction::Removed),
		"removed name with extension ignored");
	Check(!IsRelevantChange(L"SongPack", false, ChangeAction::Added),
		"new extensionless file needs directory attributes");
	Check(IsRelevantChange(L"SongPack", true, ChangeAction::Added), "added directory record");
	Check(IsRelevantChange(L"SongPack", true, ChangeAction::RenamedNewName), "renamed-in directory record");
	Check(!IsRelevantChange(L"SongPack", true, ChangeAction::Unknown), "unknown action ignored");

	const Clock::time_point lastRelevant{};
	Check(!IsSettled(lastRelevant, lastRelevant + 1999ms), "settle waits for two quiet seconds");
	Check(IsSettled(lastRelevant, lastRelevant + 2s), "settle at two quiet seconds");
	Check(!IsSettled(lastRelevant + 1500ms, lastRelevant + 2500ms), "later event resets settle time");
	Check(ShouldRefreshSongList(true, 0x12), "pending refresh runs on an idle song list");
	Check(!ShouldRefreshSongList(false, 0x12), "idle song list needs a pending refresh");
	Check(!ShouldRefreshSongList(true, 0x11), "pending refresh waits for the idle state");

	if (failures == 0)
		std::cout << "Enumeration watcher policy checks ALL PASS\n";
	return failures == 0 ? 0 : 1;
}
