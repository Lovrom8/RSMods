#include "MeasuredTuningPolicy.hpp"
#include "InstrumentPolicy.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

using namespace MeasuredTuning;

namespace {
	// A six-string guitar measured a few cents off E standard.
	Measurement GuitarNearStandard() {
		Measurement measurement;
		measurement.strings = 6;
		measurement.midi = { 40.03f, 44.99f, 50.0f, 55.02f, 58.96f, 63.98f };
		measurement.timestamp = 1798464000;
		return measurement;
	}

	// Feeds one pitch every 16 ms from startMs for durationMs and returns what the last reading answered.
	std::optional<float> Hold(StableReading& reading, std::uint32_t startMs, std::uint32_t durationMs, float midi) {
		std::optional<float> settled;
		for (std::uint32_t at = startMs; at <= startMs + durationMs; at += 16)
			settled = reading.Update(at, midi);
		return settled;
	}

	// Plays one open string into a sweep for a second, as RS_ASIO's synthetic guitar would.
	Sweep::Event Play(Sweep& sweep, std::uint32_t& nowMs, float midi) {
		Sweep::Event last = Sweep::Event::None;
		for (std::uint32_t end = nowMs + 1000; nowMs < end; nowMs += 16) {
			const auto event = sweep.Update(nowMs, midi);
			if (event != Sweep::Event::None)
				last = event;
		}
		for (std::uint32_t end = nowMs + 200; nowMs < end; nowMs += 16)
			sweep.Update(nowMs, -1.0f);

		return last;
	}

	std::string Text(bool (*format)(const Measurement&, std::span<char>), const Measurement& measurement) {
		std::array<char, 160> out{};
		format(measurement, out);
		return out.data();
	}
}

TEST(MeasuredTuning, StandardOpenNotesCoverExtendedInstruments) {
	EXPECT_EQ(StandardOpenNote(false, 6, 0), 40) << "guitar low E2";
	EXPECT_EQ(StandardOpenNote(false, 6, 5), 64) << "guitar high E4";
	EXPECT_EQ(StandardOpenNote(false, 7, 0), 35) << "7-string low B1";
	EXPECT_EQ(StandardOpenNote(false, 7, 1), 40) << "7-string E2 is the chart's low string";
	EXPECT_EQ(StandardOpenNote(false, 8, 0), 30) << "8-string low F#1";
	EXPECT_EQ(StandardOpenNote(true, 4, 0), 28) << "bass E1";
	EXPECT_EQ(StandardOpenNote(true, 5, 0), 23) << "5-string bass low B0";
	EXPECT_EQ(StandardOpenNote(true, 6, 5), 48) << "6-string bass high C3";
}

TEST(MeasuredTuning, FormatsNotesWithCents) {
	std::array<char, 16> out{};
	EXPECT_TRUE(FormatNote(40.03f, out));
	EXPECT_STREQ(out.data(), "E2+3");
	EXPECT_TRUE(FormatNote(62.88f, out));
	EXPECT_STREQ(out.data(), "Eb4-12");
	EXPECT_TRUE(FormatNote(50.0f, out));
	EXPECT_STREQ(out.data(), "D3+0");
	EXPECT_FALSE(FormatNote(-1.0f, out)) << "the game's no-pitch value";
	EXPECT_STREQ(out.data(), "");

	EXPECT_EQ(Text(FormatMeasurement, GuitarNearStandard()), "E2+3 A2-1 D3+0 G3+2 B3-4 E4-2");
	EXPECT_EQ(Text(FormatMeasurement, Measurement{}), "") << "not measured";
}

