// The registry under test drives the framework's process-wide singletons (Draw(), Menus(), AudioInput(),
// Commands(), Inbox(), Stalls(), Ledger(), SettingsSchema()), and the cases lean on what earlier ones left
// there (the key resolver, the audio chain: AudioFaultFaultsMod runs last because it fixes the shared chain).
// So the suite runs in a process of its own ("Isolated"), in the old main()'s order: run the whole suite.

#include "Framework/Framework.hpp"
#include "Framework/ResourceLedger.hpp"

#include "Framework/Tests/UnitTests/TestDrawTypes.h"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <iomanip>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using Framework::ModRegistry;
using Framework::GamePhase;
using TestHelpers::MakeKeyEvent;

namespace {
	std::vector<std::string> g_events;
	std::mutex g_eventsMutex;

	void RecordEvent(std::string event) {
		std::lock_guard<std::mutex> lock(g_eventsMutex);
		g_events.push_back(std::move(event));
	}

	void ClearEvents() {
		std::lock_guard<std::mutex> lock(g_eventsMutex);
		g_events.clear();
	}

	int IndexOf(const std::string& e) {
		std::lock_guard<std::mutex> lock(g_eventsMutex);
		for (int i = 0; i < (int)g_events.size(); ++i) if (g_events[i] == e) return i;
		return -1;
	}
	bool Has(const std::string& e) { return IndexOf(e) >= 0; }
	bool EventsEmpty() {
		std::lock_guard<std::mutex> lock(g_eventsMutex);
		return g_events.empty();
	}

	// The events recorded so far.
	std::vector<std::string> Events() {
		std::lock_guard<std::mutex> lock(g_eventsMutex);
		return g_events;
	}
}

namespace {
	class TestMod : public Framework::IMod {
	public:
		std::string id;
		std::string tag;
		bool enabled = true;
		bool limited = false;
		int prio = 0;
		std::vector<std::string> claimStrings;
		std::string throwOn;
		bool recordDestruction = false;
		std::string commandSetting;
		Framework::Availability availability = Framework::Availability::Active;
		int commandCalls = 0;
		bool lastCommandControl = false;
		bool probeStall = false;   // Poll the stall monitor from inside OnTick and the command.
		bool throwInIsEnabled = false;
		bool throwingInterceptor = false; // Registers a draw interceptor that throws.
		bool hasOverlay = false;          // Registers an ImGui overlay.
		Framework::IInputProcessor* processor = nullptr; // Added to the audio input chain.
		std::optional<Framework::StallMonitor::Report> stallInTick;
		std::optional<Framework::StallMonitor::Report> stallInCommand;

		explicit TestMod(std::string i) : id(std::move(i)), tag(id) {}
		~TestMod() override {
			if (recordDestruction)
				RecordEvent(tag + ":destroy");
		}

		std::string_view Id() const override { return id; }
		bool IsLimited() const override { return limited; }
		bool IsEnabled(const Framework::ModContext&) const override {
			if (throwInIsEnabled) throw std::runtime_error("injected failure in IsEnabled");
			return enabled;
		}
		int Priority() const override { return prio; }

		std::vector<std::string_view> ClaimsExclusive() const override {
			std::vector<std::string_view> v; for (auto& s : claimStrings) v.push_back(s); return v;
		}

		Framework::SettingDefs declaredSettings;
		Framework::SettingDefs Settings() const override { return declaredSettings; }

		void OnInitialize(Framework::ModContext& c) override {
			Rec("OnInitialize");
			if (throwingInterceptor) {
				c.Draw().Register("boom", 0, Framework::DrawPath::Indexed, [](Framework::DrawContext&) -> Framework::DrawResult {
					throw std::runtime_error("injected failure in a draw interceptor");
				});
			}
			if (hasOverlay) c.Menu().RegisterOverlay("hud", 0, [] {});
			if (processor) c.Audio().AddInputProcessor(*processor);
			if (!commandSetting.empty()) {
				c.Commands().BindSetting(commandSetting, Framework::KeyEdge::Up, availability,
					[this](Framework::ModContext&, const Framework::KeyEvent& event) {
						++commandCalls;
						lastCommandControl = event.control;
						if (probeStall) stallInCommand = ProbeStall();
					});
			}
		}
		void OnShutdown(Framework::ModContext&) override { Rec("OnShutdown"); }
		void OnSettingsChanged(Framework::ModContext&) override { Rec("OnSettingsChanged"); }
		void OnEnabled(Framework::ModContext&) override { Rec("OnEnabled"); }
		void OnDisabled(Framework::ModContext&) override { Rec("OnDisabled"); }
		void OnTick(Framework::ModContext&) override {
			Rec("OnTick");
			if (probeStall) stallInTick = ProbeStall();
		}
		void OnMenuTick(Framework::ModContext&) override { Rec("OnMenuTick"); }
		void OnSongEnter(Framework::ModContext&) override { Rec("OnSongEnter"); }
		void OnSongTick(Framework::ModContext&) override { Rec("OnSongTick"); }
		void OnSongExit(Framework::ModContext&) override { Rec("OnSongExit"); }

