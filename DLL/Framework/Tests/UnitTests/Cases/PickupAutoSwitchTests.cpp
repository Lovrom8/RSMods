#include "PickupAutoSwitch.hpp"
#include "Framework/Tests/UnitTests/PickupSynthetic.h"

#include <cstddef>
#include <cstdint>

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
	AutoSwitch policy(SyntheticModel(), kMiddle);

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
	AutoSwitch policy(SyntheticModel(), kNeck);

	for (std::size_t i = 0; i < kDriftWindow + 30 && policy.Status() == State::Running; ++i)
		policy.Add(NoteOver(extractor, random, 130.0f));

	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// The tone knob turned down on the neck pickup: a low-pass at 800 Hz instead of the pickup's own 5 kHz.
TEST(PickupAutoSwitch, ToneKnobLowPassPauses) {
	Random random{ 47u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck);

	for (std::size_t i = 0; i < kDriftWindow + 30 && policy.Status() == State::Running; ++i)
		policy.Add(NoteOver(extractor, random, kPickupMm[kNeck], 800.0f));

	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// The control for the pause: a switch to another trained position moves the votes, not the distances.
TEST(PickupAutoSwitch, RealSwitchToATrainedPositionIsNotDrift) {
	Random random{ 58u };
	Extractor extractor{};
	AutoSwitch policy(SyntheticModel(), kNeck);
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
	AutoSwitch policy(BaselineModel(), kNeck);
	ASSERT_TRUE(FeedDrift(policy));

	for (int i = 0; i < 10; ++i)
		EXPECT_FALSE(policy.Add(StrongVote(kBridge)));

	EXPECT_EQ(policy.Position(), kNeck);
	EXPECT_EQ(policy.Status(), State::InputChanged);
}

// Two bridge votes before the pause would make a third switch at once if they survived it.
TEST(PickupAutoSwitch, ResumeClearsTheEvidence) {
	AutoSwitch control(BaselineModel(), kNeck);
	control.Add(StrongVote(kBridge));
	control.Add(StrongVote(kBridge));
	for (int i = 0; i < 10; ++i)
		control.Add(OutOfSetVote());
	ASSERT_EQ(control.Status(), State::Running);
	EXPECT_TRUE(control.Add(StrongVote(kBridge)));

	AutoSwitch policy(BaselineModel(), kNeck);
	policy.Add(StrongVote(kBridge));
	policy.Add(StrongVote(kBridge));
	ASSERT_TRUE(FeedDrift(policy));
	policy.Resume();

	EXPECT_EQ(policy.Status(), State::Running);
	EXPECT_FALSE(policy.Add(StrongVote(kBridge)));
	EXPECT_EQ(policy.Position(), kNeck);
}

TEST(PickupAutoSwitch, ResumeStartsTheWindowOver) {
	AutoSwitch policy(BaselineModel(), kNeck);
	ASSERT_TRUE(FeedDrift(policy));
	policy.Resume();

	for (std::size_t i = 0; i + 1 < kDriftWindow; ++i)
		policy.Add(OutOfSetVote());

	EXPECT_EQ(policy.Status(), State::Running);
	policy.Add(OutOfSetVote());
	EXPECT_EQ(policy.Status(), State::InputChanged);
}

TEST(PickupAutoSwitch, ManualChangeDoesNotResume) {
	AutoSwitch policy(BaselineModel(), kNeck);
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

TEST(PickupAutoSwitch, NotesTheModelNeverMeasuredAreNotCounted) {
	AutoSwitch policy(BaselineModel(), kNeck);
	Vote clipped = OutOfSetVote();
	clipped.reason = Abstain::Clipped;
	for (std::size_t i = 0; i < 2 * kDriftWindow; ++i)
		policy.Add(clipped);

	EXPECT_EQ(policy.Status(), State::Running);
}

TEST(PickupAutoSwitch, ModelWithoutABaselineNeverPauses) {
	AutoSwitch policy(Model{}, kNeck);

	EXPECT_FALSE(FeedDrift(policy));
}