TEST(MeasuredTuning, StableReadingNeedsHalfASecondOfSteadyPitch) {
	StableReading reading;
	EXPECT_FALSE(Hold(reading, 1000, 400, 40.03f)) << "400 ms is not enough";

	reading.Reset();
	const auto settled = Hold(reading, 1000, 520, 40.03f);
	ASSERT_TRUE(settled);
	EXPECT_NEAR(*settled, 40.03f, 0.001f);

	reading.Reset();
	Hold(reading, 1000, 300, 40.03f);
	EXPECT_FALSE(reading.Update(1316, -1.0f)) << "no pitch restarts the window";
	EXPECT_FALSE(Hold(reading, 1332, 300, 40.03f));

	reading.Reset();
	Hold(reading, 1000, 300, 40.03f);
	EXPECT_FALSE(Hold(reading, 1500, 300, 40.03f)) << "a 200 ms gap restarts the window";

	reading.Reset();
	std::optional<float> wobbling;
	for (std::uint32_t at = 1000, i = 0; at <= 1600; at += 16, ++i)
		wobbling = reading.Update(at, (i % 2) ? 40.10f : 39.95f);
	EXPECT_FALSE(wobbling) << "15 cents of wobble is more than 12";
}

TEST(MeasuredTuning, StableReadingSettlesOnTheNewNoteAfterAChange) {
	StableReading reading;
	Hold(reading, 1000, 600, 40.0f);
	EXPECT_FALSE(Hold(reading, 1616, 300, 40.5f)) << "the window still holds the old note";

	const auto settled = Hold(reading, 1932, 300, 40.5f);
	ASSERT_TRUE(settled) << "once the old note leaves the window";
	EXPECT_NEAR(*settled, 40.5f, 0.001f);
}

TEST(MeasuredTuning, StableReadingSkipsReadingsFromFastFrames) {
	StableReading reading;
	std::optional<float> settled;
	for (std::uint32_t at = 1000; at <= 2000; ++at)
		settled = reading.Update(at, 45.0f);

	ASSERT_TRUE(settled) << "one reading a millisecond still settles and never overflows the window";
	EXPECT_NEAR(*settled, 45.0f, 0.001f);
}

TEST(MeasuredTuning, SweepCapturesEachStringLowFirst) {
	Sweep sweep;
	sweep.Start(false, 6);
	std::uint32_t now = 1000;
	const std::array<float, 6> strings{ 38.02f, 44.99f, 50.0f, 55.02f, 58.96f, 63.98f };
	for (std::size_t i = 0; i < strings.size(); ++i) {
		const auto expected = i + 1 < strings.size() ? Sweep::Event::Captured : Sweep::Event::Finished;
		EXPECT_EQ(Play(sweep, now, strings[i]), expected) << "string " << i;
	}

	const auto measurement = sweep.Result(1798464000);
	ASSERT_TRUE(IsMeasured(measurement));
	EXPECT_EQ(measurement.strings, 6);
	EXPECT_NEAR(measurement.midi[0], 38.02f, 0.001f) << "drop D low string";
	EXPECT_NEAR(measurement.midi[5], 63.98f, 0.001f);
	EXPECT_EQ(measurement.timestamp, 1798464000);
	EXPECT_FALSE(measurement.bass);
}

TEST(MeasuredTuning, SweepResultRecordsTheInstrumentType) {
	Sweep sweep;
	sweep.Start(true, 4);
	std::uint32_t now = 1000;
	const std::array<float, 4> strings{ 28.0f, 33.0f, 38.0f, 43.0f };
	for (const float string : strings)
		Play(sweep, now, string);

	const auto measurement = sweep.Result(1798464000);
	ASSERT_TRUE(IsMeasured(measurement));
	EXPECT_TRUE(measurement.bass);
}

TEST(MeasuredTuning, SweepRejectsTheWrongStringAndOctaveErrors) {
	Sweep sweep;
	sweep.Start(false, 6);
	std::uint32_t now = 1000;
	EXPECT_EQ(Play(sweep, now, 52.0f), Sweep::Event::None) << "an octave above the low E is not the low string";
	EXPECT_EQ(Play(sweep, now, 40.0f), Sweep::Event::Captured);
	EXPECT_EQ(Play(sweep, now, 40.1f), Sweep::Event::None) << "the low string ringing again is not the A string";
	EXPECT_EQ(sweep.CurrentString(), 1);
	EXPECT_FALSE(IsMeasured(sweep.Result(0))) << "an unfinished sweep is no measurement";

	sweep.Cancel();
	EXPECT_FALSE(sweep.Active());
	EXPECT_EQ(sweep.Update(now, 45.0f), Sweep::Event::None);
}