	private:
		// An hour on, whatever call is in flight is past the threshold.
		static std::optional<Framework::StallMonitor::Report> ProbeStall() {
			return Framework::Stalls().Poll(std::chrono::steady_clock::now() + std::chrono::hours(1));
		}

		void Rec(const char* hook) {
			RecordEvent(tag + ":" + hook);
			if (throwOn == hook) throw std::runtime_error("injected failure in " + std::string(hook));
		}
	};

	TestMod* Add(ModRegistry& reg, const std::string& id, bool enabled = true, int prio = 0) {
		auto m = std::make_unique<TestMod>(id);
		m->enabled = enabled;
		m->prio = prio;
		TestMod* raw = m.get();
		reg.Register(std::move(m));
		return raw;
	}
}

namespace {
	void DrainStalls
() {
		while (Framework::Stalls().Poll(std::chrono::steady_clock::now())) {}
	}

	const Framework::ModStatus* FindStatus(const std::vector<Framework::ModStatus>& snap, const std::string& id) {
		for (const auto& s : snap) if (s.id == id) return &s;
		return nullptr;
	}

	// Writes NaN into every block it's given.
	class PoisonProcessor : public Framework::IInputProcessor {
	public:
		void Prepare(std::uint32_t, const Framework::CaptureFormat&) override {}
		bool Process(std::uint32_t, float* const* channels, std::uint32_t, std::uint32_t, bool) noexcept override {
			channels[0][0] = std::numeric_limits<float>::quiet_NaN();
			return true;
		}
		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return 0; }
	};
}

TEST(StateMachineIsolated, InitializeFaultIsIsolated) {
	ClearEvents();
	ModRegistry reg;
	TestMod* a = Add(reg, "A"); a->throwOn = "OnInitialize";
	Add(reg, "B");
	reg.DispatchInitialize();
	EXPECT_TRUE(Has("A:OnInitialize")) << "A initialization attempted";
	EXPECT_TRUE(Has("B:OnInitialize")) << "B unaffected by A's initialization fault";
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(!Has("A:OnEnabled") && Has("B:OnEnabled")) << "initialization fault prevents only A from activating";
	reg.Shutdown();
}

TEST(StateMachineIsolated, ActivateInMenu) {
	ClearEvents();
	ModRegistry reg;
	Add(reg, "M");
	reg.DispatchInitialize();
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "M:OnEnabled", "M:OnTick", "M:OnMenuTick" })) << "activate in menu: no song edges";
	reg.Shutdown();
}

TEST(StateMachineIsolated, EnableMidSong) {
	ClearEvents();
	ModRegistry reg;
	Add(reg, "S");
	reg.DispatchInitialize();
	ClearEvents();
	reg.Tick(GamePhase::Song);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnEnabled", "S:OnSongEnter", "S:OnTick", "S:OnSongTick" })) << "enable mid-song fires OnSongEnter";
	reg.Shutdown();
}

TEST(StateMachineIsolated, DisableMidSong) {
	ClearEvents();
	ModRegistry reg;
	TestMod* s = Add(reg, "S");
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Song);
	ClearEvents();
	s->enabled = false;
	reg.Tick(GamePhase::Song);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnSongExit", "S:OnDisabled" })) << "disable mid-song: OnSongExit before OnDisabled";
	reg.Shutdown();
}

TEST(StateMachineIsolated, ReenableAfterDisable) {
	ClearEvents();
	ModRegistry reg;
	TestMod* s = Add(reg, "S");
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);
	s->enabled = false;
	reg.Tick(GamePhase::Menu);
	ClearEvents();
	s->enabled = true;
	reg.Tick(GamePhase::Song);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnEnabled", "S:OnSongEnter", "S:OnTick", "S:OnSongTick" })) << "disabled mod reactivates through the shared inactive state";
	reg.Shutdown();
}

