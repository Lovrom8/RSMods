#include "Framework/ConflictResolver.hpp"

#include <set>
#include <string>
#include <unordered_set>
#include <vector>

using Framework::Resolver::Candidate;

namespace {
	using Ids = std::set<std::string>;

	struct Mod {
		std::string id;
		int priority = 0;
		bool enabled = true;
		std::vector<std::string> resources;
	};

	Ids ActiveIds(std::vector<Mod>& mods,
		const std::unordered_set<std::string>& initiallyReserved = {})
	{
		std::vector<Candidate> candidates(mods.size());
		for (size_t i = 0; i < mods.size(); ++i) {
			candidates[i].id = mods[i].id;
			candidates[i].priority = mods[i].priority;
			candidates[i].requested = mods[i].enabled;
			candidates[i].exclusiveResources = &mods[i].resources;
		}
		const auto selected = Framework::Resolver::Resolve(candidates, initiallyReserved);

		Ids result;
		for (size_t i = 0; i < mods.size(); ++i)
			if (selected[i]) result.insert(mods[i].id);
		return result;
	}

	std::string ConflictResource(const std::string& a, const std::string& b) {
		return "conflict:" + (a < b ? a + "|" + b : b + "|" + a);
	}
}

TEST(ConflictResolver, CompatibleMods) {
	std::vector<Mod> mods = { {"A"}, {"B"} };
	EXPECT_EQ(ActiveIds(mods), (Ids{ "A", "B" })) << "compatible mods both active";
}

TEST(ConflictResolver, HigherPriorityWins) {
	std::vector<Mod> mods = {
		{"A", 10, true, {"R"}},
		{"B", 0,  true, {"R"}},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "A" })) << "resource: higher priority wins";
}

TEST(ConflictResolver, ConflictChain) {
	std::vector<Mod> mods = {
		{"A", 0, true, { ConflictResource("A","B") }},
		{"B", 2, true, { ConflictResource("A","B"), ConflictResource("B","C") }},
		{"C", 3, true, { ConflictResource("B","C") }},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "A", "C" })) << "conflict chain resolves to C and A";
}

TEST(ConflictResolver, EqualPriorityTie) {
	std::vector<Mod> mods = {
		{"B", 5, true, {"R"}},
		{"A", 5, true, {"R"}},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "A" })) << "equal priority tie: smaller id wins";
}

TEST(ConflictResolver, DisabledClaimant) {
	std::vector<Mod> mods = {
		{"A", 10, false, {"R"}},
		{"B", 0,  true,  {"R"}},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "B" })) << "disabled claimant frees resource";
}

TEST(ConflictResolver, MultiResourceGreedy) {
	std::vector<Mod> mods = {
		{"A", 5,  true, {"R1", "R2"}},
		{"B", 10, true, {"R2"}},
		{"C", 1,  true, {"R1"}},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "B", "C" })) << "multi-resource greedy blocks A";
}

TEST(ConflictResolver, DropPedalWinsTuningController) {
	std::vector<Mod> mods = {
		{"DropPedal",   10, true, {"tuning-controller"}},
		{"MidiAutoTune", 0, true, {"tuning-controller"}},
	};
	EXPECT_EQ(ActiveIds(mods), (Ids{ "DropPedal" })) << "DropPedal wins tuning-controller";
}

// Seeded reservation from the ledger (CC effect holds a resource the mod wants).
TEST(ConflictResolver, SeededReservationBlocksMod) {
	std::vector<Mod> mods = {
		{"VolumeControl", 5, true, {"player-volume"}},
	};
	EXPECT_EQ(ActiveIds(mods, { "player-volume" }), (Ids{})) << "mod blocked by seeded CC reservation";
}

TEST(ConflictResolver, SeededReservationBlocksOnlyConflict) {
	std::vector<Mod> mods = {
		{"A", 10, true, {"R"}},
		{"B", 0,  true, {"S"}},
	};
	// Only A is blocked; B claims a different resource and still wins.
	EXPECT_EQ(ActiveIds(mods, { "R" }), (Ids{ "B" })) << "seeded reservation blocks only the conflicting mod";
}

TEST(ConflictResolver, EmptyReservation) {
	std::vector<Mod> mods = {
		{"A", 0, true, {"R"}},
	};
	// Empty initiallyReserved is a no-op: same result as calling without the param.
	EXPECT_EQ(ActiveIds(mods, {}), (Ids{ "A" })) << "empty initiallyReserved is a no-op";
}
