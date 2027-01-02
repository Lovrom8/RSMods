#include "ScoreAttackReturnPolicy.hpp"
#include "LnpSites.hpp"
#include "SeptSites.hpp"

namespace ScoreAttackReturnTests {
	using namespace ScoreAttackReturnPolicy;

	constexpr auto kLas = "las_options";
	constexpr auto kSa = "scoreattack_options";
	constexpr auto kSaList = "scoreattack_songs";
	constexpr auto kLasList = "las_songs";
	constexpr std::uintptr_t kToSa = 0x64497D;
	constexpr std::uintptr_t kToLas = 0x692FC5;
	constexpr std::uintptr_t kMouse = 0x61E18D;
	constexpr std::uintptr_t kBack = 0x5DAD65;

	Result Step(State& state, std::uintptr_t caller, std::string_view target, std::string_view id = "stage") {
		SavedName name{};
		EXPECT_TRUE(name.Save(id));
		return state.Route({ caller, nullptr, &name.name }, target, kToSa, kToLas);
	}

	struct Callers {
		std::uintptr_t toSa;
		std::uintptr_t toLas;
	};

	class ScoreAttackReturnRoutes : public testing::TestWithParam<Callers> {
	protected:
		const std::uintptr_t kToSa = GetParam().toSa;
		const std::uintptr_t kToLas = GetParam().toLas;

		Result Step(State& state, std::uintptr_t caller, std::string_view target,
			std::string_view id = "stage") {
			SavedName name{};
			EXPECT_TRUE(name.Save(id));
			return state.Route({ caller, nullptr, &name.name }, target, kToSa, kToLas);
		}
	};

	INSTANTIATE_TEST_SUITE_P(Builds, ScoreAttackReturnRoutes, testing::Values(
		Callers{ SeptSites::kLasToScoreAttackCall.va + 34, SeptSites::kLearnASongTransitionCall.va + 33 },
		Callers{ 0x1D0000 + LnpSites::kLasToScoreAttackCall.rva + 34,
			0x1D0000 + LnpSites::kLearnASongTransitionCall.rva + 33 },
		Callers{ 0x710000 + LnpSites::kLasToScoreAttackCall.rva + 34,
			0x710000 + LnpSites::kLearnASongTransitionCall.rva + 33 }));

	void ExpectReturn(Result route, Action action, std::string_view id, std::string_view alias, int flag) {
		EXPECT_EQ(route.action, action);
		ASSERT_NE(route.origin, nullptr);
		ASSERT_TRUE(route.origin->ready);
		EXPECT_EQ(route.origin->id.name.View(), id);
		EXPECT_EQ(route.origin->alias.name.View(), alias);
		EXPECT_EQ(route.flag, flag);
	}

	struct Event {
		std::uintptr_t logged;
		const char* target;
		Action expected;
		unsigned depth;
	};

	void Replay(std::initializer_list<Event> events) {
		State state;
		unsigned step = 0;
		for (const auto& event : events) {
			SCOPED_TRACE(++step);
			const auto route = Step(state, event.logged + 5, event.target);
			EXPECT_EQ(route.action, event.expected);
			EXPECT_EQ(state.depth, event.depth);
		}
	}
}

using namespace ScoreAttackReturnTests;

TEST_P(ScoreAttackReturnRoutes, EveryScoreAttackExitRestoresLasAndClearsTheFlag) {
	for (auto caller : { kMouse, kBack }) {
		for (auto target : { kSaList, "main" }) {
			State state;
			Step(state, 0, kLas, "first");
			EXPECT_EQ(Step(state, kToSa, kSa).action, Action::OpenLas);
			Step(state, 0, kLas, "other");
			ExpectReturn(Step(state, caller, target), Action::RedirectLas, "first", kLas, 0);
			EXPECT_EQ(state.depth, 0u);
			EXPECT_EQ(state.las.id.name.View(), "first");
		}
	}
}

