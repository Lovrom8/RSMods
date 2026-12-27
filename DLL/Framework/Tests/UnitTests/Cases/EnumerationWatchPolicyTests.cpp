#include "Mods/EnumerationWatchPolicy.hpp"

#include <chrono>
#include <string>
#include <vector>

namespace {
	using namespace std::chrono_literals;
	using EnumerationWatchPolicy::ChangeAction;
	using EnumerationWatchPolicy::ClassifyRescanProbe;
	using EnumerationWatchPolicy::Clock;
	using EnumerationWatchPolicy::IsRelevantChange;
	using EnumerationWatchPolicy::IsReturnedUnregistered;
	using EnumerationWatchPolicy::IsSettled;
	using EnumerationWatchPolicy::NextRefreshStep;
	using EnumerationWatchPolicy::RefreshFollowUp;
	using EnumerationWatchPolicy::ShouldDeferRescanPackage;
	using EnumerationWatchPolicy::ShouldRefreshSongList;
	using EnumerationWatchPolicy::ShouldRequestRefresh;
	using EnumerationWatchPolicy::SnapshotLinePath;
	using EnumerationWatchPolicy::SongListRowCount;
	using EnumerationWatchPolicy::VanishedPaths;
	using EnumerationWatchPolicy::WarmWaitExpired;
}

TEST(EnumerationWatchPolicy, WarmWait) {
	EXPECT_TRUE(!WarmWaitExpired(4999.0)) << "warm wait stays bounded below five seconds";
	EXPECT_TRUE(WarmWaitExpired(5000.0)) << "warm wait expires at five seconds";
}

TEST(EnumerationWatchPolicy, RelevantChange) {
	EXPECT_TRUE(IsRelevantChange(L"custom.PSARC", false, ChangeAction::Added))
		<< "case-insensitive custom psarc suffix";
	EXPECT_TRUE(IsRelevantChange(L"arrangement_p.psarc", false, ChangeAction::Modified)) << "_p psarc suffix";
	EXPECT_TRUE(IsRelevantChange(L"gone.psarc", false, ChangeAction::Removed)) << "deleted psarc suffix";
	EXPECT_TRUE(!IsRelevantChange(L"song.psarc.bak", false, ChangeAction::Added)) << "suffix must end the name";
	EXPECT_TRUE(!IsRelevantChange(L"readme.txt", false, ChangeAction::Removed)) << "non-psarc file ignored";
	EXPECT_TRUE(IsRelevantChange(L"SongPack", false, ChangeAction::Removed)) << "deleted folder without attributes";
	EXPECT_TRUE(IsRelevantChange(L"SongPack", false, ChangeAction::RenamedOldName))
		<< "moved-out folder without attributes";
	EXPECT_TRUE(IsRelevantChange(L"parent.ext\\Song Pack", false, ChangeAction::RenamedOldName))
		<< "extension check uses only the last component";
	EXPECT_TRUE(!IsRelevantChange(L"SongPack.zip", false, ChangeAction::Removed))
		<< "removed name with extension ignored";
	EXPECT_TRUE(!IsRelevantChange(L"SongPack", false, ChangeAction::Added))
		<< "new extensionless file needs directory attributes";
	EXPECT_TRUE(IsRelevantChange(L"SongPack", true, ChangeAction::Added)) << "added directory record";
	EXPECT_TRUE(IsRelevantChange(L"SongPack", true, ChangeAction::RenamedNewName)) << "renamed-in directory record";
	EXPECT_TRUE(!IsRelevantChange(L"SongPack", true, ChangeAction::Unknown)) << "unknown action ignored";
}

TEST(EnumerationWatchPolicy, Settle) {
	const Clock::time_point lastRelevant{};
	EXPECT_TRUE(!IsSettled(lastRelevant, lastRelevant + 999ms)) << "settle waits for one quiet second";
	EXPECT_TRUE(IsSettled(lastRelevant, lastRelevant + 1s)) << "settle at one quiet second";
	EXPECT_TRUE(!IsSettled(lastRelevant + 750ms, lastRelevant + 1500ms)) << "later event resets settle time";
}

TEST(EnumerationWatchPolicy, RescanProbeAndFollowUp) {
	EXPECT_TRUE(ShouldDeferRescanPackage(ClassifyRescanProbe(false, true, true)))
		<< "sharing violations defer the package";
	EXPECT_TRUE(ShouldDeferRescanPackage(ClassifyRescanProbe(true, false, false)))
		<< "metadata changes during a probe defer the package";
	EXPECT_TRUE(!ShouldDeferRescanPackage(ClassifyRescanProbe(true, false, true)))
		<< "stable readable packages install in the current scan";
	EXPECT_TRUE(!ShouldDeferRescanPackage(ClassifyRescanProbe(false, false, true)))
		<< "non-sharing failures keep native fallback behavior";
	EXPECT_TRUE(!EnumerationWatchPolicy::ShouldRequestFollowUp(0, 0)) << "no skipped packages need a follow-up";
	EXPECT_TRUE(!EnumerationWatchPolicy::ShouldRequestFollowUp(2, 0)) << "follow-up waits while every skipped package is locked";
	EXPECT_TRUE(EnumerationWatchPolicy::ShouldRequestFollowUp(2, 1)) << "one ready package starts the follow-up without waiting for a locked one";
	EXPECT_TRUE(EnumerationWatchPolicy::ShouldRequestFollowUp(2, 2)) << "follow-up starts when every skipped package is ready";
	EXPECT_TRUE(ShouldRefreshSongList(true, 0x12)) << "pending refresh runs on an idle song list";
	EXPECT_TRUE(!ShouldRefreshSongList(false, 0x12)) << "idle song list needs a pending refresh";
	EXPECT_TRUE(!ShouldRefreshSongList(true, 0x11)) << "pending refresh waits for the idle state";
}

