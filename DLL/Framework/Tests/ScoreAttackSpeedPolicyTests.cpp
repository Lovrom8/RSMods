#include "../../Mods/ScoreAttackSpeedPolicy.hpp"

#include <iostream>
#include <limits>

namespace {
	int failures = 0;

	void Expect(bool condition, const char* message) {
		if (condition)
			return;

		std::cerr << "FAIL: " << message << '\n';
		++failures;
	}
}

int main() {
	using ScoreAttackSpeedPolicy::RunLatch;

	Expect(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(100.0f), "100 percent is clean");
	Expect(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(99.75f), "small float drift is clean");
	Expect(ScoreAttackSpeedPolicy::IsModifiedTimeStretch(99.0f), "reduced speed is modified");
	Expect(ScoreAttackSpeedPolicy::IsModifiedTimeStretch(101.0f), "increased speed is modified");
	Expect(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(0.0f), "a missing speed is ignored");
	Expect(!ScoreAttackSpeedPolicy::IsModifiedTimeStretch(std::numeric_limits<float>::quiet_NaN()), "unknown speed is ignored");

	RunLatch latch;
	Expect(!latch.IsActive() && !latch.IsModified(), "the latch starts inactive");
	latch.ObserveTimeStretch(true, 80.0f);
	Expect(!latch.IsModified(), "speed outside a Score Attack run is ignored");

	latch.BeginRun(false);
	Expect(latch.IsActive() && !latch.IsModified(), "a 100 percent run starts clean");
	latch.ObserveTimeStretch(false, 80.0f);
	Expect(!latch.IsModified(), "a failed speed application is ignored");
	latch.ObserveTimeStretch(true, 80.0f);
	Expect(latch.IsModified(), "an applied reduced speed latches the run");
	latch.ObserveTimeStretch(true, 100.0f);
	Expect(latch.IsModified(), "restoring 100 percent does not clear the latch");
	latch.EndRun();
	Expect(!latch.IsActive() && latch.IsModified(), "ending a run preserves its result");
	latch.BeginRun(false);
	Expect(latch.IsActive() && !latch.IsModified(), "a new run clears the prior latch");

	latch.BeginRun(true);
	Expect(latch.IsModified(), "a run that starts at modified speed is latched");
	latch.Reset();
	Expect(!latch.IsActive() && !latch.IsModified(), "reset clears the run and prior result");

	Expect(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_Game"), "Learn a Song gameplay starts an integrity run");
	Expect(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("Split_Game"), "split-screen playback starts an integrity run");
	Expect(ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_Pause"), "a paused Learn a Song run remains in scope");
	Expect(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("NonStopPlay_Game"), "Non-Stop Play is outside the Learn a Song boundary");
	Expect(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("LearnASong_RiffRepeater"), "Learn a Song Riff Repeater menu is not a run start");
	Expect(!ScoreAttackSpeedPolicy::IsLearnASongRunMenu("SelectionListDialog"), "a confirmation cannot start a run");

	using ScoreAttackSpeedPolicy::SameRun;
	Expect(SameRun(1, 1, "song", "song"), "cancel returns to the same player and song");
	Expect(!SameRun(1, 2, "song", "song"), "a new player ends the previous run");
	Expect(!SameRun(1, 1, "song", "next"), "a song change ends the previous run");
	Expect(!SameRun(0, 0, "song", "song"), "missing players cannot resume a run");
	Expect(!SameRun(1, 1, "", ""), "unresolved song keys cannot resume a run");

	if (failures != 0)
		return 1;

	std::cout << "All Score Attack speed policy tests passed.\n";
	return 0;
}
