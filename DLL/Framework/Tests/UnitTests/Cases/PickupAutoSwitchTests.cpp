#include "PickupAutoSwitch.hpp"
#include "Framework/Tests/UnitTests/PickupSynthetic.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace {
	using namespace PickupAutoSwitch;
	using namespace PickupSynthetic;

	constexpr std::uint8_t kNeck = 0;
	constexpr std::uint8_t kMiddle = 1;
	constexpr std::uint8_t kBridge = 2;

	// One three-way model for every case here; fitting it costs as much as a hundred synthetic notes.
	const Model& SyntheticModel() {
		static const Model model = [] {
			Random random{};
			Extractor extractor{};
			return Fit(TrainingRows(extractor, random, 30));
		}();
		return model;
	}

	Vote NoteOver(Extractor& extractor, Random& random, float pickupMm, float toneHz = 5000.0f) {
		const int string = random.Below(6);
		const int fret = random.Below(13);
		return Classify(SyntheticModel(), FingeredNote(extractor, random, string, fret, pickupMm, toneHz));
	}

	// A model with a known baseline, for cases that feed votes directly.
	Model BaselineModel() {
		Model model{};
		model.baselineDistance = 6.0f;
		model.outOfSetDistance = 8.0f;
		return model;
	}

	Vote StrongVote(std::uint8_t position, float distance = 6.0f) {
		Vote vote{};
		vote.reason = Abstain::None;
		vote.position = position;
		vote.posteriors.fill(0.005f);
		vote.posteriors[position] = 0.99f;
		vote.distance = distance;
		return vote;
	}

	Vote OutOfSetVote(float distance = 11.0f) {
		Vote vote = StrongVote(kNeck, distance);
		vote.reason = Abstain::OutOfSet;
		return vote;
	}

	const Fretboard kStandard{ kOpenStrings, kScaleMm, 0, 22 };

	struct ChartedNote {
		NoteFeatures features{};
		Fingering charted{};
		Vote vote{};
	};

	// Fretted at `played` over the pickup while the chart says `charted`, measured at the chart's length.
	ChartedNote PlayAgainstChart(Extractor& extractor, Random& random, Fingering played, Fingering charted, float pickupMm) {
		Pluck pluck{};
		pluck.f0 = FrettedF0(played.string, played.fret);
		pluck.lengthMm = VibratingLengthMm(kScaleMm, played.fret);
		pluck.pickupMm = pickupMm;
		pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
		const auto samples = PluckedNote(pluck, random);

		ChartedNote note{};
		note.features = extractor.Extract(Window(samples, pluck.f0, VibratingLengthMm(kScaleMm, charted.fret)));
		note.charted = charted;
		note.vote = Classify(SyntheticModel(), note.features);
		return note;
	}

	struct GuardedNote {
		Vote vote{};
		bool opposedInSet = false;
		std::size_t scored = 0;
	};

	// The note through the guard against the current position; the extractor must still hold that note.
	GuardedNote Guard(const Extractor& extractor, const ChartedNote& note, std::uint8_t current) {
		GuardedNote result{};
		result.vote = note.vote;
		result.opposedInSet = note.vote.reason == Abstain::None && note.vote.position != current;
		result.scored = GuardAlternateFingering(SyntheticModel(), extractor, note.features, kStandard, note.charted, current,
			result.vote);
		return result;
	}

	Fingering RandomFingering(Random& random) {
		const int string = random.Below(6);
		return { string, random.Below(13) };
	}

	// The same pitch on a neighbouring string, when the standard board has it.
	std::optional<Fingering> NeighbourFingering(Random& random, Fingering played) {
		const bool down = played.string == 5 || (played.string > 0 && random.Uniform() < 0.5f);
		const int string = down ? played.string - 1 : played.string + 1;
		const auto fret = SamePitchFret(kStandard, played, string);
		if (!fret)
			return std::nullopt;

		return Fingering{ string, *fret };
	}

	// Fills the monitor's window with notes the model no longer describes; true once Auto paused.
	bool FeedDrift(AutoSwitch& policy) {
		for (std::size_t i = 0; i < kDriftWindow; ++i)
			policy.Add(OutOfSetVote());

		return policy.Status() == State::InputChanged;
	}
}

TEST(PickupAutoSwitch, SteadyMatchingNotesNeverPause) {
	ASSERT_TRUE(SyntheticModel().trained);
	Random random{ 2024u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kMiddle, OnStaleModel::Pause);

	for (std::size_t i = 0; i < 4 * kDriftWindow; ++i) {
		policy.Add(NoteOver(extractor, random, kPickupMm[kMiddle]));
		ASSERT_EQ(policy.Status(), State::Running) << "note " << i;
	}

	EXPECT_LT(policy.Monitor().MedianDistance() - SyntheticModel().baselineDistance, kDriftDistance);
}

