#include "Framework/StallMonitor.hpp"

#include <chrono>
#include <string>

using Framework::StallMonitor;
using namespace std::chrono_literals;

namespace {
	using Kind = StallMonitor::ReportKind;

	constexpr StallMonitor::clock::time_point kBase{};
	StallMonitor::clock::time_point At(std::chrono::milliseconds offset) { return kBase + offset; }
}

TEST(StallMonitor, IdleNeverReports) {
	StallMonitor m(5s);
	EXPECT_TRUE(!m.Poll(At(60s)).has_value()) << "idle -> nothing";

	m.Enter("AMod", "OnTick", At(0ms));
	m.Leave(At(10ms));
	EXPECT_TRUE(!m.Poll(At(60s)).has_value()) << "short call, polled late -> nothing";
}

TEST(StallMonitor, UnderThresholdNotReported) {
	StallMonitor m(5s);
	m.Enter("AMod", "OnTick", At(0ms));
	EXPECT_TRUE(!m.Poll(At(4999ms)).has_value()) << "running under threshold -> nothing";
}

TEST(StallMonitor, StuckReportedOnceThenRecovered) {
	StallMonitor m(5s);
	m.Enter("AMod", "OnTick", At(0ms));

	// The threshold is inclusive, like the watchdog budget.
	const auto stuck = m.Poll(At(5s));
	EXPECT_TRUE(stuck && stuck->kind == Kind::Stuck) << "at threshold -> stuck";
	EXPECT_TRUE(stuck && stuck->owner == "AMod") << "stuck names owner";
	EXPECT_TRUE(stuck && stuck->where == "OnTick") << "stuck names hook";
	EXPECT_TRUE(stuck && stuck->elapsedMs == 5000) << "stuck reports elapsed";

	EXPECT_TRUE(!m.Poll(At(6s)).has_value()) << "same call not reported twice";
	EXPECT_TRUE(!m.Poll(At(60s)).has_value()) << "still silent much later";

	m.Leave(At(12s));
	const auto recovered = m.Poll(At(13s));
	EXPECT_TRUE(recovered && recovered->kind == Kind::Recovered) << "return after stuck -> recovered";
	EXPECT_TRUE(recovered && recovered->owner == "AMod") << "recovered names owner";
	EXPECT_TRUE(recovered && recovered->where == "OnTick") << "recovered names hook";
	EXPECT_TRUE(recovered && recovered->elapsedMs == 12000) << "recovered reports total run time";

	EXPECT_TRUE(!m.Poll(At(14s)).has_value()) << "recovery reported once";
}

TEST(StallMonitor, NextCallToSameHookIsNewCall) {
	StallMonitor m(5s);
	m.Enter("AMod", "OnTick", At(0ms));
	(void)m.Poll(At(5s));
	m.Leave(At(6s));
	(void)m.Poll(At(7s)); // Recovered

	// The same site stalling again is a separate incident and gets its own report.
	m.Enter("AMod", "OnTick", At(8s));
	const auto again = m.Poll(At(13s));
	EXPECT_TRUE(again && again->kind == Kind::Stuck && again->elapsedMs == 5000) << "same site stuck again -> reported";
}

TEST(StallMonitor, RecoveryComesBeforeNextStall) {
	StallMonitor m(5s);
	m.Enter("AMod", "OnTick", At(0ms));
	(void)m.Poll(At(5s));
	m.Leave(At(6s));

	// A second call stalls before the monitor wakes: recovery first, then the new stall.
	m.Enter("BMod", "Toggle", At(6s));
	const auto first = m.Poll(At(20s));
	EXPECT_TRUE(first && first->kind == Kind::Recovered && first->owner == "AMod") << "recovery reported first";
	const auto second = m.Poll(At(21s));
	EXPECT_TRUE(second && second->kind == Kind::Stuck && second->owner == "BMod"
		&& second->where == "Toggle" && second->elapsedMs == 15000) << "then the new stall";
}

TEST(StallMonitor, StringsOutliveTheCall) {
	StallMonitor m(5s);
	{
		std::string owner = "TempMod";
		std::string where = "OnSongTick";
		m.Enter(owner, where, At(0ms));
		(void)m.Poll(At(5s));
		m.Leave(At(6s));
		owner.assign(owner.size(), 'x');
		where.assign(where.size(), 'x');
	}

	const auto recovered = m.Poll(At(7s));
	EXPECT_TRUE(recovered && recovered->owner == "TempMod" && recovered->where == "OnSongTick")
		<< "recovery keeps names copied at report time";
}

TEST(StallMonitor, ScopeLeavesOnUnwind) {
	StallMonitor m(0s);
	try {
		const StallMonitor::Scope scope(m, "AMod", "OnTick");
		throw 1;
	}
	catch (int) {}

	EXPECT_TRUE(!m.Poll(StallMonitor::clock::now() + 1h).has_value()) << "scope left on throw -> nothing running";
}