TEST(StateMachineIsolated, DisabledSameTickAsSongExit) {
	ClearEvents();
	ModRegistry reg;
	TestMod* s = Add(reg, "S");
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Song);
	ClearEvents();
	s->enabled = false;
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("S:OnSongExit") && Has("S:OnDisabled")) << "OnSongExit not missed when disabled on song-exit tick";
	EXPECT_TRUE(IndexOf("S:OnSongExit") < IndexOf("S:OnDisabled")) << "OnSongExit ordered before OnDisabled";
	reg.Shutdown();
}

TEST(StateMachineIsolated, ConflictSuppressionOrder) {
	ClearEvents();
	ModRegistry reg;
	TestMod* a = Add(reg, "A", true, 1);
	TestMod* b = Add(reg, "B", false, 2);
	a->claimStrings = { "R" };
	b->claimStrings = { "R" };
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("A:OnEnabled") && !Has("B:OnEnabled")) << "A active alone";
	ClearEvents();
	b->enabled = true;
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("A:OnDisabled")) << "loser A gets OnDisabled on suppression";
	EXPECT_TRUE(Has("B:OnEnabled")) << "winner B activates";
	EXPECT_TRUE(IndexOf("A:OnDisabled") < IndexOf("B:OnEnabled")) << "deactivation precedes activation (resource handoff)";
	reg.Shutdown();
}

TEST(StateMachineIsolated, OnEnabledThrowsFaults) {
	ClearEvents();
	ModRegistry reg;
	TestMod* f = Add(reg, "F"); f->throwOn = "OnEnabled";
	reg.DispatchInitialize();
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "F:OnEnabled" })) << "OnEnabled throw: no tick hooks run";
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(EventsEmpty()) << "faulted mod produces no further events";
	reg.Shutdown();
}

TEST(StateMachineIsolated, OnSongEnterThrowsShortCircuits) {
	ClearEvents();
	ModRegistry reg;
	TestMod* s = Add(reg, "S"); s->throwOn = "OnSongEnter";
	reg.DispatchInitialize();
	ClearEvents();
	reg.Tick(GamePhase::Song);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnEnabled", "S:OnSongEnter", "S:OnDisabled" })) << "OnSongEnter throw faults immediately and skips tick hooks";
	reg.Shutdown();
}

TEST(StateMachineIsolated, TickFailureFaultsImmediately) {
	ClearEvents();
	ModRegistry reg;
	TestMod* t = Add(reg, "T"); t->throwOn = "OnTick";
	reg.DispatchInitialize();
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "T:OnEnabled", "T:OnTick", "T:OnDisabled" })) << "tick exception faults and tears down immediately";
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(EventsEmpty()) << "tick-faulted mod produces no further events";
	reg.Shutdown();
}

TEST(StateMachineIsolated, SettingsAppliedThenNotifiedOnTick) {
	ClearEvents();
	ModRegistry reg;
	Add(reg, "M");
	reg.DispatchInitialize();
	ClearEvents();
	reg.EnqueueSettingsUpdate([] { RecordEvent("SETTINGS:apply-1"); });
	reg.EnqueueSettingsUpdate([] { RecordEvent("SETTINGS:apply-2"); });
	EXPECT_TRUE(!Has("SETTINGS:apply-1") && !Has("SETTINGS:apply-2")) << "settings not applied on the message thread (before tick)";
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("SETTINGS:apply-1") && Has("SETTINGS:apply-2") && Has("M:OnSettingsChanged")) << "settings batch applied and mods notified on tick";
	EXPECT_TRUE(IndexOf("SETTINGS:apply-1") < IndexOf("SETTINGS:apply-2")) << "settings closures preserve FIFO order within a batch";
	EXPECT_TRUE(IndexOf("SETTINGS:apply-2") < IndexOf("M:OnSettingsChanged")) << "complete settings batch precedes notification";
	EXPECT_TRUE(IndexOf("M:OnSettingsChanged") < IndexOf("M:OnEnabled")) << "notify precedes activation resolve";
	reg.Shutdown();
}

