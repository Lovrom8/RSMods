// A host with no game and no window, doing what the README's "Other hosts" asks of one: if this stops working,
// so does a non-Windows host. dllmain.cpp is the real thing on Windows.
//
// The host is the framework's process-wide singletons, and its mods come from ModRegistrar, so the suite runs
// in a process of its own ("Isolated"). Its steps share one host and run in order: run the whole suite, not
// one step.

#include "Framework/Framework.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/SettingsStore.hpp"

#include <chrono>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>

using namespace Framework;

namespace {
	// The registry owns the mod, so the test reads what it did from here.
	struct Observed {
		int enabled = 0;
		int disabled = 0;
		int ticks = 0;
		int songEntered = 0;
		int songExited = 0;
		int presses = 0;
		int settingsChanged = 0;
	} g_observed;

	class HostedMod final : public IMod {
	public:
		MOD_ID(HostedMod)

		SettingDefs Settings() const override {
			return {
				Toggle("HostedEnabled", "Hosted mod"),
				KeyBind("HostedKey", "Hosted key", "VK_F9"),
			};
		}

		bool IsEnabled(const ModContext& c) const override { return c.IsOn("HostedEnabled"); }

		void OnInitialize(ModContext& c) override {
			c.Commands().BindSetting("HostedKey", KeyEdge::Down, Availability::Active,
				[](ModContext&, const KeyEvent&) { ++g_observed.presses; });
		}

		void OnSettingsChanged(ModContext&) override { ++g_observed.settingsChanged; }
		void OnEnabled(ModContext&) override { ++g_observed.enabled; }
		void OnDisabled(ModContext&) override { ++g_observed.disabled; }
		void OnSongEnter(ModContext&) override { ++g_observed.songEntered; }
		void OnSongExit(ModContext&) override { ++g_observed.songExited; }

		void OnTick(ModContext& c) override {
			++g_observed.ticks;
			HudText text;
			text.visible = true;
			text.text = "hosted";
			c.Hud().Set("line", { HudAnchor::TopLeft }, text);
		}
	};

	// What a mod renamed on Windows does on a host reading the manifest: SettingsManifest::ForMod throws.
	class RenamedMod final : public IMod {
	public:
		MOD_ID(RenamedMod)
		SettingDefs Settings() const override { throw std::out_of_range("The manifest has no mod RenamedMod"); }
	};

	// Registered on first use rather than at static initialisation, so no other suite in this executable
	// sees these mods. Same order as the two file-scope registrars they replace.
	void RegisterHostedMods() {
		static ModRegistrar<HostedMod> registrar;
		static ModRegistrar<RenamedMod> renamedRegistrar;
	}

	// Stands in for CSimpleIniA: section|name -> value.
	struct FakeIni {
		std::map<std::string, std::string> entries;

		const char* GetValue(const char* section, const char* name, const char* def) const {
			auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? it->second.c_str() : def;
		}

		long GetLongValue(const char* section, const char* name, long def) const {
			auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? std::stol(it->second) : def;
		}
	};

	FakeIni g_ini;

	void LoadSettings(const FakeIni& ini) {
		SettingValues().Load(ini);
	}

	void Press(unsigned int virtualKey) {
		KeyEvent event;
		event.virtualKey = virtualKey;
		event.edge = KeyEdge::Down;
		Inbox().PostKeyEvent(event);
	}

	// One pass of the host's loop: commands, then the maintenance tick.
	void Pass(GamePhase phase, bool gameLoaded = true) {
		Inbox().WaitUntil(std::chrono::steady_clock::now());
		Registry().DispatchCommands(phase, gameLoaded);
		Registry().Tick(phase);
	}

	bool HudShowsLine() {
		return !Hud().SnapshotVisible().empty();
	}

	unsigned int F9() {
		return VirtualKeyFromName("VK_F9");
	}

	unsigned int F10() {
		return VirtualKeyFromName("VK_F10");
	}

	class HeadlessHostIsolated : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};
}

// Startup, in dllmain.cpp's order: the schema exists before the first load.
TEST_F(HeadlessHostIsolated, Startup) {
	RegisterHostedMods();
	Registry().InstantiatePending();
	EXPECT_TRUE(SettingsSchema().Has("HostedEnabled") && SettingsSchema().Has("HostedKey"))
		<< "The mod's settings reach the schema";
	EXPECT_TRUE(SettingsSchema().DumpManifestJson().find("HostedKey") != std::string::npos)
		<< "The manifest can be dumped without the DLL";

	SettingValues().LoadDefaults();
	Commands().SetKeyResolver([](std::string_view setting) {
		return VirtualKeyFromName(SettingValues().Value(setting));
	});

	g_ini.entries["Toggle Switches|HostedEnabled"] = "on";
	LoadSettings(g_ini);
	Registry().DispatchInitialize();

	const auto registered = Registry().StatusSnapshot();
	EXPECT_TRUE(registered.size() == 1 && registered[0].id == "HostedMod")
		<< "A mod whose settings can't load is rejected, the others stay";
}

TEST_F(HeadlessHostIsolated, Loading) {
	Press(F9());
	Pass(GamePhase::Loading, false);
	EXPECT_TRUE(g_observed.enabled == 1) << "Enabled by the INI";
	EXPECT_TRUE(g_observed.presses == 0) << "Keys before the game loads are dropped";
}

TEST_F(HeadlessHostIsolated, Menu) {
	Press(F9());
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.presses == 1) << "The default key bind fires";
	EXPECT_TRUE(g_observed.ticks > 0) << "The mod ticks";
	EXPECT_TRUE(HudShowsLine()) << "Its HUD line shows";
}

// A key from another thread, as a window callback or hook would post it
TEST_F(HeadlessHostIsolated, KeyFromAnotherThread) {
	std::thread([] { Press(F9()); }).join();
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.presses == 2) << "A key posted from another thread fires";
}

TEST_F(HeadlessHostIsolated, Song) {
	Pass(GamePhase::Song);
	EXPECT_TRUE(g_observed.songEntered == 1) << "Song entered";
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.songExited == 1) << "Song exited";
}

// The INI changes while the game runs: a new key bind
TEST_F(HeadlessHostIsolated, KeyRebound) {
	g_ini.entries["Keybinds|HostedKey"] = "VK_F10";
	Registry().EnqueueSettingsUpdate([] { LoadSettings(g_ini); });
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.settingsChanged == 1) << "Told about the settings";
	Press(F9());
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.presses == 2) << "The old key no longer fires";
	Press(F10());
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.presses == 3) << "The new key fires";
}

// ...and the mod turned off
TEST_F(HeadlessHostIsolated, DisabledByIni) {
	g_ini.entries["Toggle Switches|HostedEnabled"] = "off";
	Registry().EnqueueSettingsUpdate([] { LoadSettings(g_ini); });
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.disabled == 1) << "Disabled by the INI";
	EXPECT_TRUE(!HudShowsLine()) << "Its HUD line is gone";
	Press(F10());
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.presses == 3) << "A disabled mod's key doesn't fire";
}
