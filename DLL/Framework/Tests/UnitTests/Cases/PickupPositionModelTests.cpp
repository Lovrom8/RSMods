#include "PickupPositionModel.hpp"
#include "Framework/Tests/UnitTests/PickupSynthetic.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {
	using namespace PickupPositionModel;
	using namespace PickupSynthetic;

	Vote StrongVote(std::uint8_t position) {
		Vote vote{};
		vote.reason = Abstain::None;
		vote.position = position;
		vote.posteriors.fill(0.005f);
		vote.posteriors[position] = 0.99f;
		return vote;
	}
}

TEST(PickupPositionModel, VibratingLengthHalvesAtTheTwelfthFret) {
	EXPECT_FLOAT_EQ(VibratingLengthMm(648.0f, 0), 648.0f);
	EXPECT_NEAR(VibratingLengthMm(648.0f, 12), 324.0f, 0.01f);
}

TEST(PickupPositionModel, CurveDipsAtThePickupDistance) {
	Random random{};
	Extractor extractor{};
	Pluck pluck{};
	pluck.pickupMm = 45.0f;
	pluck.pluckMm = 150.0f;
	const auto note = PluckedNote(pluck, random);
	const NoteFeatures features = extractor.Extract(Window(note, pluck.f0, pluck.lengthMm));
	ASSERT_EQ(features.reason, Abstain::None);

	std::size_t lowest = 0;
	for (std::size_t point = 0; point < 12; ++point) {
		if (features.values[point] < features.values[lowest])
			lowest = point;
	}

	EXPECT_NEAR(CurvePointMm(lowest), 45.0f, 10.0f);
}

TEST(PickupPositionModel, MeasuresThePlayedPitch) {
	Random random{};
	Extractor extractor{};
	Pluck pluck{};
	const auto note = PluckedNote(pluck, random);
	const NoteFeatures features = extractor.Extract(Window(note, pluck.f0, pluck.lengthMm));

	EXPECT_EQ(features.reason, Abstain::None);
	EXPECT_NEAR(features.centsOff, 0.0f, 10.0f);
	EXPECT_GT(features.harmonicity, 0.9f);
}

TEST(PickupPositionModel, ClassifiesHeldOutNotesOnUnseenPluckPoints) {
	Random random{};
	Extractor extractor{};
	const auto rows = TrainingRows(extractor, random, 30);
	const Model model = Fit(rows);
	ASSERT_TRUE(model.trained);
	ASSERT_EQ(model.classes, 3u);

	int voted = 0;
	int right = 0;
	int total = 0;
	for (std::uint8_t position = 0; position < kPickupMm.size(); ++position) {
		for (int i = 0; i < 40; ++i) {
			const Vote vote = Classify(model, RandomNote(extractor, random, position));
			++total;
			if (vote.reason != Abstain::None)
				continue;

			++voted;
			if (vote.position == position)
				++right;
		}
	}

	EXPECT_GT(voted, total / 2);
	EXPECT_GE(static_cast<double>(right) / voted, 0.9);
}

// The control: the same pipeline trained on shuffled labels must not find the pickup.
TEST(PickupPositionModel, ShuffledLabelsStayNearChance) {
	Random random{};
	Extractor extractor{};
	auto rows = TrainingRows(extractor, random, 30);
	for (std::size_t i = rows.size() - 1; i > 0; --i)
		std::swap(rows[i].position, rows[static_cast<std::size_t>(random.Below(static_cast<int>(i + 1)))].position);
	const Model model = Fit(rows);
	ASSERT_TRUE(model.trained);

	int right = 0;
	int total = 0;
	for (std::uint8_t position = 0; position < kPickupMm.size(); ++position) {
		for (int i = 0; i < 40; ++i) {
			const Vote vote = Classify(model, RandomNote(extractor, random, position));
			++total;
			if (vote.position == position)
				++right;
		}
	}

	EXPECT_LT(static_cast<double>(right) / total, 0.5);
}

