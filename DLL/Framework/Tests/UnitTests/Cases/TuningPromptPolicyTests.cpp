#include "TuningPromptPolicy.hpp"

using TuningPromptPolicy::PromptState;
using TuningPromptPolicy::TuningKey;

namespace {
	TuningKey Key(int lowString, int capo = 0, int cents = 0, int instrument = 1) {
		TuningKey key{};
		key.offsets = { lowString, 0, 0, 0, 0, 0 };
		key.capo = capo;
		key.cents = cents;
		key.instrument = instrument;
		return key;
	}
}

TEST(TuningPromptPolicy, NotNow) {
	PromptState state;
	EXPECT_TRUE(state.Observe(0, Key(0))) << "the first song asks";
	state.Decline();
	EXPECT_FALSE(state.Observe(0, Key(0))) << "not now: the same tuning doesn't ask again";
	EXPECT_TRUE(state.Observe(0, Key(-2))) << "a different tuning asks";
	state.Decline();
	EXPECT_TRUE(state.Observe(0, Key(0))) << "going back to the first tuning asks again";
}

TEST(TuningPromptPolicy, Yes) {
	PromptState state;
	state.Observe(0, Key(0));
	state.Accept();
	EXPECT_TRUE(state.Observe(0, Key(0))) << "yes: still asks until the tuner is left";
	state.Accept();
	state.TunerFinished(0);
	EXPECT_FALSE(state.Observe(0, Key(0))) << "after the tuner the tuning is handled";
}

TEST(TuningPromptPolicy, UnsentTuner) {
	PromptState state;
	state.Observe(0, Key(0));
	state.TunerFinished(0);
	EXPECT_TRUE(state.Observe(0, Key(0))) << "a tuner the prompt didn't send doesn't count";
}

TEST(TuningPromptPolicy, KeyParts) {
	PromptState state;
	state.Observe(0, Key(0));
	state.Decline();
	EXPECT_TRUE(state.Observe(0, Key(0, 2))) << "a capo asks again";
	state.Decline();
	EXPECT_TRUE(state.Observe(0, Key(0, 3))) << "a different capo fret asks again";
	state.Decline();
	EXPECT_TRUE(state.Observe(0, Key(0, 3, -50))) << "a cent offset asks again";
	state.Decline();
	EXPECT_TRUE(state.Observe(0, Key(0, 3, -50, 2))) << "switching to bass asks again";
}

TEST(TuningPromptPolicy, TwoPlayers) {
	PromptState state;
	state.Observe(0, Key(0));
	state.Observe(1, Key(-2));
	EXPECT_TRUE(state.SecondPlayerChecked()) << "two players: second player is tracked";
	state.Decline();
	EXPECT_FALSE(state.Observe(0, Key(0))) << "two players: first player handled";
	EXPECT_FALSE(state.Observe(1, Key(-2))) << "two players: second player handled";
	EXPECT_FALSE(state.AnyPending()) << "two players: nothing pending";
	state.Observe(0, Key(0));
	EXPECT_FALSE(state.SecondPlayerChecked()) << "a single-player check clears the second player";
}

TEST(TuningPromptPolicy, OnlyAskedPlayerGoesToTuner) {
	PromptState state;
	state.Observe(0, Key(0));
	state.Decline();
	state.Observe(0, Key(0));
	state.Observe(1, Key(-2));
	EXPECT_TRUE(state.AnyPending()) << "only the player who needs it is pending";
	state.Accept();
	state.TunerFinished(0);
	EXPECT_FALSE(state.Observe(0, Key(0))) << "an unasked player isn't sent to the tuner";
	state.TunerFinished(1);
	EXPECT_FALSE(state.Observe(1, Key(-2))) << "the asked player is handled after the tuner";
}

TEST(TuningPromptPolicy, NotAsking) {
	PromptState state;
	state.Observe(0, Key(0));
	state.NotAsking(0);
	EXPECT_FALSE(state.AnyPending()) << "an unreadable tuning clears the question";
}

TEST(TuningPromptPolicy, OutOfRangeAndReset) {
	PromptState state;
	EXPECT_FALSE(state.Observe(5, Key(0))) << "an out-of-range player is ignored";
	state.Observe(0, Key(0));
	state.Decline();
	state.Reset();
	EXPECT_TRUE(state.Observe(0, Key(0))) << "reset forgets handled tunings";
}