TEST(MeasuredTuning, UniformShiftReachesAHalfStepDown) {
	Target target;
	target.offsets = { -1, -1, -1, -1, -1, -1 };
	const auto solution = Solve(GuitarNearStandard(), false, 6, target, std::nullopt);
	ASSERT_EQ(solution.status, Solution::Status::Solved);
	EXPECT_TRUE(solution.reaches);
	EXPECT_EQ(solution.shiftSemitones, -1);
	EXPECT_LE(std::fabs(solution.leftoverCents), kInTuneCents);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatVerdict(solution, GuitarNearStandard(), false, 6, out));
	EXPECT_STREQ(out.data(), "A uniform shift reaches it: -1 st");
	EXPECT_TRUE(FormatResiduals(solution, out));
	EXPECT_STREQ(out.data(), "-103 -99 -100 -102 -96 -98") << "without a pedal the residual is the whole difference";
}

TEST(MeasuredTuning, NoUniformShiftReachesDropDFromStandard) {
	Target dropD;
	dropD.offsets = { -2, 0, 0, 0, 0, 0 };
	const auto measured = GuitarNearStandard();
	const auto solution = Solve(measured, false, 6, dropD, std::nullopt);
	ASSERT_EQ(solution.status, Solution::Status::Solved);
	EXPECT_FALSE(solution.reaches);
	EXPECT_EQ(solution.shiftSemitones, 0) << "the shift that tunes the five upper strings";
	EXPECT_FALSE(solution.perString[0].shifted);
	EXPECT_NEAR(solution.perString[0].byHandCents, -204.0f, 0.5f) << "-203 c from Drop D, less the +1 c shift";
	EXPECT_TRUE(solution.perString[1].shifted);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatVerdict(solution, measured, false, 6, out));
	EXPECT_STREQ(out.data(), "No uniform shift: +0 st, then E2 -204 c by hand");
}

TEST(MeasuredTuning, AppliedShiftLeavesTheResidual) {
	Target target;
	target.offsets = { -2, -2, -2, -2, -2, -2 };
	const auto measured = GuitarNearStandard();
	const auto applied = Solve(measured, false, 6, target, AppliedCents(-2, false, 440));
	std::array<char, 160> out{};
	EXPECT_TRUE(FormatResiduals(applied, out));
	EXPECT_STREQ(out.data(), "-3 +1 +0 -2 +4 +2");

	const auto wrongPedal = Solve(measured, false, 6, target, AppliedCents(-1, false, 440));
	EXPECT_NEAR(wrongPedal.perString[2].residualCents, -100.0f, 0.5f) << "a TuningOffset one step off shows as -100";
}

TEST(MeasuredTuning, ReferencePitchMovesTheTarget) {
	EXPECT_NEAR(ReferenceCents(432), -31.77f, 0.05f);
	EXPECT_NEAR(ReferenceRemainderCents(432), -31.77f, 0.05f);
	EXPECT_NEAR(ReferenceRemainderCents(220), 0.0f, 0.01f) << "an octave-down reference is in the semitone shift";
	EXPECT_NEAR(AppliedCents(-12, false, 220), -1200.0f, 0.01f);
	EXPECT_NEAR(AppliedCents(0, true, 432), -31.77f, 0.05f) << "a pedal that follows the reference";

	Target a432;
	a432.referenceHz = 432;
	EXPECT_NEAR(TargetNote(a432, 0), 39.682f, 0.001f);
	const auto solution = Solve(GuitarNearStandard(), false, 6, a432, std::nullopt);
	EXPECT_TRUE(solution.reaches);
	EXPECT_NEAR(solution.shiftCents, -33.0f, 4.0f);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatVerdict(solution, GuitarNearStandard(), false, 6, out));
	EXPECT_EQ(std::string(out.data()).rfind("A uniform shift reaches it: -3", 0), 0u) << out.data();
}