TEST(PickupPositionModel, NoiseGivesNoVote) {
	Random random{};
	std::vector<float> noise(kOnsetSkip + kWindow);
	for (float& sample : noise)
		sample = (random.Uniform() - 0.5f) * 0.4f;

	Extractor extractor{};
	const NoteFeatures features = extractor.Extract(Window(noise, 110.0f, kScaleMm));

	EXPECT_EQ(features.reason, Abstain::NonPeriodic);
	EXPECT_EQ(Classify(Model{}, features).reason, Abstain::NonPeriodic);
}

TEST(PickupPositionModel, ChartedChordClippingAndWrongPitchAbstain) {
	Random random{};
	Extractor extractor{};
	Pluck pluck{};
	const auto note = PluckedNote(pluck, random);

	NoteInput chord = Window(note, pluck.f0, pluck.lengthMm);
	chord.chord = true;
	EXPECT_EQ(extractor.Extract(chord).reason, Abstain::Chord);

	Pluck loud = pluck;
	loud.gain = 4.0f;
	auto clipped = PluckedNote(loud, random);
	for (float& sample : clipped)
		sample = (std::clamp)(sample, -1.0f, 1.0f);
	EXPECT_EQ(extractor.Extract(Window(clipped, pluck.f0, pluck.lengthMm)).reason, Abstain::Clipped);

	const float sharp = pluck.f0 * std::exp2(70.0f / 1200.0f);
	EXPECT_EQ(extractor.Extract(Window(note, sharp, pluck.lengthMm)).reason, Abstain::OffPitch);
}

// D3 charted on the low E string at fret 10 but played on the open D string: the curve reads the wrong length.
TEST(PickupPositionModel, WrongStringLabelIsFlagged) {
	Random random{};
	Extractor extractor{};
	const Model model = Fit(TrainingRows(extractor, random, 30));
	ASSERT_TRUE(model.trained);

	int flagged = 0;
	const int total = 60;
	for (int i = 0; i < total; ++i) {
		const auto position = static_cast<std::uint8_t>(i % kPickupMm.size());
		Pluck pluck{};
		pluck.f0 = kOpenStrings[2];
		pluck.lengthMm = kScaleMm;
		pluck.pickupMm = kPickupMm[position];
		pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
		const auto note = PluckedNote(pluck, random);
		const Vote vote = Classify(model, extractor.Extract(Window(note, pluck.f0, VibratingLengthMm(kScaleMm, 10))));
		if (vote.reason != Abstain::None || vote.position != position)
			++flagged;
	}

	EXPECT_GE(flagged, total / 2);
}

TEST(PickupPositionModel, FitNeedsTwoPositionsWithEnoughRows) {
	std::vector<Row> rows(kMinimumRowsPerPosition);
	for (std::size_t i = 0; i < rows.size(); ++i)
		rows[i].values.fill(static_cast<float>(i));

	EXPECT_FALSE(Fit(rows).trained);

	rows.push_back(rows.front());
	rows.back().position = 2;
	EXPECT_FALSE(Fit(rows).trained);
}

TEST(PickupPositionModel, UntrainedModelAbstains) {
	NoteFeatures features{};
	EXPECT_EQ(Classify(Model{}, features).reason, Abstain::Untrained);
}

TEST(PickupPositionModel, OneStrongVoteDoesNotSwitch) {
	EvidenceAccumulator evidence(0);

	EXPECT_FALSE(evidence.Add(StrongVote(2)));
	EXPECT_FALSE(evidence.Add(StrongVote(2)));
	EXPECT_EQ(evidence.Current(), 0);
}

TEST(PickupPositionModel, ThreeAgreeingVotesSwitch) {
	EvidenceAccumulator evidence(0);
	evidence.Add(StrongVote(2));
	evidence.Add(StrongVote(2));

	EXPECT_TRUE(evidence.Add(StrongVote(2)));
	EXPECT_EQ(evidence.Current(), 2);
}

TEST(PickupPositionModel, AbstainedVotesAreIgnored) {
	EvidenceAccumulator evidence(0);
	evidence.Add(StrongVote(2));
	evidence.Add(StrongVote(2));
	Vote abstained = StrongVote(2);
	abstained.reason = Abstain::OutOfSet;

	EXPECT_FALSE(evidence.Add(abstained));
	EXPECT_EQ(evidence.Current(), 0);
}