TEST_P(ScoreAttackReturnRoutes, EveryLasExitRestoresScoreAttackAndSetsTheFlag) {
	for (auto caller : { kMouse, kBack }) {
		for (auto target : { kSaList, kLasList, "main" }) {
			State state;
			Step(state, 0, kSa, "first");
			EXPECT_EQ(Step(state, kToLas, kLas).action, Action::OpenScoreAttack);
			Step(state, 0, kSa, "other");
			ExpectReturn(Step(state, caller, target), Action::RedirectScoreAttack, "first", kSa, 1);
			EXPECT_EQ(state.depth, 0u);
			EXPECT_EQ(state.scoreAttack.id.name.View(), "first");
		}
	}
}

TEST_P(ScoreAttackReturnRoutes, PauseReviewAndPostSongOptionsKeepTheTripUntilExit) {
	State state;
	Step(state, 0, kLas);
	Step(state, kToSa, kSa);
	for (auto target : { "scoreattack_presongtuner", "pause", "review", kLasList })
		EXPECT_EQ(Step(state, kBack, target).action, Action::Pass);

	EXPECT_EQ(Step(state, 0x74096C, kSa).action, Action::SaveScoreAttack);
	EXPECT_EQ(state.depth, 1u);
	EXPECT_EQ(Step(state, kBack, kSaList).action, Action::RedirectLas);
}

TEST_P(ScoreAttackReturnRoutes, StockBackClosesWithoutOpeningTheReverseTrip) {
	State state;
	Step(state, 0, kLas);
	Step(state, kToSa, kSa);
	EXPECT_EQ(Step(state, kToLas, kLas).action, Action::CloseLas);
	EXPECT_EQ(state.depth, 0u);
	EXPECT_EQ(Step(state, kMouse, kSaList).action, Action::Pass);

	Step(state, kToLas, kLas);
	EXPECT_EQ(Step(state, kToSa, kSa).action, Action::CloseScoreAttack);
	EXPECT_EQ(state.depth, 0u);
	EXPECT_EQ(Step(state, kBack, kSaList).action, Action::Pass);
}

TEST_P(ScoreAttackReturnRoutes, NestedVisitsUnwindOneLevelPerBackAfterPlay) {
	State state;
	Step(state, 0, kLas, "outer");
	Step(state, kToSa, kSa, "inner");
	// The stock reverse caller closes the trip, so seed a separate nested visit.
	state.Open(Mode::ScoreAttack, state.scoreAttack);
	Step(state, 0, kLas, "playing");
	Step(state, 0x74096C, kLas, "review");
	ExpectReturn(Step(state, kMouse, kLasList), Action::RedirectScoreAttack, "inner", kSa, 1);
	EXPECT_EQ(state.depth, 1u);
	ExpectReturn(Step(state, kBack, kSaList), Action::RedirectLas, "outer", kLas, 0);
	EXPECT_EQ(state.depth, 0u);
}

TEST_P(ScoreAttackReturnRoutes, FifthTripDropsOnlyTheOldestOrigin) {
	State state;
	for (auto id : { "a", "b", "c", "d", "e" }) {
		Step(state, 0, kLas, id);
		Step(state, kToSa, kSa);
	}
	ASSERT_EQ(state.depth, 4u);
	for (auto id : { "e", "d", "c", "b" })
		ExpectReturn(Step(state, kBack, "main"), Action::RedirectLas, id, kLas, 0);

	EXPECT_EQ(Step(state, kBack, "main").action, Action::Leave);
}

TEST_P(ScoreAttackReturnRoutes, LeavingForMainInvalidatesBothSavedOrigins) {
	for (auto caller : { kToSa, kToLas }) {
		State state;
		Step(state, 0, kLas);
		Step(state, 0, kSa);
		EXPECT_EQ(Step(state, kBack, "main").action, Action::Leave);
		EXPECT_FALSE(state.las.ready);
		EXPECT_FALSE(state.scoreAttack.ready);
		Step(state, caller, caller == kToSa ? kSa : kLas);
		EXPECT_EQ(state.depth, 0u);
		EXPECT_EQ(Step(state, kMouse, kSaList).action, Action::Pass);
	}
}