TEST(StateMachineIsolated, SettingsChangedThrowFaults) {
	ClearEvents();
	ModRegistry reg;
	TestMod* active = Add(reg, "Act"); active->throwOn = "OnSettingsChanged";
	TestMod* inactive = Add(reg, "Off", false); inactive->throwOn = "OnSettingsChanged";
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);
	ClearEvents();

	reg.EnqueueSettingsUpdate([] {});
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("Act:OnDisabled") && IndexOf("Act:OnSettingsChanged") < IndexOf("Act:OnDisabled")) << "active mod throwing in OnSettingsChanged is reverted";
	EXPECT_TRUE(!Has("Act:OnTick")) << "settings-faulted active mod doesn't tick";

	const auto snap = reg.StatusSnapshot();
	const auto kindOf = [&](const char* id) {
		for (const auto& s : snap) if (s.id == id) return s.kind;
		return Framework::ModStatusKind::Registered;
	};
	EXPECT_TRUE(kindOf("Act") == Framework::ModStatusKind::Faulted) << "active mod throwing in OnSettingsChanged faults";
	EXPECT_TRUE(kindOf("Off") == Framework::ModStatusKind::Faulted) << "inactive mod throwing in OnSettingsChanged faults";
	reg.Shutdown();
}

TEST(StateMachineIsolated, SongExitThrowFaults) {
	ClearEvents();
	ModRegistry reg;
	TestMod* s = Add(reg, "S"); s->throwOn = "OnSongExit";
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Song);
	ClearEvents();

	reg.Tick(GamePhase::Menu);
	EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnSongExit", "S:OnDisabled" })) << "OnSongExit throw reverts once, without a second OnSongExit";
	EXPECT_TRUE(!Has("S:OnTick")) << "song-exit-faulted mod doesn't tick";
	ClearEvents();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(EventsEmpty()) << "song-exit-faulted mod produces no further events";
	reg.Shutdown();
}

TEST(StateMachineIsolated, KeyAvailabilityTracksRegistryLifecycle) {
	Framework::Commands().SetKeyResolver([](std::string_view setting) {
		return setting == "TestEffectiveCommand" ? 80u : setting == "TestInitializedCommand" ? 81u : 0u;
	});

	ModRegistry reg;
	TestMod* effective = Add(reg, "CommandEffective", false);
	effective->commandSetting = "TestEffectiveCommand";
	TestMod* initialized = Add(reg, "CommandInitialized", false);
	initialized->commandSetting = "TestInitializedCommand";
	initialized->availability = Framework::Availability::Initialized;
	reg.DispatchInitialize();

	Framework::Inbox().PostKeyEvent(MakeKeyEvent(80, Framework::KeyEdge::Up, true));
	Framework::Inbox().PostKeyEvent(MakeKeyEvent(81, Framework::KeyEdge::Up, true));
	reg.DispatchCommands(GamePhase::Menu, true);
	EXPECT_TRUE(effective->commandCalls == 0 && initialized->commandCalls == 1 && initialized->lastCommandControl) << "registry exposes initialized binding but gates inactive active-only binding";

	effective->enabled = true;
	reg.Tick(GamePhase::Menu);
	Framework::Inbox().PostKeyEvent(MakeKeyEvent(80, Framework::KeyEdge::Up, true));
	reg.DispatchCommands(GamePhase::Menu, true);
	EXPECT_TRUE(effective->commandCalls == 1 && effective->lastCommandControl) << "registry activation enables command with captured modifier state";

	effective->enabled = false;
	reg.Tick(GamePhase::Menu);
	Framework::Inbox().PostKeyEvent(MakeKeyEvent(80));
	reg.DispatchCommands(GamePhase::Menu, true);
	EXPECT_TRUE(effective->commandCalls == 1) << "registry deactivation disables effective command before delivery";
	reg.Shutdown();
}

TEST(StateMachineIsolated, ConflictSuppressionGatesEffectiveCommand) {
	Framework::Commands().SetKeyResolver([](std::string_view setting) {
		return setting == "SuppressedCommand" ? 82u : 0u;
	});

	ModRegistry reg;
	TestMod* suppressed = Add(reg, "Suppressed", true, 0);
	suppressed->claimStrings = { "R" };
	suppressed->commandSetting = "SuppressedCommand";
	TestMod* winner = Add(reg, "Winner", true, 10);
	winner->claimStrings = { "R" };
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	Framework::Inbox().PostKeyEvent(MakeKeyEvent(82));
	reg.DispatchCommands(GamePhase::Menu, true);
	EXPECT_TRUE(suppressed->commandCalls == 0) << "conflict-suppressed mod cannot bypass exclusive resource through effective command";
	reg.Shutdown();
}

