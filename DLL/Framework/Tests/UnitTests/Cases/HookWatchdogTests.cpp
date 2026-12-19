#include "Framework/HookWatchdog.hpp"

#include <chrono>

using Framework::HookWatchdog;
using namespace std::chrono_literals;

namespace {
	using clock = HookWatchdog::clock;

	// A fixed base time so every case is deterministic and independent of the real clock.
	constexpr clock::time_point kBase{};
	clock::time_point At(std::chrono::milliseconds offset) { return kBase + offset; }

	// Distinct, stable site identities for the tests.
	const char modA = 0;
	const char modB = 0;
}

TEST(HookWatchdog, UnderBudgetNeverReports) {
	HookWatchdog wd(50ms, 5s);
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 49ms, At(0ms)).has_value()) << "under budget -> no breach";
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 1ms, At(100ms)).has_value()) << "well under budget -> no breach";
}

TEST(HookWatchdog, AtOrOverBudgetReports) {
	HookWatchdog wd(50ms, 5s);

	// Budget is inclusive: exactly at budget is a breach.
	const auto atBudget = wd.Observe(&modA, "OnTick", 50ms, At(0ms));
	EXPECT_TRUE(atBudget.has_value()) << "exactly at budget -> breach";
	EXPECT_TRUE(atBudget && atBudget->elapsedMs == 50) << "first breach reports elapsed";
	EXPECT_TRUE(atBudget && atBudget->budgetMs == 50) << "first breach reports budget";
	EXPECT_TRUE(atBudget && atBudget->suppressed == 0) << "first breach suppressed == 0";
}

TEST(HookWatchdog, RepeatWithinCooldownIsSuppressedThenReported) {
	HookWatchdog wd(50ms, 5s);

	const auto first = wd.Observe(&modA, "OnTick", 200ms, At(0ms));
	EXPECT_TRUE(first && first->suppressed == 0) << "first over-budget reports";

	// Three more breaches inside the 5s cooldown: all silenced, but counted.
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 200ms, At(1000ms)).has_value()) << "2nd within cooldown suppressed";
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 200ms, At(2000ms)).has_value()) << "3rd within cooldown suppressed";
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 200ms, At(4999ms)).has_value()) << "4th within cooldown suppressed";

	// Cooldown boundary is inclusive: at exactly cooldown it reports again, carrying the count.
	const auto next = wd.Observe(&modA, "OnTick", 300ms, At(5000ms));
	EXPECT_TRUE(next.has_value()) << "after cooldown reports again";
	EXPECT_TRUE(next && next->suppressed == 3) << "report carries suppressed count";
	EXPECT_TRUE(next && next->elapsedMs == 300) << "report shows latest elapsed";

	// The suppressed counter resets after a report.
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 300ms, At(6000ms)).has_value()) << "next-again within cooldown suppressed";
	const auto third = wd.Observe(&modA, "OnTick", 300ms, At(10000ms));
	EXPECT_TRUE(third && third->suppressed == 1) << "counter reset after report";
}

TEST(HookWatchdog, SitesAreIndependent) {
	HookWatchdog wd(50ms, 5s);

	// Same mod, different hook names are distinct sites.
	EXPECT_TRUE(wd.Observe(&modA, "OnTick", 100ms, At(0ms)).has_value()) << "modA OnTick first breach";
	EXPECT_TRUE(wd.Observe(&modA, "OnEnabled", 100ms, At(10ms)).has_value()) << "modA OnEnabled is its own site";

	// Same hook name, different mod is a distinct site.
	EXPECT_TRUE(wd.Observe(&modB, "OnTick", 100ms, At(20ms)).has_value()) << "modB OnTick is its own site";

	// modA OnTick again within cooldown is still suppressed (proves the earlier hits didn't
	// bleed across sites).
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 100ms, At(30ms)).has_value()) << "modA OnTick still on cooldown";
}

TEST(HookWatchdog, ForgetClearsState) {
	HookWatchdog wd(50ms, 5s);

	const auto first = wd.Observe(&modA, "OnTick", 100ms, At(0ms));
	EXPECT_TRUE(first && first->suppressed == 0) << "forget: first breach";
	EXPECT_TRUE(!wd.Observe(&modA, "OnTick", 100ms, At(1000ms)).has_value()) << "forget: 2nd suppressed";

	wd.Forget(&modA);

	// After Forget, the site behaves as brand new: reports immediately even inside the old
	// cooldown window, with a zeroed suppressed count.
	const auto afterForget = wd.Observe(&modA, "OnTick", 100ms, At(1500ms));
	EXPECT_TRUE(afterForget.has_value()) << "forget: reports again";
	EXPECT_TRUE(afterForget && afterForget->suppressed == 0) << "forget: suppressed reset to 0";
}

TEST(HookWatchdog, ForgetIsScopedToOneOwner) {
	HookWatchdog wd(50ms, 5s);

	// Both report, and are now on cooldown.
	(void)wd.Observe(&modA, "OnTick", 100ms, At(0ms));
	(void)wd.Observe(&modB, "OnTick", 100ms, At(0ms));

	wd.Forget(&modA);

	// modB's state is untouched: still on cooldown.
	EXPECT_TRUE(!wd.Observe(&modB, "OnTick", 100ms, At(1000ms)).has_value())
		<< "forget one owner leaves the other on cooldown";

	// modA is fresh again.
	EXPECT_TRUE(wd.Observe(&modA, "OnTick", 100ms, At(1000ms)).has_value())
		<< "forgotten owner reports again";
}
