#include "PickupPositionModel.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {
	using namespace PickupPositionModel;

	constexpr float kSampleRate = 48000.0f;
	constexpr float kScaleMm = 648.0f;
	constexpr std::size_t kOnsetSkip = 240;
	constexpr std::size_t kWindow = 4096;
	constexpr std::array<float, 6> kOpenStrings = { 82.41f, 110.0f, 146.83f, 196.0f, 246.94f, 329.63f };
	// Neck, middle and bridge pickups of a Strat-like guitar, in mm from the bridge.
	constexpr std::array<float, 3> kPickupMm = { 160.0f, 100.0f, 45.0f };

	// Deterministic on every standard library, unlike the std distributions.
	struct Random {
		std::uint32_t state = 12345u;

		float Uniform() {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			return static_cast<float>(state >> 8) / 16777216.0f;
		}

		int Below(int count) {
			return (std::min)(static_cast<int>(Uniform() * static_cast<float>(count)), count - 1);
		}
	};

	struct Pluck {
		float f0 = 110.0f;
		float lengthMm = kScaleMm;
		float pickupMm = 45.0f;
		float pluckMm = 120.0f;
		float gain = 0.5f;
	};

	// An ideal plucked string seen through a velocity pickup: mode k carries sin(k pi pluck / L) sin(k pi pickup / L) / k,
	// with a little inharmonicity, faster decay up the series and a gentle high-frequency roll-off.
	std::vector<float> PluckedNote(const Pluck& pluck, Random& random) {
		constexpr double kTwoPi = 6.283185307179586;
		constexpr double kPi = 3.141592653589793;
		std::vector<double> signal(kOnsetSkip + kWindow, 0.0);
		for (int k = 1; k <= 60; ++k) {
			const double frequency = k * pluck.f0 * std::sqrt(1.0 + 5e-5 * k * k);
			if (frequency > 0.45 * kSampleRate)
				break;

			const double amplitude = std::sin(k * kPi * pluck.pluckMm / pluck.lengthMm)
				* std::sin(k * kPi * pluck.pickupMm / pluck.lengthMm) / k
				/ (1.0 + (frequency / 5000.0) * (frequency / 5000.0));
			const double decay = 1.5 + 0.4 * k;
			for (std::size_t i = 0; i < signal.size(); ++i) {
				const double t = static_cast<double>(i) / kSampleRate;
				signal[i] += amplitude * std::exp(-decay * t) * std::sin(kTwoPi * frequency * t);
			}
		}

		double peak = 1e-9;
		for (const double sample : signal)
			peak = (std::max)(peak, std::fabs(sample));

		std::vector<float> out(signal.size());
		for (std::size_t i = 0; i < signal.size(); ++i) {
			const double noise = (random.Uniform() - 0.5f) * 2e-4;
			out[i] = static_cast<float>(pluck.gain * signal[i] / peak + noise);
		}

		return out;
	}

	NoteInput Window(const std::vector<float>& note, float expectedF0, float lengthMm) {
		NoteInput input{};
		input.samples = std::span<const float>(note).subspan(kOnsetSkip, kWindow);
		input.sampleRate = kSampleRate;
		input.expectedF0 = expectedF0;
		input.vibratingLengthMm = lengthMm;
		return input;
	}

	// A charted single note on a random string and fret, plucked at a random point between 70 and 140 mm.
	NoteFeatures RandomNote(Extractor& extractor, Random& random, std::uint8_t position) {
		const int string = random.Below(6);
		const int fret = random.Below(13);
		Pluck pluck{};
		pluck.f0 = kOpenStrings[string] * std::exp2(static_cast<float>(fret) / 12.0f);
		pluck.lengthMm = VibratingLengthMm(kScaleMm, fret);
		pluck.pickupMm = kPickupMm[position];
		pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
		const auto note = PluckedNote(pluck, random);
		return extractor.Extract(Window(note, pluck.f0, pluck.lengthMm));
	}

	std::vector<Row> TrainingRows(Extractor& extractor, Random& random, std::size_t perPosition) {
		std::vector<Row> rows;
		for (std::uint8_t position = 0; position < kPickupMm.size(); ++position) {
			for (std::size_t i = 0; i < perPosition; ++i) {
				const NoteFeatures features = RandomNote(extractor, random, position);
				if (features.reason == Abstain::None)
					rows.push_back({ features.values, position });
			}
		}

		return rows;
	}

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