TEST(StateMachineIsolated, StallMonitorSeesHooksAndCommands) {
	Framework::Commands().SetKeyResolver([](std::string_view setting) {
		return setting == "StallProbeCommand" ? 83u : 0u;
	});
	DrainStalls();

	ModRegistry reg;
	TestMod* mod = Add(reg, "StallProbe");
	mod->commandSetting = "StallProbeCommand";
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu); // Activate first, so the probe sees only OnTick below.

	mod->probeStall = true;
	reg.Tick(GamePhase::Menu);
	const auto& tick = mod->stallInTick;
	EXPECT_TRUE(tick && tick->kind == Framework::StallMonitor::ReportKind::Stuck
		&& tick->owner == "StallProbe" && tick->where == "OnTick") << "stall monitor names the mod and hook MainThread is in";

	const auto recovered = Framework::Stalls().Poll(std::chrono::steady_clock::now());
	EXPECT_TRUE(recovered && recovered->kind == Framework::StallMonitor::ReportKind::Recovered
		&& recovered->where == "OnTick") << "stall monitor sees the hook return";
	DrainStalls();

	Framework::Inbox().PostKeyEvent(MakeKeyEvent(83));
	reg.DispatchCommands(GamePhase::Menu, true);
	const auto& command = mod->stallInCommand;
	EXPECT_TRUE(command && command->owner == "StallProbe" && command->where == "StallProbeCommand") << "stall monitor names the mod and command MainThread is in";

	mod->probeStall = false;
	DrainStalls();
	reg.Shutdown();
}

TEST(StateMachineIsolated, DuplicateIdRejected) {
	ClearEvents();
	ModRegistry reg;
	TestMod* a = Add(reg, "Dup"); a->tag = "d1";
	auto dup = std::make_unique<TestMod>("Dup"); dup->tag = "d2";
	reg.Register(std::move(dup));
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(Has("d1:OnEnabled")) << "first Dup registration active";
	EXPECT_TRUE(!Has("d2:OnInitialize") && !Has("d2:OnEnabled")) << "duplicate Id rejected (never runs)";
	reg.Shutdown();
}

TEST(StateMachineIsolated, StartupOrderHarvestsSettingsBeforeDispatchInitialize) {
	ClearEvents();
	ModRegistry reg;
	auto m = std::make_unique<TestMod>("WithSettings");
	m->declaredSettings = {
		Framework::SettingDef::Toggle("TestToggle", "TestIni", "Test Label")
	};
	// Register mod (analogous to InstantiatePending / static ModRegistrar)
	reg.Register(std::move(m));

	// Before DispatchInitialize runs, SettingsSchema() must already contain the harvested setting
	const auto* def = Framework::SettingsSchema().Find("TestToggle");
	EXPECT_TRUE(def != nullptr) << "mod settings harvested immediately upon registration (before DispatchInitialize)";
	if (def) {
		EXPECT_TRUE(def->ini.name == "TestIni") << "harvested setting has correct ini.name";
		EXPECT_TRUE(def->ini.section == "Toggle Switches") << "harvested setting has correct default section";
	}

	// DispatchInitialize runs afterwards
	reg.DispatchInitialize();
	EXPECT_TRUE(Has("WithSettings:OnInitialize")) << "mod initializes after settings were registered";

	reg.Shutdown();
	// After shutdown, SettingsSchema cleans up settings owned by the mod
	EXPECT_TRUE(Framework::SettingsSchema().Find("TestToggle") == nullptr) << "schema cleaned up after mod shutdown";
}

TEST(StateMachineIsolated, ShutdownRevertsInOrderAndKeepsModsAlive) {
	ClearEvents();
	{
		ModRegistry reg;
		TestMod* mod = Add(reg, "S");
		mod->recordDestruction = true;
		reg.DispatchInitialize();
		reg.Tick(GamePhase::Song); // active in a song, so inSong is set
		EXPECT_TRUE(Has("S:OnEnabled") && Has("S:OnSongEnter")) << "mod is active in a song before shutdown";

		ClearEvents();
		reg.Shutdown();
		EXPECT_EQ(Events(), (std::vector<std::string>{ "S:OnSongExit", "S:OnDisabled", "S:OnShutdown" })) << "shutdown order: OnSongExit -> OnDisabled -> OnShutdown";
		// A render frame already in flight may still call the mod's callbacks.
		EXPECT_TRUE(!Has("S:destroy")) << "shutdown keeps the mod object alive";
		EXPECT_TRUE(reg.StatusSnapshot().empty()) << "shutdown empties the status view";
	}
	EXPECT_TRUE(Has("S:destroy")) << "the mod is destroyed with the registry";
}