TEST(MeasuredTuning, ExtendedInstrumentsSolveOnlyTheChartStrings) {
	Measurement sevenString;
	sevenString.strings = 7;
	sevenString.midi = { 35.0f, 40.0f, 45.0f, 50.0f, 55.0f, 59.0f, 64.0f };
	const auto solution = Solve(sevenString, false, 7, Target{}, std::nullopt);
	ASSERT_EQ(solution.status, Solution::Status::Solved);
	EXPECT_FALSE(solution.perString[0].solved) << "the low B is not in the chart";
	EXPECT_TRUE(solution.reaches);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatResiduals(solution, out));
	EXPECT_STREQ(out.data(), "-- +0 +0 +0 +0 +0 +0");
}

TEST(MeasuredTuning, StaleAndMismatchedProfilesAreNotSolved) {
	const auto measured = GuitarNearStandard();
	EXPECT_EQ(Solve(Measurement{}, false, 6, Target{}, std::nullopt).status, Solution::Status::NotMeasured);
	EXPECT_EQ(Solve(measured, false, 7, Target{}, std::nullopt).status, Solution::Status::Stale);

	Target bassPath;
	bassPath.bass = true;
	const auto mismatch = Solve(measured, false, 6, bassPath, std::nullopt);
	EXPECT_EQ(mismatch.status, Solution::Status::PathMismatch);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatVerdict(Solve(measured, false, 7, Target{}, std::nullopt), measured, false, 7, out));
	EXPECT_STREQ(out.data(), "Measured with 6 strings, profile has 7: measure again");
	EXPECT_TRUE(FormatVerdict(mismatch, measured, false, 6, out));
	EXPECT_STREQ(out.data(), "Profile is a guitar, the song is a bass path");
	EXPECT_FALSE(FormatResiduals(mismatch, out));
}

TEST(MeasuredTuning, AMeasurementOfTheOtherInstrumentTypeIsStale) {
	// A six-string bass has as many strings as a guitar, so the string count alone cannot tell them apart.
	const auto guitar = GuitarNearStandard();
	const auto solution = Solve(guitar, true, 6, Target{ .bass = true }, std::nullopt);
	EXPECT_EQ(solution.status, Solution::Status::Stale);

	std::array<char, 160> out{};
	EXPECT_TRUE(FormatVerdict(solution, guitar, true, 6, out));
	EXPECT_STREQ(out.data(), "Measured on a guitar, profile is a bass: measure again");

	auto bass = guitar;
	bass.bass = true;
	const auto reverse = Solve(bass, false, 6, Target{}, std::nullopt);
	EXPECT_EQ(reverse.status, Solution::Status::Stale);
	EXPECT_TRUE(FormatVerdict(reverse, bass, false, 6, out));
	EXPECT_STREQ(out.data(), "Measured on a bass, profile is a guitar: measure again");
	EXPECT_FALSE(FormatResiduals(reverse, out));
}

TEST(MeasuredTuning, FormatsTheTarget) {
	Target dropD;
	dropD.offsets = { -2, 0, 0, 0, 0, 0 };
	std::array<char, 64> out{};
	EXPECT_TRUE(FormatTarget(dropD, out));
	EXPECT_STREQ(out.data(), "D A D G B E A440");

	Target bass;
	bass.bass = true;
	bass.referenceHz = 432;
	EXPECT_TRUE(FormatTarget(bass, out));
	EXPECT_STREQ(out.data(), "E A D G A432");
}

TEST(MeasuredTuning, ATargetBeyondTheOffsetRangeFormatsAsNothing) {
	Target wild;
	wild.offsets = { 30, 0, 0, 0, 0, 0 };
	std::array<char, 64> out{};
	std::snprintf(out.data(), out.size(), "E2+3 A2-1");
	EXPECT_FALSE(FormatTarget(wild, out));
	EXPECT_STREQ(out.data(), "") << "a failed target never leaves another line's text behind";
}

