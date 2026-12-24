// The checks behind rsmods.hooks, against a fake game: which sites are refused, that a group is hooked whole or not at
// all, and that a jump stays once it is in while callbacks come and go. HookPointTests covers what a hook does,
// PluginHostTests the plugin's side and the mod lifecycle.

#include "Framework/HookGroups.hpp"
#include "Framework/IMod.hpp"
#include "Framework/PatchGroups.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Framework;
using GameVersion::Build;
using InstructionPatch::CapturedSite;

namespace {
	using Bytes = std::vector<std::uint8_t>;

	constexpr std::uint32_t kSteamBase = 0x00400000;
	constexpr std::uint32_t kLearnAndPlayBase = 0x00F70000;
	constexpr std::uint32_t kImageSize = 0x100;
	constexpr std::string_view kFive = "CC CC CC CC CC";

	struct FakeGame {
		std::uintptr_t base = kSteamBase;
		Bytes image = Bytes(kImageSize, 0xCC);
		HookWrite result = HookWrite::Placed;
		int writes = 0;
		std::string lastDescription;
		std::vector<HookPoint*> points;
	} g_game;

	bool ReadGame(std::uintptr_t address, void* destination, std::size_t size) {
		std::memcpy(destination, g_game.image.data() + (address - g_game.base), size);
		return true;
	}

	// Marks each site with the first byte of a jump, when the attempt is told to succeed.
	HookWrite WriteFake(const std::string& description, std::span<const NewHook> hooks) {
		++g_game.writes;
		g_game.lastDescription = description;
		if (g_game.result != HookWrite::Placed)
			return g_game.result;

		for (const NewHook& hook : hooks) {
			g_game.image[hook.site.address - g_game.base] = 0xE9;
			hook.point->original = 0x7000;
			g_game.points.push_back(hook.point);
		}
		return HookWrite::Placed;
	}

	RSHookNext RSCALL Callback(void*, RSHookRegisters*) {
		return RSHookRun;
	}

	RSHookNext RSCALL OtherCallback(void*, RSHookRegisters*) {
		return RSHookSkip;
	}

	class HookOwner final : public IMod {
	public:
		MOD_ID(HookOwner)
	};

	class OtherHookOwner final : public IMod {
	public:
		MOD_ID(OtherHookOwner)
	};

	bool RefusedFor(const std::optional<std::string>& refusal, std::string_view reason) {
		return refusal && refusal->find(reason) != std::string::npos;
	}

	class HookGroupsTest : public testing::Test {
	protected:
		void SetUp() override {
			g_game = {};
			Run(Build::September2022, kSteamBase);
			hooks.Provide(&WriteFake);
		}

		void Run(Build build, std::uint32_t base) {
			g_game.base = base;
			gameSites.Provide({ build, base, kImageSize }, &ReadGame);
		}

		static HookSite Site(std::uint32_t address, std::string_view expected = kFive) {
			return { address, expected, &Callback, nullptr, 0, {} };
		}

		std::optional<std::string> PlaceOne(const IMod& mod, std::string_view name, const HookSite& site) {
			return hooks.Place(mod, name, { &site, 1 });
		}

		GameSites gameSites;
		HookGroups hooks{ gameSites };
		HookOwner owner;
		OtherHookOwner other;
	};
}

TEST_F(HookGroupsTest, HooksEverySiteOfAGroup) {
	int user = 0;
	const std::vector<std::uint32_t> exits = { 0x400080 };
	const std::vector<HookSite> sites = {
		{ 0x400010, kFive, &Callback, &user, 8, exits },
		{ 0x400020, "CC CC CC CC CC CC CC", &OtherCallback, nullptr, 0, {} },
	};
	ASSERT_EQ(hooks.Place(owner, "loop", sites), std::nullopt);
	EXPECT_TRUE(g_game.writes == 1 && g_game.lastDescription == "HookOwner loop") << "in one write that the log can name";
	ASSERT_EQ(g_game.points.size(), 2u);

	const HookPoint& first = *g_game.points[0];
	const HookBinding* binding = first.binding.load();
	ASSERT_NE(binding, nullptr);
	EXPECT_EQ(first.after, 0x400015u);
	EXPECT_EQ(g_game.points[1]->after, 0x400027u);
	EXPECT_TRUE(binding->callback == &Callback && binding->user == &user && binding->argumentBytes == 8);
	EXPECT_EQ(binding->exits, exits);
	EXPECT_EQ(g_game.points[1]->binding.load()->callback, &OtherCallback) << "each site has its own callback";
}

