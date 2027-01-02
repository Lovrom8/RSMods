#include "Mods/ScoreAttackSpeedPolicy.hpp"

#include <limits>

TEST(ScoreAttackSpeedPolicy, IsModifiedTimeStretch) {
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(100.0f)) << "100 percent is clean";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(99.75f)) << "small float drift is clean";
	EXPECT_TRUE(ScoreAttackSpeedPolicy::IsModifiedTimeStretch(99.0f)) << "reduced speed is modified";
	EXPECT_TRUE(ScoreAttackSpeedPolicy::IsModifiedTimeStretch(101.0f)) << "increased speed is modified";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(0.0f)) << "a missing speed is ignored";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(std::numeric_limits<float>::quiet_NaN())) << "unknown speed is ignored";
}

TEST(ScoreAttackSpeedPolicy, RunLatch) {
	using ScoreAttackSpeedPolicy::RunLatch;

	RunLatch latch;
	EXPECT_TRUE(!latch.IsActive() && !latch.IsModified()) << "the latch starts inactive";
	latch.ObserveTimeStretch(true, 80.0f);
	EXPECT_TRUE(!latch.IsModified()) << "speed outside a Score Attack run is ignored";

	latch.BeginRun(false);
	EXPECT_TRUE(latch.IsActive() && !latch.IsModified()) << "a 100 percent run starts clean";
	latch.ObserveTimeStretch(false, 80.0f);
	EXPECT_TRUE(!latch.IsModified()) << "a failed speed application is ignored";
	latch.ObserveTimeStretch(true, 80.0f);
	EXPECT_TRUE(latch.IsModified()) << "an applied reduced speed latches the run";
	latch.ObserveTimeStretch(true, 100.0f);
	EXPECT_TRUE(latch.IsModified()) << "restoring 100 percent does not clear the latch";
	latch.EndRun();
	EXPECT_TRUE(!latch.IsActive() && latch.IsModified()) << "ending a run preserves its result";
	latch.BeginRun(false);
	EXPECT_TRUE(latch.IsActive() && !latch.IsModified()) << "a new run clears the prior latch";

	latch.BeginRun(true);
	EXPECT_TRUE(latch.IsModified()) << "a run that starts at modified speed is latched";
	latch.Reset();
	EXPECT_TRUE(!latch.IsActive() && !latch.IsModified()) << "reset clears the run and prior result";
}

TEST(ScoreAttackSpeedPolicy, RestartRun) {
	using ScoreAttackSpeedPolicy::RunLatch;

	RunLatch latch;
	latch.RestartRun();
	EXPECT_TRUE(!latch.IsActive() && !latch.NeedsFullReplay()) << "a restart outside a run changes nothing";

	latch.BeginRun(false);
	latch.RestartRun();
	EXPECT_TRUE(latch.IsActive() && !latch.IsModified() && !latch.NeedsFullReplay()) << "nothing was slowed before the restart";

	latch.ObserveTimeStretch(true, 80.0f);
	latch.RestartRun();
	EXPECT_TRUE(latch.IsActive() && !latch.IsModified() && latch.NeedsFullReplay()) << "slowed results may still be kept";
	latch.ObserveTimeStretch(true, 80.0f);
	latch.ObserveTimeStretch(true, 100.0f);
	EXPECT_TRUE(latch.IsModified()) << "a speed change after the restart counts until the next one";
	latch.RestartRun();
	latch.RestartRun();
	EXPECT_TRUE(!latch.IsModified() && latch.NeedsFullReplay()) << "a second clean restart doesn't forget the kept results";
	latch.EndRun();
	EXPECT_TRUE(latch.NeedsFullReplay()) << "ending a run preserves its result";
	latch.BeginRun(false);
	EXPECT_TRUE(!latch.NeedsFullReplay()) << "another song starts with no kept results";
}

TEST(ScoreAttackSpeedPolicy, IsLearnASongRunMenu) {
	EXPECT_TRUE(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_Game")) << "Learn a Song gameplay starts an integrity run";
	EXPECT_TRUE(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("Split_Game")) << "split-screen playback starts an integrity run";
	EXPECT_TRUE(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_Pause")) << "a paused Learn a Song run remains in scope";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("NonStopPlay_Game")) << "Non-Stop Play is outside the Learn a Song boundary";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_RiffRepeater")) << "Learn a Song Riff Repeater menu is not a run start";
	EXPECT_TRUE(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("SelectionListDialog")) << "a confirmation cannot start a run";
}

TEST(ScoreAttackSpeedPolicy, SameRun) {
	using ScoreAttackSpeedPolicy::SameRun;
	EXPECT_TRUE(SameRun(1, 1, "song", "song")) << "cancel returns to the same player and song";
	EXPECT_TRUE(!SameRun(1, 2, "song", "song")) << "a new player ends the previous run";
	EXPECT_TRUE(!SameRun(1, 1, "song", "next")) << "a song change ends the previous run";
	EXPECT_TRUE(!SameRun(0, 0, "song", "song")) << "missing players cannot resume a run";
	EXPECT_TRUE(!SameRun(1, 1, "", "")) << "unresolved song keys cannot resume a run";
}
