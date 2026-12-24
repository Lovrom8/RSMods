#include "Mods/InSongTunerReadout.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

TEST(InSongTunerReadout, FormatsNoteAndCents) {
	EXPECT_TRUE(InSongTuner::Format(52.12f) == "E3 +12") << "sharp";
	EXPECT_TRUE(InSongTuner::Format(39.9f) == "E2 -10") << "flat rounds to the note above";
	EXPECT_TRUE(InSongTuner::Format(40.0f) == "E2 +0") << "in tune";
	EXPECT_TRUE(InSongTuner::Format(69.0f) == "A4 +0") << "A440";
	EXPECT_TRUE(InSongTuner::Format(28.0f) == "E1 +0") << "bass low E";
	EXPECT_TRUE(InSongTuner::Format(61.5f) == "D4 -50") << "a half step rounds away from zero";
	EXPECT_TRUE(InSongTuner::Format(51.0f) == "Eb3 +0") << "the same spelling as Show Current Note";
	EXPECT_TRUE(InSongTuner::Format(0.0f) == "C-1 +0") << "lowest MIDI note";
	EXPECT_TRUE(InSongTuner::Format(127.0f) == "G9 +0") << "highest MIDI note";
}

TEST(InSongTunerReadout, NoPitchIsEmpty) {
	EXPECT_TRUE(InSongTuner::Format(-1.0f).empty()) << "the game's no-pitch value";
	EXPECT_TRUE(InSongTuner::Format(-0.6f).empty()) << "rounds below MIDI 0";
	EXPECT_TRUE(InSongTuner::Format(127.6f).empty()) << "rounds above MIDI 127";
	EXPECT_TRUE(InSongTuner::Format(std::numeric_limits<float>::quiet_NaN()).empty()) << "NaN";
	EXPECT_TRUE(InSongTuner::Format(std::numeric_limits<float>::infinity()).empty()) << "infinity";
}

TEST(InSongTunerReadout, DisplayThrottlesAndHolds) {
	InSongTuner::Display display;
	const std::uint32_t start = 0xFFFFFF00u;
	EXPECT_TRUE(display.Update(start, 52.12f) == "E3 +12") << "the first reading shows at once";
	EXPECT_TRUE(display.Update(start + 50, 52.30f) == "E3 +12") << "a reading inside the refresh interval waits";
	EXPECT_TRUE(display.Update(start + 100, 52.30f) == "E3 +30") << "the next interval refreshes, across the clock wrap";
	EXPECT_TRUE(display.Update(start + 200, -1.0f) == "E3 +30") << "a short dropout keeps the reading";
	EXPECT_TRUE(display.Update(start + 399, -1.0f) == "E3 +30") << "held until the hold time";
	EXPECT_TRUE(display.Update(start + 400, -1.0f).empty()) << "hidden once no note sounds";
	EXPECT_TRUE(display.Update(start + 401, 40.0f) == "E2 +0") << "a new note shows at once";
	display.Reset();
	EXPECT_TRUE(display.Update(start + 402, -1.0f).empty()) << "reset clears the reading";
}