TEST(MeasuredTuning, ProfileFileKeepsTheMeasurement) {
	InstrumentPolicy::ProfileFile source = InstrumentPolicy::DefaultFile();
	source.instruments[0].tuning = GuitarNearStandard();
	const std::string text = InstrumentPolicy::Serialize(source);
	EXPECT_NE(text.find("instrument.0.tuning.strings=6\n"), std::string::npos);
	EXPECT_NE(text.find("instrument.0.tuning.bass=0\n"), std::string::npos);
	EXPECT_NE(text.find("instrument.0.tuning.0=40.029999\n"), std::string::npos) << text;

	InstrumentPolicy::ProfileFile parsed{};
	ASSERT_TRUE(InstrumentPolicy::Parse(text, parsed));
	const auto& tuning = parsed.instruments[0].tuning;
	EXPECT_EQ(tuning.strings, 6);
	EXPECT_NEAR(tuning.midi[0], 40.03f, 0.0001f);
	EXPECT_NEAR(tuning.midi[5], 63.98f, 0.0001f);
	EXPECT_EQ(tuning.timestamp, 1798464000);
	EXPECT_FALSE(tuning.bass);
}

TEST(MeasuredTuning, ProfileFileKeepsABassMeasurement) {
	InstrumentPolicy::ProfileFile source = InstrumentPolicy::DefaultFile();
	source.instruments[0].tuning = GuitarNearStandard();
	source.instruments[0].tuning.bass = true;

	InstrumentPolicy::ProfileFile parsed{};
	ASSERT_TRUE(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(source), parsed));
	EXPECT_TRUE(parsed.instruments[0].tuning.bass);
}

TEST(MeasuredTuning, AMeasurementWithoutItsInstrumentTypeIsUnmeasured) {
	InstrumentPolicy::ProfileFile source = InstrumentPolicy::DefaultFile();
	source.instruments[0].tuning = GuitarNearStandard();
	std::string text = InstrumentPolicy::Serialize(source);
	const std::string bassLine = "instrument.0.tuning.bass=0\n";
	text.erase(text.find(bassLine), bassLine.size());

	InstrumentPolicy::ProfileFile parsed{};
	ASSERT_TRUE(InstrumentPolicy::Parse(text, parsed));
	EXPECT_FALSE(IsMeasured(parsed.instruments[0].tuning)) << "measure again, so the type is known";
}

TEST(MeasuredTuning, ProfileFileWithoutTuningKeysIsUnmeasured) {
	const std::string text = InstrumentPolicy::Serialize(InstrumentPolicy::DefaultFile());
	EXPECT_EQ(text.find("tuning."), std::string::npos) << "nothing is written for an unmeasured instrument";

	InstrumentPolicy::ProfileFile parsed{};
	ASSERT_TRUE(InstrumentPolicy::Parse(text, parsed));
	EXPECT_FALSE(IsMeasured(parsed.instruments[0].tuning));
}

TEST(MeasuredTuning, MalformedTuningKeysFailTheParse) {
	InstrumentPolicy::ProfileFile source = InstrumentPolicy::DefaultFile();
	source.instruments[0].tuning = GuitarNearStandard();
	const std::string good = InstrumentPolicy::Serialize(source);

	const auto replaced = [&good](const std::string& from, const std::string& to) {
		std::string text = good;
		text.replace(text.find(from), from.size(), to);
		return text;
	};

	InstrumentPolicy::ProfileFile parsed{};
	EXPECT_FALSE(InstrumentPolicy::Parse(replaced("tuning.strings=6", "tuning.strings=9"), parsed)) << "9 strings";
	EXPECT_FALSE(InstrumentPolicy::Parse(replaced("tuning.bass=0", "tuning.bass=2"), parsed)) << "not a type";
	EXPECT_FALSE(InstrumentPolicy::Parse(replaced("tuning.0=40.029999", "tuning.0=nope"), parsed)) << "not a number";
	EXPECT_FALSE(InstrumentPolicy::Parse(replaced("tuning.0=40.029999", "tuning.0=200"), parsed)) << "beyond MIDI";
	EXPECT_FALSE(InstrumentPolicy::Parse(replaced("instrument.0.tuning.5=63.980000\n", ""), parsed)) << "a missing string";
}