TEST(StateMachineIsolated, LimitedModStaysActiveButSaysSo) {
	ClearEvents();
	ModRegistry reg;
	Add(reg, "Limited")->limited = true;
	Add(reg, "LimitedOff", false)->limited = true;

	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	const auto snap = reg.StatusSnapshot();
	const auto* limited = FindStatus(snap, "Limited");
	const auto* off = FindStatus(snap, "LimitedOff");
	EXPECT_TRUE(Has("Limited:OnTick")) << "a limited mod keeps running";
	EXPECT_TRUE(limited && limited->kind == Framework::ModStatusKind::Limited) << "a mod missing a part doesn't read Active";
	EXPECT_TRUE(off && off->kind == Framework::ModStatusKind::Disabled) << "a disabled mod still reads Disabled";
	reg.Shutdown();
}

TEST(StateMachineIsolated, StatusSnapshotReflectsStates) {
	ClearEvents();
	ModRegistry reg;
	// Winner (prio 10) and Loser (prio 0) contend for the same resource; Off is enabled=false;
	// Boom faults in OnEnabled.
	TestMod* winner = Add(reg, "Winner", true, 10); winner->claimStrings = { "res" };
	TestMod* loser = Add(reg, "Loser", true, 0); loser->claimStrings = { "res" };
	Add(reg, "Off", false);
	TestMod* boom = Add(reg, "Boom"); boom->throwOn = "OnEnabled";

	reg.DispatchInitialize();
	reg.Tick(GamePhase::Song);

	const auto snap = reg.StatusSnapshot();
	EXPECT_TRUE(snap.size() == 4) << "status snapshot has one entry per registered mod";

	const auto* w = FindStatus(snap, "Winner");
	const auto* l = FindStatus(snap, "Loser");
	const auto* o = FindStatus(snap, "Off");
	const auto* b = FindStatus(snap, "Boom");

	EXPECT_TRUE(w && w->kind == Framework::ModStatusKind::Active) << "enabled conflict winner reads Active";
	EXPECT_TRUE(w && w->inSong) << "Active-in-song mod reports inSong";
	EXPECT_TRUE(l && l->kind == Framework::ModStatusKind::Suppressed) << "enabled conflict loser reads Suppressed (not Disabled)";
	EXPECT_TRUE(o && o->kind == Framework::ModStatusKind::Disabled) << "IsEnabled()==false mod reads Disabled";
	EXPECT_TRUE(b && b->kind == Framework::ModStatusKind::Faulted) << "mod that threw in OnEnabled reads Faulted";
	EXPECT_TRUE(l && l->claimsExclusive == std::vector<std::string>{ "res" }) << "suppressed mod exposes its exclusive claim";
	EXPECT_TRUE(w && w->priority == 10) << "status carries the mod's priority";

	// A recovered snapshot survives the registry moving on.
	reg.Shutdown();
	EXPECT_TRUE(reg.StatusSnapshot().empty()) << "status snapshot is empty after shutdown";
}

TEST(StateMachineIsolated, DisableFailureFaultsWithoutRetry) {
	ClearEvents();
	ModRegistry reg;
	TestMod* mod = Add(reg, "DisableFailure");
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);
	ClearEvents();
	mod->throwOn = "OnDisabled";
	mod->enabled = false;
	reg.Tick(GamePhase::Menu);
	const auto snapshot = reg.StatusSnapshot();
	const auto* status = FindStatus(snapshot, "DisableFailure");
	EXPECT_TRUE(status && status->kind == Framework::ModStatusKind::Faulted) << "failed normal disable reports Faulted";
	EXPECT_EQ(Events(), (std::vector<std::string>{ "DisableFailure:OnDisabled" })) << "failed disable runs teardown once";
	ClearEvents();
	mod->enabled = true;
	reg.Tick(GamePhase::Menu);
	reg.Tick(GamePhase::Menu);
	EXPECT_TRUE(EventsEmpty()) << "faulted teardown is neither retried nor ticked";
	reg.Shutdown();
}

