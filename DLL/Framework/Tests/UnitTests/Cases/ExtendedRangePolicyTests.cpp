// Extended Range retries stop after a fixed number of unreadable tuning reads, and the colour scheme follows song,
// then tuner, then lesson.
#include "ExtendedRangePolicy.hpp"

using namespace ExtendedRangePolicy;

TEST(ExtendedRangePolicy, RetryBound) {
	EXPECT_TRUE(DecideDetection(true, 0) == DetectionOutcome::Accept) << "resolved read accepts on the first try";
	EXPECT_TRUE(DecideDetection(true, kMaxFailedReads) == DetectionOutcome::Accept) << "resolved read accepts even after failures";
	EXPECT_TRUE(DecideDetection(false, 1) == DetectionOutcome::Retry) << "first unresolved read retries";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads - 1) == DetectionOutcome::Retry) << "last retry inside the bound retries";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads) == DetectionOutcome::GiveUp) << "read at the bound gives up";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads + 50) == DetectionOutcome::GiveUp) << "reads past the bound keep giving up";
}

TEST(ExtendedRangePolicy, SchemeChoice) {
	EXPECT_TRUE(ChooseScheme(false, true, true, true, true, true) == SchemeChoice::Untouched) << "no owned scheme leaves the table alone";
	EXPECT_TRUE(ChooseScheme(true, false, false, false, false, false) == SchemeChoice::Untouched) << "nothing attempted leaves the table alone";
	EXPECT_TRUE(ChooseScheme(true, true, true, false, false, false) == SchemeChoice::Extended) << "song in extended range selects extended";
	EXPECT_TRUE(ChooseScheme(true, true, false, false, false, false) == SchemeChoice::Default) << "song out of extended range selects default";
	EXPECT_TRUE(ChooseScheme(true, true, false, true, true, true) == SchemeChoice::Default) << "song beats a tuner and a lesson";
	EXPECT_TRUE(ChooseScheme(true, false, false, true, true, false) == SchemeChoice::Extended) << "tuner in extended range selects extended";
	EXPECT_TRUE(ChooseScheme(true, false, false, true, false, false) == SchemeChoice::Default) << "tuner out of extended range selects default";
	EXPECT_TRUE(ChooseScheme(true, false, false, false, false, true) == SchemeChoice::Default) << "lesson selects default";
}

TEST(ExtendedRangePolicy, StableReading) {
	StableReading reading;
	EXPECT_FALSE(reading.Feed(true, true)) << "one read alone isn't settled";
	EXPECT_TRUE(reading.Feed(true, true)) << "a second matching read settles it";
	EXPECT_TRUE(reading.Feed(true, true)) << "it stays settled while reads keep matching";

	EXPECT_FALSE(reading.Feed(true, false)) << "a different answer isn't settled on its first read";
	EXPECT_TRUE(reading.Feed(true, false)) << "the different answer settles on its second read";

	EXPECT_FALSE(reading.Feed(false, false)) << "an unresolved read never settles";
	EXPECT_FALSE(reading.Feed(true, false)) << "an unresolved read starts over";
	EXPECT_TRUE(reading.Feed(true, false)) << "and two resolved reads settle again";

	reading.Reset();
	EXPECT_FALSE(reading.Feed(true, false)) << "a reset tuner starts over";
}
