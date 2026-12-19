#include "../../TuningPromptPolicy.hpp"

#include <iostream>
#include <string>

using TuningPromptPolicy::PromptState;
using TuningPromptPolicy::TuningKey;

namespace {
	int g_failures = 0;

	void Check(const std::string& name, bool actual, bool expected) {
		if (actual == expected) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << ": expected " << (expected ? "true" : "false") << "\n";
	}

	TuningKey Key(int lowString, int capo = 0, int cents = 0, int instrument = 1) {
		TuningKey key{};
		key.offsets = { lowString, 0, 0, 0, 0, 0 };
		key.capo = capo;
		key.cents = cents;
		key.instrument = instrument;
		return key;
	}
}

int main() {
	std::cout << "TuningPrompt policy tests\n";

	{
		PromptState state;
		Check("the first song asks", state.Observe(0, Key(0)), true);
		state.Decline();
		Check("not now: the same tuning doesn't ask again", state.Observe(0, Key(0)), false);
		Check("a different tuning asks", state.Observe(0, Key(-2)), true);
		state.Decline();
		Check("going back to the first tuning asks again", state.Observe(0, Key(0)), true);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.Accept();
		Check("yes: still asks until the tuner is left", state.Observe(0, Key(0)), true);
		state.Accept();
		state.TunerFinished(0);
		Check("after the tuner the tuning is handled", state.Observe(0, Key(0)), false);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.TunerFinished(0);
		Check("a tuner the prompt didn't send doesn't count", state.Observe(0, Key(0)), true);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.Decline();
		Check("a capo asks again", state.Observe(0, Key(0, 2)), true);
		state.Decline();
		Check("a different capo fret asks again", state.Observe(0, Key(0, 3)), true);
		state.Decline();
		Check("a cent offset asks again", state.Observe(0, Key(0, 3, -50)), true);
		state.Decline();
		Check("switching to bass asks again", state.Observe(0, Key(0, 3, -50, 2)), true);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.Observe(1, Key(-2));
		Check("two players: second player is tracked", state.SecondPlayerChecked(), true);
		state.Decline();
		Check("two players: first player handled", state.Observe(0, Key(0)), false);
		Check("two players: second player handled", state.Observe(1, Key(-2)), false);
		Check("two players: nothing pending", state.AnyPending(), false);
		state.Observe(0, Key(0));
		Check("a single-player check clears the second player", state.SecondPlayerChecked(), false);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.Decline();
		state.Observe(0, Key(0));
		state.Observe(1, Key(-2));
		Check("only the player who needs it is pending", state.AnyPending(), true);
		state.Accept();
		state.TunerFinished(0);
		Check("an unasked player isn't sent to the tuner", state.Observe(0, Key(0)), false);
		state.TunerFinished(1);
		Check("the asked player is handled after the tuner", state.Observe(1, Key(-2)), false);
	}
	{
		PromptState state;
		state.Observe(0, Key(0));
		state.NotAsking(0);
		Check("an unreadable tuning clears the question", state.AnyPending(), false);
	}
	{
		PromptState state;
		Check("an out-of-range player is ignored", state.Observe(5, Key(0)), false);
		state.Observe(0, Key(0));
		state.Decline();
		state.Reset();
		Check("reset forgets handled tunings", state.Observe(0, Key(0)), true);
	}

	std::cout << (g_failures ? "FAILED" : "ALL PASS") << "\n";
	return g_failures ? 1 : 0;
}
