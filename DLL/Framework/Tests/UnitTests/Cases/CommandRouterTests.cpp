#include "Framework/CommandRouter.hpp"
#include "Framework/IMod.hpp"
#include "Framework/MainThreadInbox.hpp"
#include "Framework/ModContext.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <atomic>
#include <chrono>
#include <map>

#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace Framework;
using TestHelpers::CerrCapture;
using TestHelpers::MakeKeyEvent;

namespace {
	class TestMod final : public IMod {
	public:
		std::string_view Id() const override { return "test-mod"; }
	};

	void UseKeys(CommandRouter& router, std::map<std::string, unsigned int> keys) {
		router.SetKeyResolver([keys = std::move(keys)](std::string_view name) {
			const auto it = keys.find(std::string(name));
			return it == keys.end() ? 0u : it->second;
		});
	}


	// Stands in for the registry as the source of owner availability, mirroring its lifecycle rules:
	// Active satisfies both binding kinds; Initialized satisfies only Initialized bindings; anything
	// else (unregistered / gone) satisfies neither. Passed to DispatchPending as the OwnerAvailabilityFn.
	enum class Life { Gone, Initialized, Active };

	struct Owners {
		std::map<const IMod*, Life> life;

		bool operator()(const IMod* mod, Availability required) const {
			const auto it = life.find(mod);
			const Life state = it == life.end() ? Life::Gone : it->second;
			if (state == Life::Active) return true;
			if (state == Life::Initialized) return required == Availability::Initialized;
			return false;
		}
	};
}

TEST(CommandRouter, FirstPhysicalMatchDoesNotFallThrough) {
	CommandRouter router;
	ModContext context;
	TestMod modA;
	TestMod modB;
	int callsA = 0;
	int callsB = 0;
	UseKeys(router, { { "ACommand", 42 }, { "BCommand", 42 } });

	router.BindSetting(&modA, "ACommand", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++callsA; },
		[](const ModContext&, const KeyEvent&) { return false; });
	router.BindSetting(&modB, "BCommand", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++callsB; });
	Owners owner;
	owner.life[&modA] = Life::Active;
	owner.life[&modB] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(42) }, true, owner);

	EXPECT_TRUE(callsA == 0 && callsB == 0) << "false predicate on name-first collision does not fall through";
}

TEST(CommandRouter, UnavailableOwnerVanishesFromCollisionOrder) {
	CommandRouter router;
	ModContext context;
	TestMod modA;
	TestMod modB;
	int callsB = 0;
	UseKeys(router, { { "ACommand", 42 }, { "BCommand", 42 } });

	router.BindSetting(&modA, "ACommand", KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) {});
	router.BindSetting(&modB, "BCommand", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++callsB; });
	Owners owner;
	owner.life[&modA] = Life::Initialized; // initialized-only: its Active binding is unavailable
	owner.life[&modB] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(42) }, true, owner);

	EXPECT_TRUE(callsB == 1) << "inactive mod is removed before physical collision resolution";
}

TEST(CommandRouter, ModifierSnapshotAndFifoArePreserved) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	std::vector<std::string> received;
	UseKeys(router, { { "Held", 9 } });

	router.BindSetting(&mod, "Held", KeyEdge::Down, Availability::Active,
		[&](ModContext&, const KeyEvent& event) {
			received.push_back(std::string(event.control ? "ctrl" : "plain") + (event.repeat ? ":repeat" : ":first"));
		});
	router.BindSetting(&mod, "Held", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("up"); });
	Owners owner;
	owner.life[&mod] = Life::Active;

	router.DispatchPending(context, {
		MakeKeyEvent(9, KeyEdge::Down, true, false),
		MakeKeyEvent(9, KeyEdge::Down, false, true),
		MakeKeyEvent(9, KeyEdge::Up),
	}, true, owner);

	EXPECT_TRUE((received == std::vector<std::string>{ "ctrl:first", "plain:repeat", "up" })) << "modifier snapshots, repeats, and down/up FIFO survive deferred delivery";
}

TEST(CommandRouter, VolumeBindingsUseNormalCollisionOrdering) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	std::vector<std::string> received;
	UseKeys(router, { { "Primary", 7 }, { "MasterVolumeKey", 7 }, { "SongVolumeKey", 7 } });

	router.BindSetting(&mod, "Primary", KeyEdge::Down, Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("primary"); });
	router.BindSetting(&mod, "MasterVolumeKey", KeyEdge::Down, Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("master"); });
	router.BindSetting(&mod, "SongVolumeKey", KeyEdge::Down, Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("song"); });
	Owners owner;
	owner.life[&mod] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(7, KeyEdge::Down) }, true, owner);

	EXPECT_TRUE((received == std::vector<std::string>{ "master" })) << "volume bindings share the normal setting-name collision order";
}

