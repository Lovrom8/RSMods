// The stored input gain must never be cleared except in the one state calibration leaves behind,
// and the dB the log reports must match what the audio settings screen shows.
#include "InputGainPolicy.hpp"

#include <cmath>

using namespace InputGainPolicy;

namespace {
	testing::AssertionResult DbIs(float normalized, float expected) {
		const float actual = NormalizedToDisplayDb(normalized);
		const bool tooFar = std::fabs(actual - expected) > 0.05f;
		if (!tooFar)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "expected " << expected << " db, got " << actual << " db";
	}

	GainReading Reading(float normalized, bool overrideEnabled, bool available = true) {
		GainReading reading;
		reading.available = available;
		reading.normalized = normalized;
		reading.overrideEnabled = overrideEnabled;
		return reading;
	}
}

// The conversion the screen uses. Both ends are fixed by the formula, so these fail if it drifts.
TEST(InputGainPolicy, DisplayDb) {
	EXPECT_TRUE(DbIs(0.0f, -8.0f)) << "0.0 reads as -8.0 db";
	EXPECT_TRUE(DbIs(1.0f, 10.0f)) << "1.0 reads as +10.0 db";
	EXPECT_TRUE(DbIs(0.17f, -1.2f)) << "the game default reads as about -1.2 db";
	EXPECT_TRUE(DbIs(0.7647f, 8.0f)) << "0.7647 reads as 8.0 db";
	EXPECT_TRUE(NormalizedToDisplayDb(0.5f) > NormalizedToDisplayDb(0.17f)) << "the conversion rises with the gain";
}

TEST(InputGainPolicy, Decide) {
	// The one state we act on.
	EXPECT_TRUE(Decide(Reading(1.0f, false), true) == GainAction::Clear) << "clamped with the override off is cleared";

	// Everything else is left alone.
	EXPECT_TRUE(Decide(Reading(1.0f, true), true) == GainAction::Leave) << "clamped with the override on is kept";
	EXPECT_TRUE(Decide(Reading(0.17f, false), true) == GainAction::Leave) << "the default gain is kept";
	EXPECT_TRUE(Decide(Reading(0.7647f, false), true) == GainAction::Leave) << "a gain below the clamp is kept";
	EXPECT_TRUE(Decide(Reading(0.99f, false), true) == GainAction::Leave) << "just below the clamp is kept";
	EXPECT_TRUE(Decide(Reading(1.0f, false), false) == GainAction::Leave) << "nothing happens when the setting is off";
	EXPECT_TRUE(Decide(Reading(1.0f, false, false), true) == GainAction::Leave) << "nothing happens when the gain cannot be read";
}

// The clamp test tolerates a conversion but not a real difference.
TEST(InputGainPolicy, IsClamped) {
	EXPECT_TRUE(IsClamped(1.0f)) << "1.0 counts as clamped";
	EXPECT_TRUE(IsClamped(0.9999f)) << "a rounding away from the clamp still counts";
	EXPECT_TRUE(!IsClamped(0.99f)) << "a gain a percent below the clamp does not count";
}
