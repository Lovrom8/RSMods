// Extended Range retries stop after a fixed number of unreadable tuning reads, and the colour scheme follows song,
// then tuner, then lesson.
#include "../../ExtendedRangePolicy.hpp"

#include <cstdio>

using namespace ExtendedRangePolicy;

static int failures = 0;

static void Check(bool condition, const char* what) {
	if (condition) {
		std::printf("  PASS  %s\n", what);
		return;
	}
	++failures;
	std::printf("  FAIL  %s\n", what);
}

int main() {
	// Retry bound
	Check(DecideDetection(true, 0) == DetectionOutcome::Accept, "resolved read accepts on the first try");
	Check(DecideDetection(true, kMaxFailedReads) == DetectionOutcome::Accept, "resolved read accepts even after failures");
	Check(DecideDetection(false, 1) == DetectionOutcome::Retry, "first unresolved read retries");
	Check(DecideDetection(false, kMaxFailedReads - 1) == DetectionOutcome::Retry, "last retry inside the bound retries");
	Check(DecideDetection(false, kMaxFailedReads) == DetectionOutcome::GiveUp, "read at the bound gives up");
	Check(DecideDetection(false, kMaxFailedReads + 50) == DetectionOutcome::GiveUp, "reads past the bound keep giving up");

	// Scheme choice
	Check(ChooseScheme(false, true, true, true, true, true) == SchemeChoice::Untouched, "no owned scheme leaves the table alone");
	Check(ChooseScheme(true, false, false, false, false, false) == SchemeChoice::Untouched, "nothing attempted leaves the table alone");
	Check(ChooseScheme(true, true, true, false, false, false) == SchemeChoice::Extended, "song in extended range selects extended");
	Check(ChooseScheme(true, true, false, false, false, false) == SchemeChoice::Default, "song out of extended range selects default");
	Check(ChooseScheme(true, true, false, true, true, true) == SchemeChoice::Default, "song beats a tuner and a lesson");
	Check(ChooseScheme(true, false, false, true, true, false) == SchemeChoice::Extended, "tuner in extended range selects extended");
	Check(ChooseScheme(true, false, false, true, false, false) == SchemeChoice::Default, "tuner out of extended range selects default");
	Check(ChooseScheme(true, false, false, false, false, true) == SchemeChoice::Default, "lesson selects default");

	if (failures) {
		std::printf("ExtendedRangePolicy: %d check(s) failed\n", failures);
		return 1;
	}
	std::printf("ExtendedRangePolicy: all checks passed\n");
	return 0;
}
