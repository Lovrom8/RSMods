#include "Framework/CommandRouter.hpp"
#include "Framework/IMod.hpp"
#include "Framework/ModContext.hpp"
#include "Framework/SearchTypingGate.hpp"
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
	// US layout key positions for the search gate tests.
	constexpr unsigned int kScanS = 0x1F;
	constexpr unsigned int kScanT = 0x14;

	KeyEvent AtScan(KeyEvent event, unsigned int scanCode) {
		event.scanCode = scanCode;
		return event;
	}
}

TEST(CommandRouter, DropsTypedKeysWhileTheSongSearchIsOpen) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	std::vector<unsigned int> received;
	UseKeys(router, { { "Letter", 'S' }, { "Function", 0x78 } });

	for (const char* name : { "Letter", "Function" }) {
		router.BindSetting(&mod, name, KeyEdge::Up, Availability::Active,
			[&](ModContext&, const KeyEvent& key) { received.push_back(key.virtualKey); });
	}
	Owners owner;
	owner.life[&mod] = Life::Active;

	SearchTypingGate::Report(true);
	router.DispatchPending(context, { AtScan(MakeKeyEvent('S'), kScanS), MakeKeyEvent(0x78) }, true, owner);
	EXPECT_EQ(received, (std::vector<unsigned int>{ 0x78 })) << "a letter goes to the search box, F9 still dispatches";

	received.clear();
	SearchTypingGate::Report(false);
	router.DispatchPending(context, { AtScan(MakeKeyEvent('S'), kScanS) }, true, owner);
	EXPECT_EQ(received, (std::vector<unsigned int>{ 'S' })) << "the letter dispatches once the search closes";
}

TEST(CommandRouter, DropsTheReleaseOfALetterTypedBeforeTheSearchClosed) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	int calls = 0;
	UseKeys(router, { { "Letter", 'T' } });
	router.BindSetting(&mod, "Letter", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent&) { ++calls; });
	Owners owner;
	owner.life[&mod] = Life::Active;

	SearchTypingGate::Report(true);
	router.DispatchPending(context, { AtScan(MakeKeyEvent('T', KeyEdge::Down), kScanT) }, true, owner);
	SearchTypingGate::Report(false);
	router.DispatchPending(context, { AtScan(MakeKeyEvent('T'), kScanT) }, true, owner);
	EXPECT_EQ(calls, 0) << "the release belongs to the typed letter";

	router.DispatchPending(context, { AtScan(MakeKeyEvent('T', KeyEdge::Down), kScanT), AtScan(MakeKeyEvent('T'), kScanT) }, true, owner);
	EXPECT_EQ(calls, 1) << "a new press is a hotkey again";
}

TEST(CommandRouter, KeepsSyntheticKeysAndChordsWhileTheSongSearchIsOpen) {
	CommandRouter router;
	ModContext context;
	TestMod mod;
	std::vector<unsigned int> received;
	UseKeys(router, { { "Letter", 'S' } });
	router.BindSetting(&mod, "Letter", KeyEdge::Up, Availability::Active,
		[&](ModContext&, const KeyEvent& key) { received.push_back(key.control ? 1000 + key.scanCode : key.scanCode); });
	Owners owner;
	owner.life[&mod] = Life::Active;

	SearchTypingGate::Report(true);
	router.DispatchPending(context, { MakeKeyEvent('S') }, true, owner);
	router.DispatchPending(context, { AtScan(MakeKeyEvent('S', KeyEdge::Up, true), kScanS) }, true, owner);
	SearchTypingGate::Report(false);

	EXPECT_EQ(received, (std::vector<unsigned int>{ 0, 1000 + kScanS })) << "scan code 0 and a Ctrl chord both fire";
}