// No switch was made, but the guitar now has a pickup at 130 mm, between the neck and middle combs it was fitted on.
TEST(PickupAutoSwitch, AnotherPickupCombPauses) {
	Random random{ 31u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck, OnStaleModel::Pause);

	for (std::size_t i = 0; i < kDriftWindow + 30 && policy.Status() == State::Running; ++i)
		policy.Add(NoteOver(extractor, random, 130.0f));

	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// The pause is off by default: the same changed comb keeps Auto running, and the monitor still measures the drift.
TEST(PickupAutoSwitch, DefaultPolicyDoesNotPauseOnDrift) {
	Random random{ 31u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck);

	for (std::size_t i = 0; i < kDriftWindow + 30; ++i) {
		policy.Add(NoteOver(extractor, random, 130.0f));
		ASSERT_EQ(policy.Status(), State::Running) << "note " << i;
	}

	EXPECT_GE(policy.Monitor().MedianDistance() - SyntheticModel().baselineDistance, kDriftDistance);
}

// The tone knob turned down on the neck pickup: a low-pass at 800 Hz instead of the pickup's own 5 kHz.
TEST(PickupAutoSwitch, ToneKnobLowPassPauses) {
	Random random{ 47u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck, OnStaleModel::Pause);

	for (std::size_t i = 0; i < kDriftWindow + 30 && policy.Status() == State::Running; ++i)
		policy.Add(NoteOver(extractor, random, kPickupMm[kNeck], 800.0f));

	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// The control for the pause: a switch to another trained position moves the votes, not the distances.
TEST(PickupAutoSwitch, RealSwitchToATrainedPositionIsNotDrift) {
	Random random{ 58u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck, OnStaleModel::Pause);
	for (std::size_t i = 0; i < kDriftWindow; ++i)
		policy.Add(NoteOver(extractor, random, kPickupMm[kNeck]));
	ASSERT_EQ(policy.Position(), kNeck);

	int notesToSwitch = 0;
	for (std::size_t i = 0; i < 2 * kDriftWindow; ++i) {
		policy.Add(NoteOver(extractor, random, kPickupMm[kBridge]));
		ASSERT_EQ(policy.Status(), State::Running) << "note " << i;
		if (policy.Position() != kBridge)
			++notesToSwitch;
	}

	EXPECT_EQ(policy.Position(), kBridge);
	EXPECT_LE(notesToSwitch, 12);
}

TEST(PickupAutoSwitch, PausedPolicyTakesNoEvidence) {
	AutoSwitch policy(BaselineModel(), kNeck, OnStaleModel::Pause);
	ASSERT_TRUE(FeedDrift(policy));

	for (int i = 0; i < 10; ++i)
		EXPECT_FALSE(policy.Add(StrongVote(kBridge)));

	EXPECT_EQ(policy.Position(), kNeck);
	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// Two bridge votes before the pause would make a third switch at once if they survived it.
TEST(PickupAutoSwitch, ResumeClearsTheEvidence) {
	AutoSwitch control(BaselineModel(), kNeck, OnStaleModel::Pause);
	control.Add(StrongVote(kBridge));
	control.Add(StrongVote(kBridge));
	for (int i = 0; i < 10; ++i)
		control.Add(OutOfSetVote());
	ASSERT_EQ(control.Status(), State::Running);
	EXPECT_TRUE(control.Add(StrongVote(kBridge)));

	AutoSwitch policy(BaselineModel(), kNeck, OnStaleModel::Pause);
	policy.Add(StrongVote(kBridge));
	policy.Add(StrongVote(kBridge));
	ASSERT_TRUE(FeedDrift(policy));
	policy.Resume();

	EXPECT_EQ(policy.Status(), State::Running);
	EXPECT_FALSE(policy.Add(StrongVote(kBridge)));
	EXPECT_EQ(policy.Position(), kNeck);
}

TEST(PickupAutoSwitch, ResumeStartsTheWindowOver) {
	AutoSwitch policy(BaselineModel(), kNeck, OnStaleModel::Pause);
	ASSERT_TRUE(FeedDrift(policy));
	policy.Resume();

	for (std::size_t i = 0; i + 1 < kDriftWindow; ++i)
		policy.Add(OutOfSetVote());

	EXPECT_EQ(policy.Status(), State::Running);
	policy.Add(OutOfSetVote());
	EXPECT_EQ(policy.Status(), State::InputChanged);
}

TEST(PickupAutoSwitch, ManualChangeDoesNotResume) {
	AutoSwitch policy(BaselineModel(), kNeck, OnStaleModel::Pause);
	ASSERT_TRUE(FeedDrift(policy));
	policy.Reset(kBridge);

	EXPECT_EQ(policy.Position(), kBridge);
	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// The distance alone, or the out-of-set share alone, is not enough.
TEST(PickupAutoSwitch, PauseNeedsBothTheDistanceRiseAndTheOutOfSetShare) {
	const Model model = BaselineModel();
	StaleModelMonitor highButInside(model);
	StaleModelMonitor fewOutside(model);
	bool paused = false;
	for (std::size_t i = 0; i < 2 * kDriftWindow; ++i) {
		if (highButInside.Observe(StrongVote(kNeck, 7.9f)))
			paused = true;
		if (fewOutside.Observe(i % 4 == 0 ? OutOfSetVote(20.0f) : StrongVote(kNeck, 6.0f)))
			paused = true;
	}

	EXPECT_FALSE(paused);
	EXPECT_GE(highButInside.MedianDistance() - model.baselineDistance, kDriftDistance);
	EXPECT_LT(fewOutside.OutOfSetRate(), kDriftOutOfSetRate);
}

// Clipped notes never reached the model, and a guarded note's distance is the wrong fingering's.
TEST(PickupAutoSwitch, NotesTheModelNeverMeasuredAreNotCounted) {
	for (const Abstain reason : { Abstain::Clipped, Abstain::AlternateFingering }) {
		AutoSwitch policy(BaselineModel(), kNeck, OnStaleModel::Pause);
		Vote vote = OutOfSetVote();
		vote.reason = reason;
		for (std::size_t i = 0; i < 2 * kDriftWindow; ++i)
			policy.Add(vote);

		EXPECT_EQ(policy.Status(), State::Running);
	}
}

TEST(PickupAutoSwitch, ModelWithoutABaselineNeverPauses) {
	AutoSwitch policy(Model{}, kNeck, OnStaleModel::Pause);

	EXPECT_FALSE(FeedDrift(policy));
}

TEST(PickupAutoSwitch, SamePitchFretFollowsTuningCapoAndRange) {
	const Fingering d3{ 1, 5 };
	EXPECT_EQ(SamePitchFret(kStandard, d3, 2), 0);
	EXPECT_EQ(SamePitchFret(kStandard, d3, 0), 10);
	EXPECT_EQ(SamePitchFret(kStandard, d3, 3), std::nullopt);

	Fretboard capo = kStandard;
	capo.capo = 2;
	EXPECT_EQ(SamePitchFret(capo, d3, 2), std::nullopt);
	EXPECT_EQ(SamePitchFret(capo, d3, 0), 10);

	const Fingering e4{ 5, 0 };
	EXPECT_EQ(SamePitchFret(kStandard, e4, 0), std::nullopt);
	Fretboard longNeck = kStandard;
	longNeck.highestFret = 24;
	EXPECT_EQ(SamePitchFret(longNeck, e4, 0), 24);

	constexpr std::array<float, 6> kDropD = { 73.42f, 110.0f, 146.83f, 196.0f, 246.94f, 329.63f };
	const Fretboard dropD{ kDropD, kScaleMm, 0, 22 };
	EXPECT_EQ(SamePitchFret(dropD, d3, 0), 12);
}

TEST(PickupAutoSwitch, RescoringAtTheChartedLengthKeepsTheFeatures) {
	Random random{ 5u };
	Extractor extractor{};
	const NoteFeatures features = FingeredNote(extractor, random, 2, 7, kPickupMm[kNeck]);
	ASSERT_EQ(features.reason, Abstain::None);

	const NoteFeatures same = extractor.AtLength(features, VibratingLengthMm(kScaleMm, 7));
	const NoteFeatures moved = extractor.AtLength(features, VibratingLengthMm(kScaleMm, 2));

	EXPECT_EQ(same.values, features.values);
	EXPECT_NE(moved.values, features.values);
	const auto shape = static_cast<std::ptrdiff_t>(kShapeHarmonics);
	EXPECT_TRUE(std::equal(moved.values.end() - shape, moved.values.end(), features.values.end() - shape));
}

// The case the guard exists for: played over the neck on one string, charted on its neighbour, voted elsewhere.
TEST(PickupAutoSwitch, WrongStringOpposingVotesAbstain) {
	Random random{ 99u };
	Extractor extractor{};
	int opposed = 0;
	int guarded = 0;
	for (int i = 0; i < 150; ++i) {
		const Fingering played = RandomFingering(random);
		const auto chart = NeighbourFingering(random, played);
		if (!chart)
			continue;

		const ChartedNote charted = PlayAgainstChart(extractor, random, played, *chart, kPickupMm[kNeck]);
		const GuardedNote note = Guard(extractor, charted, kNeck);
		EXPECT_LE(note.scored, kOpenStrings.size() - 1);
		if (!note.opposedInSet) {
			EXPECT_EQ(note.scored, 0u);
			continue;
		}

		++opposed;
		if (note.vote.reason == Abstain::AlternateFingering)
			++guarded;
	}

	ASSERT_GE(opposed, 20);
	EXPECT_GE(guarded * 2, opposed);
}

// The control: a real switch to the bridge, charted right, is not hidden by trying the neck on other strings.
// Every note is also judged against the neck, so the abstain share counts all of them, not only the few before the
// policy switches.
TEST(PickupAutoSwitch, GenuineSwitchStillSwitchesWithTheGuard) {
	Random random{ 123u };
	Extractor extractor{};
	AutoSwitch guarded(SyntheticModel(), kNeck);
	AutoSwitch unguarded(SyntheticModel(), kNeck);
	int opposed = 0;
	int abstained = 0;
	int notesGuarded = 0;
	int notesUnguarded = 0;
	for (int i = 0; i < 60; ++i) {
		const Fingering played = RandomFingering(random);
		const ChartedNote note = PlayAgainstChart(extractor, random, played, played, kPickupMm[kBridge]);

		const GuardedNote againstNeck = Guard(extractor, note, kNeck);
		if (againstNeck.opposedInSet)
			++opposed;
		if (againstNeck.vote.reason == Abstain::AlternateFingering)
			++abstained;

		guarded.Add(Guard(extractor, note, guarded.Position()).vote);
		unguarded.Add(note.vote);
		if (guarded.Position() != kBridge)
			++notesGuarded;
		if (unguarded.Position() != kBridge)
			++notesUnguarded;
	}

	EXPECT_EQ(PickupPositionModel::kAgreeingNotes, 3u);
	EXPECT_EQ(guarded.Position(), kBridge);
	EXPECT_LE(notesGuarded, notesUnguarded + 1);
	ASSERT_GE(opposed, 40);
	EXPECT_LE(abstained * 10, opposed);
}

// Open low E: no other string reaches E2, so there is nothing to try.
TEST(PickupAutoSwitch, NoteWithNoLegalAlternativeIsUnaffected) {
	Random random{ 7u };
	Extractor extractor{};
	const NoteFeatures features = FingeredNote(extractor, random, 0, 0, kPickupMm[kBridge]);
	ASSERT_EQ(features.reason, Abstain::None);
	Vote vote = StrongVote(kBridge);

	EXPECT_EQ(GuardAlternateFingering(SyntheticModel(), extractor, features, kStandard, { 0, 0 }, kNeck, vote), 0u);
	EXPECT_EQ(vote.reason, Abstain::None);
}

TEST(PickupAutoSwitch, GuardChecksOnlyConfidentInSetVotesAgainstTheCurrentPosition) {
	Random random{ 8u };
	Extractor extractor{};
	const NoteFeatures features = FingeredNote(extractor, random, 1, 5, kPickupMm[kNeck]);
	ASSERT_EQ(features.reason, Abstain::None);

	for (const Abstain reason : { Abstain::OutOfSet, Abstain::LowConfidence }) {
		Vote vote = StrongVote(kBridge);
		vote.reason = reason;
		EXPECT_EQ(GuardAlternateFingering(SyntheticModel(), extractor, features, kStandard, { 1, 5 }, kNeck, vote), 0u);
		EXPECT_EQ(vote.reason, reason);
	}

	Vote agreeing = StrongVote(kNeck);
	EXPECT_EQ(GuardAlternateFingering(SyntheticModel(), extractor, features, kStandard, { 1, 5 }, kNeck, agreeing), 0u);

	// D3 at string 1 fret 5 is also string 0 fret 10 and open string 2; a vote at distance 0 no alternative beats.
	Vote opposing = StrongVote(kBridge, 0.0f);
	EXPECT_EQ(GuardAlternateFingering(SyntheticModel(), extractor, features, kStandard, { 1, 5 }, kNeck, opposing), 2u);

	Vote offTheBoard = StrongVote(kBridge, 0.0f);
	EXPECT_EQ(GuardAlternateFingering(SyntheticModel(), extractor, features, kStandard, { 6, 5 }, kNeck, offTheBoard), 0u);
}