TEST(StateMachineIsolated, RetryFaultedMods) {
	ClearEvents();
	ModRegistry reg;
	TestMod* flaky = Add(reg, "Flaky"); flaky->throwOn = "OnInitialize"; // stops throwing before retry
	TestMod* stuck = Add(reg, "Stuck"); stuck->throwOn = "OnInitialize"; // keeps throwing
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	auto snap = reg.StatusSnapshot();
	const auto* f = FindStatus(snap, "Flaky");
	const auto* s = FindStatus(snap, "Stuck");
	EXPECT_TRUE(f && f->kind == Framework::ModStatusKind::Faulted) << "Flaky faulted on init throw";
	EXPECT_TRUE(s && s->kind == Framework::ModStatusKind::Faulted) << "Stuck faulted on init throw";

	flaky->throwOn = "";
	ClearEvents();
	reg.RequestRetryFaulted();
	reg.Tick(GamePhase::Menu);

	EXPECT_TRUE(Has("Flaky:OnInitialize")) << "retry re-ran OnInitialize on the faulted mod";
	EXPECT_TRUE(Has("Flaky:OnEnabled")) << "recovered mod activates in the same tick";

	snap = reg.StatusSnapshot();
	f = FindStatus(snap, "Flaky");
	s = FindStatus(snap, "Stuck");
	EXPECT_TRUE(f && f->kind == Framework::ModStatusKind::Active) << "Flaky recovers to Active after retry";
	EXPECT_TRUE(s && s->kind == Framework::ModStatusKind::Faulted) << "still-throwing mod re-faults on retry";

	reg.Shutdown();
}

// Settings reloads rebuild every key from the schema, so a faulted mod's keys must stay in it.
TEST(StateMachineIsolated, FaultKeepsSettingsSchema) {
	ClearEvents();
	ModRegistry reg;
	const auto addWithToggle = [&](const std::string& id, const char* throwOn, const char* key) {
		auto m = std::make_unique<TestMod>(id);
		m->throwOn = throwOn;
		m->declaredSettings = { Framework::SettingDef::Toggle(key, key, "Label") };
		reg.Register(std::move(m));
	};
	addWithToggle("InitBoom", "OnInitialize", "InitBoomToggle");
	addWithToggle("TickBoom", "OnTick", "TickBoomToggle");

	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	EXPECT_TRUE(Framework::SettingsSchema().Find("InitBoomToggle") != nullptr) << "mod faulted while Inactive keeps its schema";
	EXPECT_TRUE(Framework::SettingsSchema().Find("TickBoomToggle") != nullptr) << "mod faulted while Active keeps its schema";

	reg.Shutdown();
	EXPECT_TRUE(Framework::SettingsSchema().Find("InitBoomToggle") == nullptr &&
		Framework::SettingsSchema().Find("TickBoomToggle") == nullptr) << "shutdown still removes faulted mods' schema";
}

// IsEnabled throwing faults the mod (retryable) instead of leaving it silently disabled for good.
TEST(StateMachineIsolated, IsEnabledThrowFaults) {
	ClearEvents();
	ModRegistry reg;
	TestMod* flip = Add(reg, "Flip");
	TestMod* off = Add(reg, "OffThrow", false);
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	flip->throwInIsEnabled = true;
	off->throwInIsEnabled = true;
	ClearEvents();
	reg.Tick(GamePhase::Menu);

	EXPECT_TRUE(Has("Flip:OnDisabled") && !Has("Flip:OnTick")) << "IsEnabled throwing on an Active mod reverts it and stops its ticks";
	auto snap = reg.StatusSnapshot();
	const auto* f = FindStatus(snap, "Flip");
	const auto* o = FindStatus(snap, "OffThrow");
	EXPECT_TRUE(f && f->kind == Framework::ModStatusKind::Faulted) << "Active mod whose IsEnabled threw reads Faulted";
	EXPECT_TRUE(o && o->kind == Framework::ModStatusKind::Faulted) << "Inactive mod whose IsEnabled threw reads Faulted";

	flip->throwInIsEnabled = false;
	reg.RequestRetryFaulted();
	reg.Tick(GamePhase::Menu);
	snap = reg.StatusSnapshot();
	f = FindStatus(snap, "Flip");
	EXPECT_TRUE(f && f->kind == Framework::ModStatusKind::Active) << "a mod faulted by IsEnabled recovers on retry";

	reg.Shutdown();
}

