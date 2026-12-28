#include "Framework/ManagedPatchSet.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <array>
#include <span>
#include <string>

namespace {
	enum class FakeResult { Installed, Original, RollbackIncomplete };

	struct FakeRequest {
		int id = 0;
	};

	struct FakeScript {
		bool prepareOk = true;
		FakeResult commitResult = FakeResult::Installed;
		FakeResult rollbackResult = FakeResult::Original;

		int liveInstances = 0;
		int prepareCalls = 0;
		int commitCalls = 0;
		int rollbackCalls = 0;
		int reportCalls = 0;
		int exclusionCalls = 0;
		std::string lastReportTag;
		size_t lastRequestCount = 0;
	};

	FakeScript* g_script = nullptr;

	class FakePatchSet {
	public:
		FakePatchSet() { ++g_script->liveInstances; }
		~FakePatchSet() { --g_script->liveInstances; }

		void RequireThreadExclusion() noexcept { ++g_script->exclusionCalls; }

		bool Prepare(std::span<const FakeRequest> requests) {
			++g_script->prepareCalls;
			g_script->lastRequestCount = requests.size();
			return g_script->prepareOk;
		}

		FakeResult Commit() noexcept {
			++g_script->commitCalls;
			return g_script->commitResult;
		}

		FakeResult Rollback() noexcept {
			++g_script->rollbackCalls;
			return g_script->rollbackResult;
		}

		void Report(const char* tag) const {
			++g_script->reportCalls;
			g_script->lastReportTag = tag ? tag : "";
		}
	};

	using TestManagedPatchSet = Framework::BasicManagedPatchSet<FakePatchSet, FakeRequest>;
}

TEST(ManagedPatchSet, InstallAndRestoreLifecycle) {
	FakeScript script{};
	g_script = &script;

	const std::array<FakeRequest, 2> requests{ { { 1 }, { 2 } } };
	TestManagedPatchSet managed;
	EXPECT_FALSE(managed.IsInstalled());
	EXPECT_FALSE(managed.IsFaulted());

	EXPECT_EQ(managed.Install("TAG", requests), FakeResult::Installed);
	EXPECT_TRUE(managed.IsInstalled());
	EXPECT_FALSE(managed.IsFaulted());
	EXPECT_EQ(script.liveInstances, 1);
	EXPECT_EQ(script.lastRequestCount, 2u);
	EXPECT_EQ(script.exclusionCalls, 0);
	EXPECT_EQ(script.reportCalls, 1);
	EXPECT_EQ(script.lastReportTag, "TAG");

	// Second Install is a no-op while already installed.
	EXPECT_EQ(managed.Install("TAG", requests), FakeResult::Installed);
	EXPECT_EQ(script.prepareCalls, 1);
	EXPECT_EQ(script.commitCalls, 1);

	EXPECT_EQ(managed.Restore("TAG"), FakeResult::Original);
	EXPECT_FALSE(managed.IsInstalled());
	EXPECT_FALSE(managed.IsFaulted());
	EXPECT_EQ(script.liveInstances, 0);
	EXPECT_EQ(script.rollbackCalls, 1);

	// Restore when already original is a no-op.
	EXPECT_EQ(managed.Restore("TAG"), FakeResult::Original);
	EXPECT_EQ(script.rollbackCalls, 1);
}

TEST(ManagedPatchSet, ForwardsThreadExclusion) {
	FakeScript script{};
	g_script = &script;

	const std::array<FakeRequest, 1> requests{ { { 1 } } };
	TestManagedPatchSet managed;
	EXPECT_EQ(managed.Install("EXCL", requests, true), FakeResult::Installed);
	EXPECT_EQ(script.exclusionCalls, 1);
}

TEST(ManagedPatchSet, PrepareFailureLeavesOriginalAndReleasesSet) {
	FakeScript script{};
	script.prepareOk = false;
	g_script = &script;

	const std::array<FakeRequest, 1> requests{ { { 1 } } };
	TestManagedPatchSet managed;
	EXPECT_EQ(managed.Install("PREP", requests), FakeResult::Original);
	EXPECT_FALSE(managed.IsInstalled());
	EXPECT_FALSE(managed.IsFaulted());
	EXPECT_EQ(script.liveInstances, 0);
	EXPECT_EQ(script.commitCalls, 0);
	EXPECT_EQ(script.reportCalls, 1);
}

TEST(ManagedPatchSet, CommitRollbackIncompleteLatchesFaultAndRetainsSet) {
	FakeScript script{};
	script.commitResult = FakeResult::RollbackIncomplete;
	g_script = &script;

	const std::array<FakeRequest, 1> requests{ { { 1 } } };
	TestManagedPatchSet managed;
	EXPECT_EQ(managed.Install("FAULT", requests), FakeResult::RollbackIncomplete);
	EXPECT_FALSE(managed.IsInstalled());
	EXPECT_TRUE(managed.IsFaulted());
	EXPECT_EQ(script.liveInstances, 1);

	// Subsequent Install and Restore are refused without touching the game.
	EXPECT_EQ(managed.Install("FAULT", requests), FakeResult::RollbackIncomplete);
	EXPECT_EQ(managed.Restore("FAULT"), FakeResult::RollbackIncomplete);
	EXPECT_EQ(script.prepareCalls, 1);
	EXPECT_EQ(script.rollbackCalls, 0);
}

TEST(ManagedPatchSet, RestoreFailureLatchesFaultAndRetainsSet) {
	FakeScript script{};
	script.rollbackResult = FakeResult::RollbackIncomplete;
	g_script = &script;

	const std::array<FakeRequest, 1> requests{ { { 1 } } };
	TestManagedPatchSet managed;
	EXPECT_EQ(managed.Install("RESTORE", requests), FakeResult::Installed);
	EXPECT_EQ(managed.Restore("RESTORE"), FakeResult::RollbackIncomplete);
	EXPECT_FALSE(managed.IsInstalled());
	EXPECT_TRUE(managed.IsFaulted());
	EXPECT_EQ(script.liveInstances, 1);
	EXPECT_EQ(script.reportCalls, 2);

	EXPECT_EQ(managed.Install("RESTORE", requests), FakeResult::RollbackIncomplete);
	EXPECT_EQ(script.prepareCalls, 1);
}