TEST_F(HookGroupsTest, LearnAndPlayAddressesAreOffsets) {
	Run(Build::LearnAndPlayDec2024, kLearnAndPlayBase);

	const std::vector<std::uint32_t> exits = { 0x80 };
	HookSite site = Site(0x10);
	site.exits = exits;
	ASSERT_EQ(PlaceOne(owner, "offset", site), std::nullopt);
	EXPECT_EQ(g_game.points[0]->after, kLearnAndPlayBase + 0x15);
	EXPECT_EQ(g_game.points[0]->binding.load()->exits, (std::vector<std::uint32_t>{ kLearnAndPlayBase + 0x80 }));
}

TEST_F(HookGroupsTest, RefusesAGameItCannotHook) {
	EXPECT_TRUE(RefusedFor(hooks.Place(owner, "empty", {}), "no sites for this game build (Sept 2022)"));

	Run(Build::Unknown, kSteamBase);
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "unknown", Site(0x400010)), "game build"));

	Run(Build::September2022, kSteamBase);
	hooks.Provide(nullptr);
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "outside", Site(0x400010)), "can't hook the game here"));
	EXPECT_EQ(g_game.writes, 0);
}

// The second site differs in its last byte, so the first isn't hooked either.
TEST_F(HookGroupsTest, OneMismatchRefusesTheWholeGroup) {
	const std::vector<HookSite> sites = { Site(0x400010), Site(0x400020, "CC CC CC CC CD") };
	EXPECT_TRUE(RefusedFor(hooks.Place(owner, "mismatch", sites), "0x400020 doesn't hold the expected bytes"));
	EXPECT_EQ(g_game.writes, 0);
	EXPECT_EQ(PlaceOne(other, "later", Site(0x400010)), std::nullopt) << "nothing of it is held";
}

TEST_F(HookGroupsTest, RefusesASpanAJumpDoesNotFit) {
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "short", Site(0x400010, "CC CC CC CC")), "needs 5 to 32 bytes and has 4"));

	std::string many = "CC";
	for (int i = 1; i < 33; ++i)
		many += " CC";
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "long", Site(0x400010, many)), "has 33"));
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "text", Site(0x400010, "CC CC CC CC ??")), "aren't hex bytes"));
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "outside", Site(0x4000FC)), "isn't inside"));
}

TEST_F(HookGroupsTest, RefusesArgumentsNoFunctionHas) {
	HookSite site = Site(0x400010);
	site.argumentBytes = 6;
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "odd", site), "can't have 6 bytes of arguments"));
	site.argumentBytes = 260;
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "many", site), "can't have 260"));
}

TEST_F(HookGroupsTest, RefusesAnExitTheGameCannotTake) {
	const auto placeWithExit = [&](std::uint32_t exit) {
		HookSite site = Site(0x400010);
		site.exits = { &exit, 1 };
		return PlaceOne(owner, "exit", site);
	};

	EXPECT_TRUE(RefusedFor(placeWithExit(0x400100), "exit at 0x400100, outside"));
	EXPECT_TRUE(RefusedFor(placeWithExit(0), "outside"));
	EXPECT_TRUE(RefusedFor(placeWithExit(0x400010), "inside the bytes it replaces")) << "it would never leave the hook";
	EXPECT_TRUE(RefusedFor(placeWithExit(0x400014), "inside the bytes it replaces"));
	EXPECT_EQ(placeWithExit(0x400015), std::nullopt);
}