TEST(PickupPositionModel, AlternatingVotesNeverSwitch) {
	EvidenceAccumulator evidence(0);
	for (int i = 0; i < 100; ++i)
		EXPECT_FALSE(evidence.Add(StrongVote(static_cast<std::uint8_t>(1 + i % 2))));

	EXPECT_EQ(evidence.Current(), 0);
}

TEST(PickupPositionModel, WeakAgreementNeedsMoreNotesThanTheMinimum) {
	EvidenceAccumulator evidence(0);
	Vote weak{};
	weak.reason = Abstain::None;
	weak.position = 2;
	weak.posteriors = { 0.2f, 0.0f, 0.8f, 0.0f, 0.0f };

	int notes = 0;
	while (!evidence.Add(weak) && notes < 50)
		++notes;

	EXPECT_GT(notes, 3);
	EXPECT_EQ(evidence.Current(), 2);
}

// A steady 0.65 lean never builds a margin of 6 under the 0.8 leak.
TEST(PickupPositionModel, LeaningVotesNeverSwitch) {
	EvidenceAccumulator evidence(0);
	Vote leaning{};
	leaning.reason = Abstain::None;
	leaning.position = 2;
	leaning.posteriors = { 0.35f, 0.0f, 0.65f, 0.0f, 0.0f };
	for (int i = 0; i < 200; ++i)
		EXPECT_FALSE(evidence.Add(leaning));

	EXPECT_EQ(evidence.Current(), 0);
}

TEST(PickupPositionModel, MarginStaysBetweenSixAndEight) {
	EXPECT_FLOAT_EQ(EvidenceAccumulator(0, 2.0f).Margin(), 6.0f);
	EXPECT_FLOAT_EQ(EvidenceAccumulator(0, 20.0f).Margin(), 8.0f);
}

TEST(PickupPositionModel, ManualResetClearsEvidence) {
	EvidenceAccumulator evidence(0);
	evidence.Add(StrongVote(2));
	evidence.Add(StrongVote(2));
	evidence.Reset(1);

	EXPECT_FALSE(evidence.Add(StrongVote(2)));
	EXPECT_EQ(evidence.Current(), 1);
}

// Calibration records each cell on every position in turn, so row i belongs to position i % 5. Source-order folds
// then hold out one whole position each and the limit measures distances to the wrong classes.
TEST(PickupPositionModel, OutOfSetLimitDoesNotDependOnRowOrder) {
	constexpr std::array<float, 5> kFiveWayMm = { 160.0f, 130.0f, 100.0f, 72.0f, 45.0f };
	constexpr std::size_t kPerPosition = 20;
	Random random{};
	Extractor extractor{};
	std::vector<Row> interleaved;
	for (std::size_t note = 0; note < kPerPosition; ++note) {
		const int string = random.Below(6);
		const int fret = random.Below(13);
		for (std::uint8_t position = 0; position < kFiveWayMm.size(); ++position) {
			const NoteFeatures features = FingeredNote(extractor, random, string, fret, kFiveWayMm[position]);
			ASSERT_EQ(features.reason, Abstain::None);
			interleaved.push_back({ features.values, position });
		}
	}

	std::vector<Row> grouped = interleaved;
	std::stable_sort(grouped.begin(), grouped.end(), [](const Row& a, const Row& b) { return a.position < b.position; });
	const Model fromInterleaved = Fit(interleaved);
	const Model fromGrouped = Fit(grouped);
	ASSERT_TRUE(fromInterleaved.trained);
	ASSERT_TRUE(fromGrouped.trained);

	EXPECT_NEAR(fromInterleaved.outOfSetDistance, fromGrouped.outOfSetDistance, 0.01f * fromGrouped.outOfSetDistance);
	EXPECT_NEAR(fromInterleaved.baselineDistance, fromGrouped.baselineDistance, 0.01f * fromGrouped.baselineDistance);
}