TEST(CommandRouter, OwnerScopedFixedKeyRunsAfterSettingCommands) {
	CommandRouter router;
	ModContext context;
	TestMod settingMod;
	TestMod fixedMod;
	std::vector<std::string> received;
	UseKeys(router, { { "SettingCommand", 46 } });

	router.BindSetting(&settingMod, "SettingCommand", KeyEdge::Up,
		Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("setting"); });
	router.BindKey(&fixedMod, "FixedCommand", 46, KeyEdge::Up,
		Availability::Active,
		[&](ModContext&, const KeyEvent&) { received.push_back("fixed"); },
		[](const ModContext&, const KeyEvent&) { return true; });
	Owners owner;
	owner.life[&settingMod] = Life::Active;
	owner.life[&fixedMod] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(46) }, true, owner);

	EXPECT_TRUE((received == std::vector<std::string>{ "setting", "fixed" })) << "mod-scoped fixed key preserves the post-setting host shortcut pass";

	received.clear();
	owner.life[&fixedMod] = Life::Initialized; // deactivation: its Active binding is no longer available
	router.DispatchPending(context, { MakeKeyEvent(46) }, true, owner);
	EXPECT_TRUE((received == std::vector<std::string>{ "setting" })) << "active gating removes a fixed-key mod during suppression";
}

TEST(CommandRouter, AvailabilityPolicies) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	int activeCalls = 0;
	int initializedCalls = 0;
	UseKeys(router, { { "Active", 1 }, { "Initialized", 2 } });

	router.BindSetting(&mod, "Active", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++activeCalls; });
	router.BindSetting(&mod, "Initialized", KeyEdge::Up, Availability::Initialized,
		[&](ModContext&, const KeyEvent&) { ++initializedCalls; });
	Owners owner;
	owner.life[&mod] = Life::Initialized;

	router.DispatchPending(context, { MakeKeyEvent(1), MakeKeyEvent(2) }, true, owner);
	EXPECT_TRUE(activeCalls == 0 && initializedCalls == 1) << "initialized policy works while active policy is unavailable";

	owner.life[&mod] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(1) }, true, owner);
	owner.life[&mod] = Life::Initialized; // leaving Active drops the active-only binding immediately.
	router.DispatchPending(context, { MakeKeyEvent(1) }, true, owner);
	EXPECT_TRUE(activeCalls == 1) << "active binding is unavailable as soon as deactivation begins";
}

TEST(CommandRouter, LoadingEventsAreDropped) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	int calls = 0;
	UseKeys(router, { { "LoadedOnly", 3 } });
	router.BindSetting(&mod, "LoadedOnly", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++calls; });
	Owners owner;
	owner.life[&mod] = Life::Active;

	router.DispatchPending(context, { MakeKeyEvent(3) }, false, owner); // discarded: game not loaded yet
	router.DispatchPending(context, {}, true, owner);            // nothing retained to replay
	EXPECT_TRUE(calls == 0) << "startup input is discarded rather than replayed after GameLoaded";
}

TEST(CommandRouter, CollisionDiagnosticsOnlyLogChanges) {
	CommandRouter router;
	UseKeys(router, { { "First", 8 }, { "Second", 8 } });
	router.BindSetting(nullptr, "First", KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) {});
	router.BindSetting(nullptr, "Second", KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) {});

	std::string firstRefresh;
	std::string secondRefresh;
	{
		CerrCapture captured;
		router.RefreshDiagnostics();
		firstRefresh = captured.Take();
		router.RefreshDiagnostics();
		secondRefresh = captured.Take();
	}

	EXPECT_TRUE(firstRefresh.find("key collision") != std::string::npos &&
		firstRefresh.find("has first priority when available in the settings pass") != std::string::npos &&
		secondRefresh.empty()) << "same-pass collisions describe availability-sensitive priority and only log once";
}

TEST(CommandRouter, CollisionDiagnosticsDoNotMergeDispatchPasses) {
	CommandRouter router;
	UseKeys(router, { { "SettingCommand", 8 } });
	router.BindSetting(nullptr, "SettingCommand", KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) {});
	router.BindKey(nullptr, "FixedCommand", 8, KeyEdge::Up, Availability::Active,
		[](ModContext&, const KeyEvent&) {});

	std::string output;
	{
		CerrCapture captured;
		router.RefreshDiagnostics();
		output = captured.Take();
	}

	EXPECT_TRUE(output.find("key collision") == std::string::npos)
 << "bindings in independent dispatch passes are not reported as a collision";
}

