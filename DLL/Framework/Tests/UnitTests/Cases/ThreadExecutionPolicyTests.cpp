#include "Framework/ThreadExecutionPolicy.hpp"

#include <array>
#include <cstddef>

using Framework::ThreadExecution::CheckResult;

namespace {
	struct FakeOperations {
		std::array<CheckResult, 4> checks{ CheckResult::Clear, CheckResult::Clear,
			CheckResult::Clear, CheckResult::Clear };
		size_t threadCount = 1;
		size_t checkCount = 0;
		unsigned int snapshots = 0;
		unsigned int preparations = 0;
		unsigned int opens = 0;
		unsigned int suspends = 0;
		unsigned int resumes = 0;
		unsigned int delays = 0;
		unsigned int passLimit = 0;
		bool snapshotOk = true;
		bool prepareOk = true;
		bool openOk = true;
		bool suspendOk = true;

		bool Snapshot(size_t) { ++snapshots; return snapshotOk; }
		size_t ThreadCount() const { return threadCount; }
		bool Prepare() { ++preparations; return prepareOk; }
		bool Open(size_t) { ++opens; return openOk; }
		bool Suspend(size_t) { ++suspends; return suspendOk; }
		CheckResult Recheck(size_t) { return checks[checkCount++]; }
		void Resume() { ++resumes; }
		void RetryDelay(size_t) { ++delays; }
		void PassLimit(size_t pass) { passLimit = static_cast<unsigned int>(pass); }
	};
}

TEST(ThreadExecutionPolicy, NoOtherThreadsCommitsWithoutSuspending) {
	FakeOperations operations;
	operations.threadCount = 0;
	bool committed = false;
	EXPECT_TRUE(Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(committed && operations.snapshots == 1 && operations.preparations == 0);
	EXPECT_TRUE(operations.opens == 0 && operations.suspends == 0 && operations.resumes == 0);
}

TEST(ThreadExecutionPolicy, RetryThenCommit) {
	FakeOperations operations;
	operations.checks[0] = CheckResult::Retry;
	bool committed = false;
	EXPECT_TRUE(Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(committed && operations.snapshots == 2 && operations.opens == 2);
	EXPECT_TRUE(operations.suspends == 2 && operations.resumes == 2 && operations.delays == 1);
}

TEST(ThreadExecutionPolicy, RetriesExhaustThePassLimit) {
	FakeOperations operations;
	operations.checks.fill(CheckResult::Retry);
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 3, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.suspends == 3 && operations.resumes == 3);
	EXPECT_TRUE(operations.delays == 2 && operations.passLimit == 3);
}

TEST(ThreadExecutionPolicy, OpenFailure) {
	FakeOperations operations;
	operations.openOk = false;
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.resumes == 1 && operations.suspends == 0);
}

TEST(ThreadExecutionPolicy, SuspendFailure) {
	FakeOperations operations;
	operations.suspendOk = false;
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.resumes == 1 && operations.suspends == 1);
}

TEST(ThreadExecutionPolicy, RecheckFailure) {
	FakeOperations operations;
	operations.checks[0] = CheckResult::Failed;
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.resumes == 1);
}

// The re-check cannot run, so nothing is suspended and nothing is written.
TEST(ThreadExecutionPolicy, PrepareFailure) {
	FakeOperations operations;
	operations.prepareOk = false;
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.opens == 0 && operations.suspends == 0 && operations.resumes == 1);
}

TEST(ThreadExecutionPolicy, SnapshotFailure) {
	FakeOperations operations;
	operations.snapshotOk = false;
	bool committed = false;
	EXPECT_TRUE(!Framework::ThreadExecution::Run(operations, 4, [&] {
		committed = true;
		return true;
	}));
	EXPECT_TRUE(!committed && operations.preparations == 0 && operations.suspends == 0);
}

// A thread born after the snapshot, then one inside a span, then a clear pass that commits
// while suspended.
TEST(ThreadExecutionPolicy, CommitsWhileSuspendedAfterTwoRetries) {
	FakeOperations operations;
	operations.checks[0] = CheckResult::Retry;
	operations.checks[1] = CheckResult::Retry;
	bool committedSuspended = false;
	EXPECT_TRUE(Framework::ThreadExecution::Run(operations, Framework::ThreadExecution::kMaxPasses, [&] {
		committedSuspended = operations.suspends == operations.resumes + 1;
		return true;
	}));
	EXPECT_TRUE(committedSuspended && operations.snapshots == 3 && operations.resumes == 3);
	EXPECT_TRUE(operations.delays == 2);
}
