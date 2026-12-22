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

// Player settings used below: Extended Range from B standard (-5) down.
TEST(ExtendedRangePolicy, TuningDecidedWithTheReference) {
	EXPECT_EQ(DecideTuning(-5, false, -5, false, 440), true) << "B standard at A440";
	EXPECT_EQ(DecideTuning(-4, false, -5, false, 440), false) << "C standard at A440";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 220), true) << "E standard at A220 sounds an octave lower";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 260), true) << "260 Hz still counts as an octave down";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 261), false) << "above 260 Hz does not";
}

TEST(ExtendedRangePolicy, DropTuningsNeedTheSettingOrTwoMoreSemitones) {
	EXPECT_EQ(DecideTuning(-5, true, -5, true, 440), true) << "drop tuning with drop tunings on";
	EXPECT_EQ(DecideTuning(-5, true, -5, false, 440), false) << "drop tuning with drop tunings off";
	EXPECT_EQ(DecideTuning(-7, true, -5, false, 440), true) << "two semitones past the threshold the other strings qualify too";
}

// Issue #71: the game has no reference pitch in Disconnected mode, which turned Extended Range off for every song.
TEST(ExtendedRangePolicy, MissingReferenceKeepsALowTuningExtended) {
	EXPECT_EQ(DecideTuning(-5, false, -5, false, std::nullopt), true) << "B standard is low enough at any reference";
	EXPECT_EQ(DecideTuning(-3, true, -2, true, std::nullopt), true) << "so is Eb drop Db from D standard down";
}

TEST(ExtendedRangePolicy, MissingReferenceLeavesAHighTuningOpen) {
	EXPECT_EQ(DecideTuning(0, false, -5, false, std::nullopt), std::nullopt) << "E standard could still be an A220 bass chart";
	EXPECT_EQ(DecideTuning(-5, true, -5, false, std::nullopt), std::nullopt) << "a drop tuning that only qualifies an octave down";
}

TEST(ExtendedRangePolicy, MissingReferenceNeverContradictsAReadOne) {
	for (int lowest = -24; lowest <= 24; ++lowest) {
		for (const bool drop : { false, true }) {
			for (const bool allowDrop : { false, true }) {
				if (DecideTuning(lowest, drop, -5, allowDrop, std::nullopt) != true)
					continue;

				EXPECT_EQ(DecideTuning(lowest, drop, -5, allowDrop, 440), true) << lowest;
				EXPECT_EQ(DecideTuning(lowest, drop, -5, allowDrop, 220), true) << lowest;
			}
		}
	}
}