TEST(EnumerationWatchPolicy, RefreshAfterPackageRegistration) {
	using EnumerationWatchPolicy::ShouldArmRefresh;
	EXPECT_FALSE(ShouldArmRefresh(1, false, true));
	EXPECT_TRUE(ShouldArmRefresh(1, true, true));
	EXPECT_FALSE(ShouldArmRefresh(1, true, false));
	EXPECT_TRUE(ShouldArmRefresh(2, false, true));
	EXPECT_FALSE(ShouldArmRefresh(2, true, false));
}

TEST(EnumerationWatchPolicy, SongListRefresh) {
	EXPECT_TRUE(SongListRowCount(0x1000, 0x1000 + 3 * 0x220) == 3) << "row count from vector bounds";
	EXPECT_TRUE(SongListRowCount(0x1000, 0x1000) == 0) << "empty vector has no rows";
	EXPECT_TRUE(SongListRowCount(0, 0) == -1) << "null vector is unknown";
	EXPECT_TRUE(SongListRowCount(0x1000, 0x1000 + 0x221) == -1) << "partial row is unknown";
	EXPECT_TRUE(SongListRowCount(0x2000, 0x1000) == -1) << "reversed bounds are unknown";
	EXPECT_TRUE(NextRefreshStep(10, 11, 3) == RefreshFollowUp::Done) << "changed rows end the follow-up";
	EXPECT_TRUE(NextRefreshStep(10, 10, 3) == RefreshFollowUp::Rearm) << "flat rows re-arm";
	EXPECT_TRUE(NextRefreshStep(10, 10, 0) == RefreshFollowUp::GiveUp) << "flat rows stop when re-arms are spent";
	EXPECT_TRUE(NextRefreshStep(-1, 10, 3) == RefreshFollowUp::Unknown) << "unreadable rows never re-arm";
	EXPECT_TRUE(NextRefreshStep(10, -1, 3) == RefreshFollowUp::Unknown) << "unreadable rows after never re-arm";
	EXPECT_TRUE(ShouldRequestRefresh(true, false, 0, false)) << "request when armed and idle";
	EXPECT_TRUE(!ShouldRequestRefresh(false, false, 0, false)) << "request needs the arm";
	EXPECT_TRUE(!ShouldRequestRefresh(true, true, 0, false)) << "no request while draining";
	EXPECT_TRUE(!ShouldRequestRefresh(true, false, 1, false)) << "no request with loads waiting";
	EXPECT_TRUE(!ShouldRequestRefresh(true, false, 0, true)) << "no request with a busy load slot";
}

TEST(EnumerationWatchPolicy, Snapshots) {
	EXPECT_TRUE(SnapshotLinePath("D:\\dlc\\a.psarc|12|34") == "D:\\dlc\\a.psarc") << "snapshot path stops at the first bar";
	EXPECT_TRUE(SnapshotLinePath("D:\\dlc\\a.psarc|missing") == "D:\\dlc\\a.psarc") << "missing line keeps its path";
	EXPECT_TRUE(SnapshotLinePath("bare") == "bare") << "line without a bar is all path";
	const std::vector<std::string> before = { "a.psarc|1|2", "b.psarc|3|4", "c.psarc|5|6" };
	const std::vector<std::string> after = { "a.psarc|1|9", "c.psarc|5|6" };
	const auto gone = VanishedPaths(before, after);
	EXPECT_TRUE(gone.size() == 1 && gone[0] == "b.psarc") << "only the absent path vanished";
	const std::vector<std::string> deferred = { "b.psarc" };
	EXPECT_TRUE(VanishedPaths(before, after, deferred).empty()) << "deferred paths are not recorded as vanished";
	EXPECT_TRUE(VanishedPaths(before, before).empty()) << "identical snapshots lose nothing";
	EXPECT_TRUE((VanishedPaths(before, {}).size() == 3)) << "an empty snapshot loses every path";
	EXPECT_TRUE(IsReturnedUnregistered(true, false)) << "returned duplicate asks for a refresh";
	EXPECT_TRUE(!IsReturnedUnregistered(true, true)) << "a normal registration needs no extra clear";
	EXPECT_TRUE(!IsReturnedUnregistered(false, false)) << "a never-vanished duplicate is not a return";
}

TEST(EnumerationWatchPolicy, NewDlcCount) {
	using EnumerationWatchPolicy::NewDlcCount;
	EXPECT_EQ(NewDlcCount(1, 836, 0, 0), 0u) << "warm boot with no cache misses reports zero new DLC";
	EXPECT_EQ(NewDlcCount(1, 839, 0, 3), 3u) << "warm boot reports cache misses as new DLC";
	EXPECT_EQ(NewDlcCount(1, 2, 0, 5), 2u) << "boot scan caps new DLC at the loaded DLC count";
	EXPECT_EQ(NewDlcCount(1, 836, 0, 836), 836u) << "cold boot reports all loaded DLC as new";
	EXPECT_EQ(NewDlcCount(2, 838, 836, 0), 2u) << "in-session rescan reports delta since scan start";
	EXPECT_EQ(NewDlcCount(2, 835, 836, 3), 0u) << "in-session rescan clamps negative delta to zero";
}