TEST_P(ScoreAttackReturnRoutes, MainMenuEntriesNeverCreateTrips) {
	for (auto options : { kLas, kSa }) {
		State state;
		Step(state, 0, options);
		EXPECT_EQ(Step(state, kMouse, kSaList).action, Action::Pass);
		EXPECT_EQ(Step(state, kBack, kLasList).action, Action::Pass);
		EXPECT_EQ(Step(state, kBack, "main").action, Action::Leave);
	}
}

TEST(ScoreAttackReturnPolicy, ReplayCombined272Fed07) {
	Replay({
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00744D94, "las_options", Action::SaveLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00623D1C, "las_options", Action::SaveLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00623D1C, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x00692FC0, "las_options", Action::CloseLas, 0 },
		{ 0x0061E188, "scoreattack_songs", Action::Pass, 0 },
		{ 0x00692FC0, "las_options", Action::OpenScoreAttack, 1 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 1 },
	});
}

TEST(ScoreAttackReturnPolicy, ReplayCombined58A6Bab3) {
	Replay({
		{ 0x00689DD4, "main", Action::Leave, 0 },
		{ 0x006A5335, "scoreattack_options", Action::SaveScoreAttack, 0 },
		{ 0x00692FC0, "las_options", Action::OpenScoreAttack, 1 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 1 },
		{ 0x00644978, "scoreattack_options", Action::CloseScoreAttack, 0 },
		{ 0x005DAD60, "scoreattack_songs", Action::Pass, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x00692FC0, "las_options", Action::CloseLas, 0 },
		{ 0x005DAD60, "main", Action::Leave, 0 },
		{ 0x005DAD60, "main", Action::Leave, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
	});
}

TEST(ScoreAttackReturnPolicy, ReplayCombined7E4Cba2E) {
	Replay({
		{ 0x00689DD4, "main", Action::Leave, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x00692FC0, "las_options", Action::CloseLas, 0 },
		{ 0x005DAD60, "main", Action::Leave, 0 },
		{ 0x006A5335, "scoreattack_options", Action::SaveScoreAttack, 0 },
		{ 0x00740967, "scoreattack_options", Action::SaveScoreAttack, 0 },
		{ 0x00692FC0, "las_options", Action::OpenScoreAttack, 1 },
		{ 0x00740967, "las_options", Action::SaveLas, 1 },
		{ 0x005DAD60, "main", Action::RedirectScoreAttack, 0 },
	});
}

TEST(ScoreAttackReturnPolicy, ReplaySareturn86Ec802DRun2) {
	Replay({
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
		{ 0x005DAD60, "gcpre", Action::Pass, 0 },
		{ 0x005DAD60, "main", Action::Leave, 0 },
		{ 0x00660FBA, "las_songs", Action::Pass, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x0064FA10, "las_options", Action::SaveLas, 0 },
		{ 0x00644978, "scoreattack_options", Action::OpenLas, 1 },
		{ 0x006978BE, "scoreattack_presongtuner", Action::Pass, 1 },
		{ 0x00740967, "scoreattack_options", Action::SaveScoreAttack, 1 },
		{ 0x005DAD60, "scoreattack_songs", Action::RedirectLas, 0 },
		{ 0x006A5335, "scoreattack_options", Action::SaveScoreAttack, 0 },
		{ 0x00692FC0, "las_options", Action::OpenScoreAttack, 1 },
		{ 0x005DAD60, "las_songs", Action::RedirectScoreAttack, 0 },
		{ 0x005DAD60, "main", Action::Leave, 0 },
	});
}
