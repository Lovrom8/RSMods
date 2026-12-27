#include "Mods/WhammyPitch.hpp"

using namespace WhammyPitch;

namespace {
	// The bend, in semitones, that the chosen setting is made for.
	template <std::size_t N>
	float RangeFor(const std::array<float, N>& settings, float semitones) {
		return settings[SettingFor(settings, semitones)];
	}
}

TEST(WhammyPitch, TargetSemitonesCombinesTuningAndReference) {
	EXPECT_NEAR(TargetSemitones(0, 440.f), 0.f, 0.001f) << "concert pitch";
	EXPECT_NEAR(TargetSemitones(-2, 440.f), -2.f, 0.001f) << "D Standard";
	EXPECT_NEAR(TargetSemitones(0, 220.f), 0.f, 0.001f) << "a bass reference an octave down is the same pitch";
	EXPECT_NEAR(TargetSemitones(0, 415.305f), -1.f, 0.001f) << "a reference one semitone flat";
}

TEST(WhammyPitch, SettingForPicksTheShortestBendThatReaches) {
	EXPECT_EQ(RangeFor(kWhammyFive, -1.f), -2.f);
	EXPECT_EQ(RangeFor(kWhammyFive, -2.f), -2.f) << "a bend of exactly the setting's range";
	EXPECT_EQ(RangeFor(kWhammyFive, -3.f), -5.f);
	EXPECT_EQ(RangeFor(kWhammyFive, -20.f), -24.f);
	EXPECT_EQ(RangeFor(kWhammyFive, 1.f), 5.f);
	EXPECT_EQ(RangeFor(kWhammyFive, 10.f), 12.f);

	EXPECT_EQ(RangeFor(kBassWhammy, 1.f), 2.f) << "the Bass Whammy also bends up a 2nd";
	EXPECT_EQ(RangeFor(kWhammyFour, -1.f), -12.f) << "the Whammy 4 has nothing shorter than an octave";
}

TEST(WhammyPitch, WhammyDTBendsDownASecond) {
	EXPECT_EQ(RangeFor(kWhammyDT, -1.f), -2.f);
	EXPECT_EQ(RangeFor(kWhammyDT, -2.f), -2.f);
	EXPECT_EQ(RangeFor(kWhammyDT, -2.1f), -5.f);
}

TEST(WhammyPitch, SettingForFallsBackToTheFurthestBend) {
	EXPECT_EQ(RangeFor(kWhammyFive, 30.f), 24.f);
	EXPECT_EQ(RangeFor(kWhammyFive, -40.f), -36.f);
}

TEST(WhammyPitch, BendToScalesTheTreadleToTheSetting) {
	EXPECT_EQ(BendTo(kWhammyDT, -2.f), (Bend{ 4, 127 })) << "all the way down";
	EXPECT_EQ(BendTo(kWhammyDT, -1.f), (Bend{ 4, 64 })) << "half way";
	EXPECT_EQ(BendTo(kWhammyFour, 6.f), (Bend{ 1, 64 })) << "half way up an octave";
	EXPECT_EQ(BendTo(kWhammyFive, 0.f), std::nullopt) << "already in tune";
	EXPECT_EQ(BendTo(kWhammyFive, -0.003f), std::nullopt) << "closer than the pedal can bend";
}