TEST_F(HookGroupsTest, OneModHoldsASite) {
	ASSERT_EQ(PlaceOne(owner, "first", Site(0x400010)), std::nullopt);

	EXPECT_TRUE(RefusedFor(PlaceOne(other, "same", Site(0x400010)), "overlaps HookOwner's hook first"));
	EXPECT_TRUE(RefusedFor(PlaceOne(other, "tail", Site(0x400014)), "overlaps HookOwner's hook first"));
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "first", Site(0x400040)), "already has a hook group with that name"));
	EXPECT_EQ(PlaceOne(other, "first", Site(0x400015)), std::nullopt) << "touching isn't overlapping, and names are per mod";

	const std::vector<HookSite> selfOverlapping = { Site(0x400040), Site(0x400042) };
	EXPECT_TRUE(RefusedFor(hooks.Place(owner, "self", selfOverlapping), "another site of its group"));
}

TEST_F(HookGroupsTest, PatchesAndHooksKeepOutOfEachOthersSites) {
	PatchGroups patches(gameSites);
	patches.Provide([](std::string, std::vector<CapturedSite>) -> std::unique_ptr<PatchTransaction> {
		class Written final : public PatchTransaction {
			PatchState Commit() override { return PatchState::Replaced; }
			PatchState Restore() override { return PatchState::Original; }
		};
		return std::make_unique<Written>();
	});

	const Bytes replacement{ 0x90 };
	const PatchSite patched{ 0x400010, "CC", replacement };
	ASSERT_EQ(patches.Apply(owner, "bytes", { &patched, 1 }), std::nullopt);
	EXPECT_TRUE(RefusedFor(PlaceOne(other, "hook", Site(0x40000E)), "overlaps HookOwner's patch bytes"));

	ASSERT_EQ(PlaceOne(other, "hook", Site(0x400020)), std::nullopt);
	const PatchSite hooked{ 0x400023, "CC", replacement };
	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "late", { &hooked, 1 }), "overlaps OtherHookOwner's hook hook"));

	ASSERT_TRUE(patches.Revert(owner, "bytes"));
	EXPECT_EQ(PlaceOne(owner, "hook", Site(0x40000E)), std::nullopt) << "a reverted patch frees its site";
}

// Switching a mod off and on must not write to code the game may be running.
TEST_F(HookGroupsTest, AJumpStaysWhenItsCallbackGoes) {
	ASSERT_EQ(PlaceOne(owner, "guard", Site(0x400010)), std::nullopt);
	HookPoint& point = *g_game.points[0];

	EXPECT_TRUE(hooks.Remove(owner, "guard"));
	EXPECT_EQ(point.binding.load(), nullptr) << "no callback starts any more";
	EXPECT_EQ(g_game.image[0x10], 0xE9) << "the jump is still there";
	EXPECT_FALSE(hooks.Remove(owner, "guard")) << "once";

	EXPECT_EQ(PlaceOne(owner, "guard", Site(0x400010)), std::nullopt) << "though the bytes aren't the game's any more";
	EXPECT_NE(point.binding.load(), nullptr);
	EXPECT_EQ(g_game.writes, 1) << "nothing is written again";
}

TEST_F(HookGroupsTest, AnotherModMayTakeOverAFreeJump) {
	ASSERT_EQ(PlaceOne(owner, "guard", Site(0x400010)), std::nullopt);
	hooks.RemoveAll(owner);

	EXPECT_TRUE(RefusedFor(PlaceOne(other, "longer", Site(0x400010, "CC CC CC CC CC CC")), "overlaps HookOwner's hook guard"))
		<< "only over the same instructions";
	HookSite site = Site(0x400010);
	site.callback = &OtherCallback;
	ASSERT_EQ(PlaceOne(other, "guard", site), std::nullopt);
	EXPECT_EQ(g_game.points[0]->binding.load()->callback, &OtherCallback);
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "guard", Site(0x400010)), "overlaps OtherHookOwner's hook guard"));

	const std::vector<HookSite> twice = { Site(0x400040), Site(0x400040) };
	EXPECT_TRUE(RefusedFor(hooks.Place(owner, "twice", twice), "another site of its group"));
}

TEST_F(HookGroupsTest, AGroupMayMixNewAndFreeJumps) {
	ASSERT_EQ(PlaceOne(owner, "one", Site(0x400010)), std::nullopt);
	hooks.RemoveAll(owner);

	const std::vector<HookSite> sites = { Site(0x400010), Site(0x400020) };
	ASSERT_EQ(hooks.Place(owner, "both", sites), std::nullopt);
	ASSERT_EQ(g_game.points.size(), 2u) << "only the second is written";
	EXPECT_TRUE(g_game.points[0]->binding.load() && g_game.points[1]->binding.load());
}

