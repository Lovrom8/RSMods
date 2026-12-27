// The tuning pitch read against a fake detector laid out like GetTuningNote reads it. The layout is what RSMods
// believes the game looks like, so these cases show how the read reacts to each state, not that the offsets are right.

#include "GameReads/TuningPitchReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

using namespace TuningPitchReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kRootGlobal = 0x0135F57C;
	constexpr Address kRoot = 0x20000000;
	constexpr Address kDetector = 0x21000000;
	constexpr Address kDsp = 0x22000000;
	constexpr Address kAnalysis = 0x23000000;
	constexpr Address kAnalysisDspObject = 0x24000000;

	// A detector hearing midi with the given peak strength and level.
	FakeGameMemory Detector(float midi, float peak = 40.0f, float levelDb = -30.0f) {
		FakeGameMemory game;
		game.PutPointer(kRootGlobal, kRoot);
		game.PutPointer(kRoot + kPlayerOneDetector, kDetector);
		game.PutPointer(kDetector + kDetectorDsp, kDsp);
		game.PutPointer(kDetector + kDetectorAnalysis, kAnalysis);
		game.PutPointer(kAnalysis + kAnalysisDsp, kAnalysisDspObject);
		game.Put(kAnalysisDspObject + kPeakStrength, peak);
		game.Put(kAnalysisDspObject + kLevelDb, levelDb);
		game.Put(kDsp + kTuningPitch, midi);
		return game;
	}
}

TEST(TuningPitchReads, ReadsThePitchTheTunerWouldShow) {
	EXPECT_FLOAT_EQ(ReadTuningNote(Detector(40.03f), kRootGlobal), 40.03f);
}

TEST(TuningPitchReads, WeakOrQuietInputIsNoPitch) {
	EXPECT_EQ(ReadTuningNote(Detector(40.03f, 9.5f), kRootGlobal), kNoPitch) << "peak strength below 10";
	EXPECT_EQ(ReadTuningNote(Detector(40.03f, 40.0f, -71.0f), kRootGlobal), kNoPitch) << "level below -70 dB";
	EXPECT_FLOAT_EQ(ReadTuningNote(Detector(40.03f, 10.0f, -70.0f), kRootGlobal), 40.03f) << "both at the limit";
}

TEST(TuningPitchReads, AnalysisWithoutItsDspSkipsTheStrengthCheck) {
	auto game = Detector(45.0f, 0.0f, -96.0f);
	game.Put(kAnalysis + kAnalysisDsp, Address{ 0 });
	EXPECT_FLOAT_EQ(ReadTuningNote(game, kRootGlobal), 45.0f) << "as GetTuningNote does";
}

TEST(TuningPitchReads, BrokenLinksAreNoPitch) {
	auto noRoot = Detector(40.0f);
	noRoot.Put(kRootGlobal, Address{ 0 });
	EXPECT_EQ(ReadTuningNote(noRoot, kRootGlobal), kNoPitch) << "detector manager not built";

	auto freedDsp = Detector(40.0f);
	freedDsp.Erase(kDsp + kTuningPitch, sizeof(float));
	EXPECT_EQ(ReadTuningNote(freedDsp, kRootGlobal), kNoPitch) << "the DSP's memory is gone";

	auto lowLink = Detector(40.0f);
	lowLink.Put(kDetector + kDetectorAnalysis, Address{ 0x100 });
	EXPECT_EQ(ReadTuningNote(lowLink, kRootGlobal), kNoPitch) << "a link below 64 KB is not a pointer";

	EXPECT_EQ(ReadTuningNote(Detector(-1.0f), kRootGlobal), kNoPitch) << "the game's own no-pitch value passes through";
}