TEST(CommandRouter, CommandFaultStopsRemainingBatch) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	int calls = 0;
	UseKeys(router, { { "Fault", 4 } });
	router.BindSetting(&mod, "Fault", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) {
			++calls;
			throw std::runtime_error("boom");
		});
	Owners owner;
	owner.life[&mod] = Life::Active;
	router.DispatchPending(context, { MakeKeyEvent(4), MakeKeyEvent(4) }, true, owner);
	const auto faultedMods = router.TakeFaultedMods();

	EXPECT_TRUE(calls == 1 && faultedMods.size() == 1 && faultedMods.front() == &mod) << "throwing command faults its mod and suppresses its remaining queued events";
}

namespace {
	class HoldingMod final : public IMod {
	public:
		std::string_view Id() const override { return "holding-mod"; }
	};

	// A mod whose loop key works while its switch is on, in a song. Something else holds the switch off.
	class HeldFeatureKey : public testing::Test {
	protected:
		static constexpr unsigned int kLoop = 0x59;

		void SetUp() override {
			SettingsSchema().Clear();
			SettingsSchema().Register(&looping, { Toggle(feature, "Looping"), KeyBind("LoopKey", "Loop", "Y") });
			SettingValues().LoadDefaults();
			SettingValues().SetValue(feature, "on");
			SettingValues().Hold(feature, false, holder.Id());

			UseKeys(router, { { "LoopKey", kLoop }, { "HolderKey", kLoop } });
			router.BindSetting(&looping, "LoopKey", KeyEdge::Up, Availability::Active,
				[this](ModContext&, const KeyEvent&) { ++loops; },
				[this](const ModContext& ctx, const KeyEvent&) { return inSong && ctx.IsOn(feature); });
			owners.life[&looping] = Life::Active;
			owners.life[&holder] = Life::Active;
		}

		void TearDown() override {
			SettingsSchema().Clear();
			SettingValues().LoadDefaults();
			(void)Inbox().DrainSettings();
		}

		void Press() { router.DispatchPending(context, { MakeKeyEvent(kLoop) }, true, owners); }

		// A name of its own per test: what the player took back stays theirs for the run.
		const std::string feature = std::string("Looping.") + testing::UnitTest::GetInstance()->current_test_info()->name();
		CommandRouter router;
		ModContext context;
		TestMod looping;
		HoldingMod holder;
		Owners owners;
		bool inSong = true;
		int loops = 0;
	};
}

TEST_F(HeldFeatureKey, TakesTheFeatureBackAndActs) {
	Press();
	EXPECT_EQ(loops, 1) << "with the same press";
	EXPECT_TRUE(SettingValues().IsOn(feature) && !SettingValues().AnyHeld());
	EXPECT_EQ(Inbox().DrainSettings().size(), 1u) << "every mod hears of it";
}

TEST_F(HeldFeatureKey, TakesBackAFeatureWhoseModStopped) {
	owners.life[&looping] = Life::Initialized;
	Press();
	EXPECT_TRUE(loops == 0 && SettingValues().IsOn(feature)) << "its mod starts again on the next tick";
}

TEST_F(HeldFeatureKey, DoesNothingWhereItNeverActs) {
	inSong = false;
	Press();
	EXPECT_TRUE(loops == 0 && SettingValues().IsOff(feature)) << "as when typing in the song search";
}

TEST_F(HeldFeatureKey, DoesNothingForAFeatureThePlayerHasOff) {
	SettingValues().ReleaseAll(holder.Id());
	SettingValues().SetValue(feature, "off");
	SettingValues().Hold(feature, false, holder.Id());
	Press();
	EXPECT_TRUE(loops == 0 && SettingValues().AnyHeld());
	SettingValues().ReleaseAll(holder.Id());
}

TEST_F(HeldFeatureKey, BelongsToTheHolderThatUsesItToo) {
	int own = 0;
	router.BindSetting(&holder, "HolderKey", KeyEdge::Up, Availability::Active, [&](ModContext&, const KeyEvent&) { ++own; });
	Press();
	EXPECT_TRUE(own == 1 && loops == 0) << "a plugin that replaces the feature";
	EXPECT_TRUE(SettingValues().IsOff(feature));
	SettingValues().ReleaseAll(holder.Id());
}