// A draw interceptor throwing on the render thread is dropped there at once, and MainThread faults its mod.
TEST(StateMachineIsolated, RenderFaultFaultsMod) {
	ClearEvents();
	ModRegistry reg;
	TestMod* painter = Add(reg, "Painter"); painter->throwingInterceptor = true;
	Add(reg, "Bystander");
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	auto& draw = Framework::Draw();
	const auto snap = draw.ActiveSnapshot(Framework::DrawPath::Indexed);
	EXPECT_TRUE(snap->size() == 1) << "the interceptor is published while its mod is Active";

	Mesh mesh;
	ThiccMesh thicc;
	Framework::DrawContext ctx(nullptr, mesh, thicc);
	const auto result = draw.Intercept((*snap)[0], ctx);
	EXPECT_TRUE(result.outcome == Framework::DrawOutcome::Pass) << "a throwing interceptor passes the draw";
	EXPECT_TRUE(draw.ActiveSnapshot(Framework::DrawPath::Indexed)->empty()) << "and is unpublished before MainThread runs";

	ClearEvents();
	reg.Tick(GamePhase::Menu);
	const auto status = reg.StatusSnapshot();
	const auto* p = FindStatus(status, "Painter");
	EXPECT_TRUE(p && p->kind == Framework::ModStatusKind::Faulted) << "the next tick faults the mod";
	EXPECT_TRUE(Has("Painter:OnDisabled") && !Has("Painter:OnTick")) << "with a best-effort revert, like a tick fault";
	EXPECT_TRUE(Has("Bystander:OnTick")) << "other mods keep running";

	reg.Shutdown();
}

// An ImGui overlay throwing (Menu.cpp reports it) faults its mod like a draw interceptor, and a retry brings it back.
TEST(StateMachineIsolated, MenuFaultFaultsMod) {
	ClearEvents();
	ModRegistry reg;
	TestMod* drawer = Add(reg, "Drawer"); drawer->hasOverlay = true;
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	const auto drawerEntries = [&] {
		const auto entries = Framework::Menus().GetEntries();
		return std::count_if(entries.begin(), entries.end(), [&](const Framework::MenuEntry& e) { return e.owner == drawer; });
	};
	EXPECT_TRUE(drawerEntries() == 1) << "the overlay shows while its mod is Active";

	Framework::Draw().ReportFault(drawer, "overlay", "injected failure in an overlay");
	reg.Tick(GamePhase::Menu);
	auto status = reg.StatusSnapshot();
	const auto* d = FindStatus(status, "Drawer");
	EXPECT_TRUE(d && d->kind == Framework::ModStatusKind::Faulted) << "the next tick faults the mod";
	EXPECT_TRUE(Has("Drawer:OnDisabled")) << "with a best-effort revert";
	EXPECT_TRUE(drawerEntries() == 0) << "and its overlay is no longer drawn";

	reg.RequestRetryFaulted();
	reg.Tick(GamePhase::Menu);
	status = reg.StatusSnapshot();
	d = FindStatus(status, "Drawer");
	EXPECT_TRUE(d && d->kind == Framework::ModStatusKind::Active && drawerEntries() == 1) << "a retried mod's overlay shows again";

	reg.Shutdown();
}

// The ledger is published before OnEnabled; a winner faulting there must not keep its claim.
TEST(StateMachineIsolated, FaultedWinnerDropsLedgerClaim) {
	ClearEvents();
	ModRegistry reg;
	TestMod* boom = Add(reg, "ClaimBoom"); boom->claimStrings = { "ledgerRes" }; boom->throwOn = "OnEnabled";
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	EXPECT_TRUE(!Framework::Ledger().HeldExcluding(nullptr).contains("ledgerRes")) << "a winner faulted in OnEnabled releases its claim the same tick";
	reg.Shutdown();
}

// A processor the audio thread takes out faults its mod on the next tick. Runs last: it fixes the shared chain.
TEST(StateMachineIsolated, AudioFaultFaultsMod) {
	ClearEvents();
	ModRegistry reg;
	PoisonProcessor poison;
	TestMod* audio = Add(reg, "Audio"); audio->processor = &poison;
	reg.DispatchInitialize();
	reg.Tick(GamePhase::Menu);

	Framework::AudioInput().PrepareTap(0, { 48000, 1, 16 });
	float block[16]{};
	float* channels[] = { block };
	(void)Framework::AudioInput().ProcessTap(0, channels, 16);

	reg.Tick(GamePhase::Menu);
	const auto status = reg.StatusSnapshot();
	const auto* a = FindStatus(status, "Audio");
	EXPECT_TRUE(a && a->kind == Framework::ModStatusKind::Faulted) << "an audio-thread fault faults the mod on the next tick";
	EXPECT_TRUE(Has("Audio:OnDisabled")) << "with a best-effort revert";

	Framework::AudioInput().ReleaseTap(0);
	reg.Shutdown();
}
