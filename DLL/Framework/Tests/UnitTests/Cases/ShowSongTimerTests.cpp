// Show Song Timer, a mod of RSMods' own on the plugin SDK, run by the plugin host as in the game.
//
// The framework's registries are process-wide, so the suite runs in a process of its own ("Isolated"). Its steps share one
// registered mod and run in order: run the whole suite, not one step.
#include "Framework/Framework.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/SdkModRegistrar.hpp"
#include "Framework/SettingsStore.hpp"
#include "Mods/ShowSongTimerMod.hpp"

#include "../ManifestSettings.h"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Framework;

namespace {
	std::optional<float> g_songTime;

	std::optional<float> FakeSongTime() {
		return g_songTime;
	}

	// The lines at the top right after one pass of the host's loop.
	std::vector<std::string> Lines(GamePhase phase) {
		Inbox().WaitUntil(std::chrono::steady_clock::now());
		Registry().DispatchCommands(phase, true);
		Registry().Tick(phase);
		std::vector<std::string> lines;
		for (const HudElement& element : Hud().SnapshotVisible()) {
			if (element.anchor == HudAnchor::TopRight)
				lines.push_back(element.snapshot.text);
		}
		return lines;
	}

	void PressTheKey() {
		const unsigned int key = VirtualKeyFromName("I");
		Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(key, KeyEdge::Down));
		Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(key, KeyEdge::Up));
	}

	void Set(const char* setting, const char* value) {
		SettingValues().SetValue(setting, value);
		Registry().EnqueueSettingsUpdate([] {});
	}

	using Shown = std::vector<std::string>;

	class ShowSongTimerIsolated : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};
}

// 1. Players keep their settings and the configurator its page: nothing about them changed with the move.
TEST_F(ShowSongTimerIsolated, KeepsItsSettings) {
	TestHelpers::CerrCapture log;
	static SdkModRegistrar<ShowSongTimerMod> registrar;
	Registry().InstantiatePending();
	EXPECT_EQ(log.Take().find("WARNING"), std::string::npos) << "a mod of RSMods' own may use RSMods' sections";

	const nlohmann::json committed = ManifestSettings::Committed("ShowSongTimerMod");
	EXPECT_EQ(committed.size(), 3u);
	EXPECT_EQ(ManifestSettings::Declared("ShowSongTimerMod"), committed);
}

// 2. Startup, then the key in manual mode, which is the default.
TEST_F(ShowSongTimerIsolated, TheKeyShowsAndHidesIt) {
	PluginHost::ProvidePlayback({ .songTime = &FakeSongTime });
	SettingValues().LoadDefaults();
	Commands().SetKeyResolver([](std::string_view setting) {
		return VirtualKeyFromName(SettingValues().Value(setting));
	});
	Registry().DispatchInitialize();
	g_songTime = 65.4f;

	PressTheKey();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "off by default";

	Set("ShowSongTimerEnabled", "on");
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "not before the key";
	PressTheKey();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "01m:05s" }) << "one press is one change, though the key goes down and up";

	g_songTime = 0.0f;
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "the song hasn't started";
	g_songTime.reset();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "its time can't be read";
	g_songTime = 70.0f;
	EXPECT_EQ(Lines(GamePhase::Menu), Shown{}) << "no song";
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "01m:10s" }) << "a new song doesn't hide it in manual mode";

	PressTheKey();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{});
}

// 3. In automatic mode it follows the song, and the key still works.
TEST_F(ShowSongTimerIsolated, AutomaticFollowsTheSong) {
	g_songTime = 5.0f;
	Set("ShowSongTimerWhen", "automatic");
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "00m:05s" }) << "switched on in the middle of a song";

	PressTheKey();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "hidden for this song";
	EXPECT_EQ(Lines(GamePhase::Menu), Shown{});
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "00m:05s" }) << "and back for the next";

	Set("ShowSongTimerWhen", "manual");
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "until the key is pressed";
}

TEST(ShowSongTimer, WritesTimes) {
	EXPECT_EQ(ShowSongTimerMod::TextOf(0.9f), "00m:00s");
	EXPECT_EQ(ShowSongTimerMod::TextOf(59.99f), "00m:59s");
	EXPECT_EQ(ShowSongTimerMod::TextOf(600.0f), "10m:00s");
	EXPECT_EQ(ShowSongTimerMod::TextOf(3661.0f), "01h:01m:01s");
}
