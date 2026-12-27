#include "Mods/MidiTuning.hpp"

using namespace MidiTuning;

namespace {
	constexpr unsigned kEveryShift = (1u << 25) - 1;

	constexpr int kStandard[6]{ 0, 0, 0, 0, 0, 0 };
	constexpr int kDropD[6]{ -2, 0, 0, 0, 0, 0 };
	constexpr int kDropC[6]{ -4, -2, -2, -2, -2, -2 };
	constexpr int kOpenG[6]{ -2, -2, 0, 0, 0, -2 };
	constexpr int kOpenFSharp[6]{ -3, -3, -1, -1, -1, -3 };
	constexpr int kEFlat[6]{ -1, -1, -1, -1, -1, -1 };
	constexpr int kDStandard[6]{ -2, -2, -2, -2, -2, -2 };
	constexpr int kBassStandard[6]{ 0, 0, 0, 0, 5, 5 };

	Tuning Plain(const int* offsets) {
		return { offsets, 0, true };
	}

	Tuning WithCapo(const int* offsets, int capo) {
		return { offsets, capo, true };
	}

	Tuning Detuned(const int* offsets) {
		return { offsets, 0, false };
	}

	constexpr unsigned ShiftBit(int shift) {
		return 1u << (shift + 12);
	}
}

TEST(MidiTuning, SkipModeKeepsTheUniformShiftSkip) {
	EXPECT_TRUE(PlaysTuningChange(false, WithCapo(kEFlat, 2), WithCapo(kDStandard, 2), false, 0, kEveryShift))
		<< "a capo'd shift between tunings with every string equal";
	EXPECT_TRUE(PlaysTuningChange(true, WithCapo(kEFlat, 2), WithCapo(kDStandard, 2), false, 0, kEveryShift))
		<< "skip mode adds to the uniform shifts and never removes them";
	EXPECT_FALSE(SkipsPreSongTuner(true, WithCapo(kEFlat, 2), WithCapo(kDStandard, 2), false, 0, kEveryShift))
		<< "the capo keeps the first-song skip off";
	EXPECT_FALSE(PlaysTuningChange(false, Plain(kOpenG), Plain(kOpenFSharp), false, 0, kEveryShift))
		<< "the target must have every string equal, so Open G to Open F# opens the tuner";
	EXPECT_FALSE(PlaysTuningChange(true, Plain(kOpenG), Plain(kOpenFSharp), false, 0, kEveryShift));
}

TEST(MidiTuning, StandardAndDropMovesSkipOnlyInSkipMode) {
	EXPECT_TRUE(PlaysTuningChange(true, Plain(kStandard), Plain(kDropD), false, 0, kEveryShift));
	EXPECT_TRUE(PlaysTuningChange(true, Plain(kDropC), Plain(kStandard), false, 0, kEveryShift));
	EXPECT_TRUE(SkipsPreSongTuner(true, Plain(kDropD), Plain(kDropC), false, 0, kEveryShift));
	EXPECT_FALSE(PlaysTuningChange(false, Plain(kStandard), Plain(kDropD), false, 0, kEveryShift))
		<< "drop D is not a uniform shift of standard";
	EXPECT_FALSE(SkipsPreSongTuner(false, Plain(kStandard), Plain(kDropD), false, 0, kEveryShift));
	EXPECT_FALSE(PlaysTuningChange(true, Plain(kStandard), Plain(kOpenG), false, 0, kEveryShift))
		<< "open tunings still open the tuner";
}

TEST(MidiTuning, CapoAndReferencePitchKeepTheTuner) {
	EXPECT_FALSE(SkipsPreSongTuner(true, Plain(kStandard), WithCapo(kStandard, 2), false, 0, kEveryShift));
	EXPECT_FALSE(SkipsPreSongTuner(true, WithCapo(kDropD, 3), Plain(kStandard), false, 0, kEveryShift));
	EXPECT_FALSE(SkipsPreSongTuner(true, Plain(kStandard), Detuned(kStandard), false, 0, kEveryShift))
		<< "an A432 chart is not covered";
	EXPECT_FALSE(CoversUniformShift(Detuned(kStandard), Plain(kEFlat), false, 0, kEveryShift));
}

TEST(MidiTuning, PedalMustBeAbleToSendTheShift) {
	const unsigned onlyStandard = ShiftBit(0);
	EXPECT_TRUE(SkipsPreSongTuner(true, Plain(kStandard), Plain(kDropD), false, 0, onlyStandard));
	EXPECT_FALSE(SkipsPreSongTuner(true, Plain(kEFlat), Plain(kStandard), false, 0, onlyStandard))
		<< "no trigger for the E flat shift";
	EXPECT_FALSE(PlaysTuningChange(true, Plain(kStandard), Plain(kEFlat), false, 0, onlyStandard));
	EXPECT_FALSE(CanShift(kEveryShift, 13));
	EXPECT_FALSE(CanShift(kEveryShift, -13));
	EXPECT_TRUE(CanShift(kEveryShift, -12));
}

TEST(MidiTuning, ManualRetuneToAnUnsendableShiftOpensTheTunerNextSong) {
	const unsigned noEFlatTrigger = kEveryShift & ~ShiftBit(-1);
	EXPECT_FALSE(PlaysTuningChange(false, Plain(kStandard), Plain(kEFlat), false, 0, noEFlatTrigger))
		<< "no trigger for E flat, so the player retunes by hand";
	EXPECT_FALSE(PlaysTuningChange(false, Plain(kEFlat), Plain(kStandard), false, 0, noEFlatTrigger))
		<< "the next E standard song must open the tuner, the guitar is still in E flat";
	EXPECT_FALSE(PlaysTuningChange(true, Plain(kEFlat), Plain(kStandard), false, 0, noEFlatTrigger));
	EXPECT_TRUE(PlaysTuningChange(false, Plain(kEFlat), Plain(kStandard), false, 0, kEveryShift))
		<< "with a trigger for E flat the pedal moved the guitar and can move it back";
}

TEST(MidiTuning, BassUsesFourStringsAndTheTuningOffset) {
	EXPECT_TRUE(SkipsPreSongTuner(true, Plain(kBassStandard), Plain(kBassStandard), true, 0, kEveryShift))
		<< "the two unused strings of a bass chart are ignored";
	EXPECT_FALSE(SkipsPreSongTuner(true, Plain(kBassStandard), Plain(kBassStandard), false, 0, kEveryShift))
		<< "read as a guitar they are not standard";
	EXPECT_FALSE(SkipsPreSongTuner(true, Plain(kStandard), Plain(kDropD), false, 13, kEveryShift))
		<< "the pedal's own offset can push the shift out of range";
}

TEST(MidiTuning, MissingTuningsNeverSkip) {
	EXPECT_FALSE(SkipsPreSongTuner(true, { nullptr, 0, true }, Plain(kStandard), false, 0, kEveryShift));
	EXPECT_FALSE(PlaysTuningChange(true, Plain(kStandard), { nullptr, 0, true }, false, 0, kEveryShift));
	EXPECT_FALSE(CoversUniformShift({ nullptr, 0, true }, Plain(kStandard), false, 0, kEveryShift));
}
