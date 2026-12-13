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
	using EnumerationWatchPolicy::WarmWaitExpired;
	Check(!WarmWaitExpired(4999.0), "warm wait stays bounded below five seconds");
	Check(WarmWaitExpired(5000.0), "warm wait expires at five seconds");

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
	Check(!IsSettled(lastRelevant, lastRelevant + 999ms), "settle waits for one quiet second");
	Check(IsSettled(lastRelevant, lastRelevant + 1s), "settle at one quiet second");
	Check(!IsSettled(lastRelevant + 750ms, lastRelevant + 1500ms), "later event resets settle time");

	using EnumerationWatchPolicy::ClassifyRescanProbe;
	using EnumerationWatchPolicy::ShouldDeferRescanPackage;
	Check(ShouldDeferRescanPackage(ClassifyRescanProbe(false, true, true)),
		"sharing violations defer the package");
	Check(ShouldDeferRescanPackage(ClassifyRescanProbe(true, false, false)),
		"metadata changes during a probe defer the package");
	Check(!ShouldDeferRescanPackage(ClassifyRescanProbe(true, false, true)),
		"stable readable packages install in the current scan");
	Check(!ShouldDeferRescanPackage(ClassifyRescanProbe(false, false, true)),
		"non-sharing failures keep native fallback behavior");
	Check(!EnumerationWatchPolicy::ShouldRequestFollowUp(0, 0), "no skipped packages need a follow-up");
	Check(!EnumerationWatchPolicy::ShouldRequestFollowUp(2, 0), "follow-up waits while every skipped package is locked");
	Check(EnumerationWatchPolicy::ShouldRequestFollowUp(2, 1), "one ready package starts the follow-up without waiting for a locked one");
	Check(EnumerationWatchPolicy::ShouldRequestFollowUp(2, 2), "follow-up starts when every skipped package is ready");
	Check(ShouldRefreshSongList(true, 0x12), "pending refresh runs on an idle song list");
	Check(!ShouldRefreshSongList(false, 0x12), "idle song list needs a pending refresh");
	Check(!ShouldRefreshSongList(true, 0x11), "pending refresh waits for the idle state");

	using EnumerationWatchPolicy::NextRefreshStep;
	using EnumerationWatchPolicy::RefreshFollowUp;
	using EnumerationWatchPolicy::ShouldRequestRefresh;
	using EnumerationWatchPolicy::SongListRowCount;
	Check(SongListRowCount(0x1000, 0x1000 + 3 * 0x220) == 3, "row count from vector bounds");
	Check(SongListRowCount(0x1000, 0x1000) == 0, "empty vector has no rows");
	Check(SongListRowCount(0, 0) == -1, "null vector is unknown");
	Check(SongListRowCount(0x1000, 0x1000 + 0x221) == -1, "partial row is unknown");
	Check(SongListRowCount(0x2000, 0x1000) == -1, "reversed bounds are unknown");
	Check(NextRefreshStep(10, 11, 3) == RefreshFollowUp::Done, "changed rows end the follow-up");
	Check(NextRefreshStep(10, 10, 3) == RefreshFollowUp::Rearm, "flat rows re-arm");
	Check(NextRefreshStep(10, 10, 0) == RefreshFollowUp::GiveUp, "flat rows stop when re-arms are spent");
	Check(NextRefreshStep(-1, 10, 3) == RefreshFollowUp::Unknown, "unreadable rows never re-arm");
	Check(NextRefreshStep(10, -1, 3) == RefreshFollowUp::Unknown, "unreadable rows after never re-arm");
	Check(ShouldRequestRefresh(true, false, 0, false), "request when armed and idle");
	Check(!ShouldRequestRefresh(false, false, 0, false), "request needs the arm");
	Check(!ShouldRequestRefresh(true, true, 0, false), "no request while draining");
	Check(!ShouldRequestRefresh(true, false, 1, false), "no request with loads waiting");
	Check(!ShouldRequestRefresh(true, false, 0, true), "no request with a busy load slot");

	using EnumerationWatchPolicy::IsReturnedUnregistered;
	using EnumerationWatchPolicy::SnapshotLinePath;
	using EnumerationWatchPolicy::VanishedPaths;
	Check(SnapshotLinePath("D:\\dlc\\a.psarc|12|34") == "D:\\dlc\\a.psarc", "snapshot path stops at the first bar");
	Check(SnapshotLinePath("D:\\dlc\\a.psarc|missing") == "D:\\dlc\\a.psarc", "missing line keeps its path");
	Check(SnapshotLinePath("bare") == "bare", "line without a bar is all path");
	const std::vector<std::string> before = { "a.psarc|1|2", "b.psarc|3|4", "c.psarc|5|6" };
	const std::vector<std::string> after = { "a.psarc|1|9", "c.psarc|5|6" };
	const auto gone = VanishedPaths(before, after);
	Check(gone.size() == 1 && gone[0] == "b.psarc", "only the absent path vanished");
	const std::vector<std::string> deferred = { "b.psarc" };
	Check(VanishedPaths(before, after, deferred).empty(), "deferred paths are not recorded as vanished");
	Check(VanishedPaths(before, before).empty(), "identical snapshots lose nothing");
	Check(VanishedPaths(before, {}).size() == 3, "an empty snapshot loses every path");
	Check(IsReturnedUnregistered(true, false), "returned duplicate asks for a refresh");
	Check(!IsReturnedUnregistered(true, true), "a normal registration needs no extra clear");
	Check(!IsReturnedUnregistered(false, false), "a never-vanished duplicate is not a return");

	if (failures == 0)
		std::cout << "Enumeration watcher policy checks ALL PASS\n";
	return failures == 0 ? 0 : 1;
}