TEST_F(HookGroupsTest, RemoveAllLeavesOtherModsAlone) {
	ASSERT_EQ(PlaceOne(owner, "one", Site(0x400010)), std::nullopt);
	ASSERT_EQ(PlaceOne(other, "two", Site(0x400020)), std::nullopt);
	ASSERT_EQ(PlaceOne(owner, "three", Site(0x400030)), std::nullopt);

	hooks.RemoveAll(owner);
	EXPECT_TRUE(!g_game.points[0]->binding.load() && !g_game.points[2]->binding.load());
	EXPECT_NE(g_game.points[1]->binding.load(), nullptr);
}

TEST_F(HookGroupsTest, AFailedWriteRunsNoCallback) {
	ASSERT_EQ(PlaceOne(owner, "free", Site(0x400040)), std::nullopt);
	hooks.RemoveAll(owner);

	const std::vector<HookSite> sites = { Site(0x400040), Site(0x400010) };
	for (const HookWrite result : { HookWrite::Unmovable, HookWrite::RolledBack }) {
		g_game.result = result;
		EXPECT_NE(hooks.Place(owner, "failed", sites), std::nullopt);
		EXPECT_EQ(g_game.points[0]->binding.load(), nullptr) << "nor one whose jump was there already";
	}

	g_game.result = HookWrite::Placed;
	EXPECT_EQ(hooks.Place(owner, "failed", sites), std::nullopt) << "its name and sites are free";
}

TEST_F(HookGroupsTest, AnUnresolvedWriteKeepsItsSites) {
	g_game.result = HookWrite::Unresolved;
	EXPECT_TRUE(RefusedFor(PlaceOne(owner, "stuck", Site(0x400010)), "couldn't be confirmed"));

	g_game.result = HookWrite::Placed;
	EXPECT_TRUE(RefusedFor(PlaceOne(other, "later", Site(0x400010)), "overlaps a hook of HookOwner stuck"));
	EXPECT_EQ(PlaceOne(owner, "stuck", Site(0x400020)), std::nullopt) << "the mod holds no group by that name";
}

TEST_F(HookGroupsTest, AFailureIsReportedToItsOwnerOnce) {
	ASSERT_EQ(PlaceOne(owner, "guard", Site(0x400010)), std::nullopt);
	EXPECT_EQ(hooks.TakeFailure(owner), std::nullopt);

	HookBinding& binding = *g_game.points[0]->binding.load();
	binding.failed = true;
	EXPECT_EQ(hooks.TakeFailure(other), std::nullopt);
	EXPECT_EQ(hooks.TakeFailure(owner), "hook guard at 0x400010 reported a failure");
	EXPECT_EQ(hooks.TakeFailure(owner), std::nullopt);

	binding.exceptionCode = 0xC0000005;
	binding.failed = true;
	EXPECT_EQ(hooks.TakeFailure(owner), "hook guard at 0x400010 crashed (0xC0000005)");
}

TEST_F(HookGroupsTest, AFailureOutlivesItsGroup) {
	ASSERT_EQ(PlaceOne(owner, "guard", Site(0x400010)), std::nullopt);
	HookBinding& binding = *g_game.points[0]->binding.load();
	binding.failed = true;
	ASSERT_TRUE(hooks.Remove(owner, "guard"));
	EXPECT_EQ(hooks.TakeFailure(owner), "hook guard at 0x400010 reported a failure") << "it failed before it was removed";
	EXPECT_EQ(hooks.TakeFailure(owner), std::nullopt);

	binding.failed = true;
	EXPECT_EQ(hooks.TakeFailure(owner), "hook guard at 0x400010 reported a failure") << "a call was still running";

	binding.failed = true;
	hooks.RemoveAll(owner);
	EXPECT_EQ(hooks.TakeFailure(owner), std::nullopt) << "the mod stopped, and starts afresh";
}
