// Show Current Note, a mod of RSMods' own on the plugin SDK, run by the plugin host as in the game.
//
// The framework's registries are process-wide, so the suite runs in a process of its own ("Isolated"). Its steps share one
// registered mod and run in order: run the whole suite, not one step.
#include "Framework/Framework.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/SdkModRegistrar.hpp"
#include "Framework/SettingsStore.hpp"
#include "Mods/ShowCurrentNoteMod.hpp"

#include "../TestPaths.h"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace Framework;

namespace {
	std::optional<int> g_heardNote;

	std::optional<RSHeardNote> FakeHeard(std::uint32_t player) {
		if (player != 0 || !g_heardNote)
			return std::nullopt;
		return RSHeardNote{ sizeof(RSHeardNote), *g_heardNote, 1, 0.1f };
	}

	// A plugin that turns Show Current Note off while it wants to.
	class HolderMod final : public RSModsSdk::Mod {
	public:
		static inline bool wants = false;
		static inline bool held = false;

		std::string_view Id() const override { return "HolderMod"; }

		void OnTick(RSModsSdk::Context& ctx) override {
			if (wants)
				held = ctx.HoldFeature("ShowCurrentNoteOnScreen", false);
			else
				ctx.ReleaseFeature("ShowCurrentNoteOnScreen");
		}
	};

	std::int32_t RSCALL HolderMain(const RSHost* host) {
		static HolderMod mod;
		return RSModsSdk::Start(host, { &mod }) ? 1 : 0;
	}

	// The mod's lines on screen, as "anchor: text".
	std::vector<std::string> Lines(GamePhase phase) {
		Registry().Tick(phase);
		std::vector<std::string> lines;
		for (const HudElement& element : Hud().SnapshotVisible()) {
			const std::string anchor = element.anchor == HudAnchor::HighwayLeft ? "highway"
				: element.anchor == HudAnchor::MenuBanner ? "menu" : "elsewhere";
			lines.push_back(anchor + ": " + element.snapshot.text);
		}
		return lines;
	}

	using Shown = std::vector<std::string>;

	nlohmann::json SettingsOf(const nlohmann::json& manifest, std::string_view mod) {
		nlohmann::json settings = nlohmann::json::array();
		std::ranges::copy_if(manifest, std::back_inserter(settings), [&](const nlohmann::json& entry) {
			return entry["mod"].is_string() && entry["mod"].get<std::string>() == mod;
		});
		return settings;
	}

	class ShowCurrentNoteIsolated : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};
}

// 1. Players keep their settings and the configurator its page: nothing about them changed with the move.
TEST_F(ShowCurrentNoteIsolated, KeepsItsSettings) {
	TestHelpers::CerrCapture log;
	static SdkModRegistrar<ShowCurrentNoteMod> registrar;
	Registry().InstantiatePending();
	EXPECT_EQ(log.Take().find("WARNING"), std::string::npos) << "a mod of RSMods' own may use RSMods' sections";

	std::ifstream file(TestPaths::RepoRoot() / "mods.manifest.json");
	const nlohmann::json committed = SettingsOf(nlohmann::json::parse(file), "ShowCurrentNoteMod");
	EXPECT_EQ(committed.size(), 3u);
	EXPECT_EQ(SettingsOf(nlohmann::json::parse(SettingsSchema().DumpManifestJson()), "ShowCurrentNoteMod"), committed);
}

// 2. Startup, then what it shows in the menus and in a song.
TEST_F(ShowCurrentNoteIsolated, ShowsTheNoteBeingPlayed) {
	EXPECT_TRUE(PluginHost::RunPluginMain(&HolderMain, "Holder", "RSMods test host"));
	PluginHost::ProvideDetection({ nullptr, &FakeHeard });
	SettingValues().LoadDefaults();
	Registry().DispatchInitialize();

	g_heardNote = 40;
	EXPECT_EQ(Lines(GamePhase::Menu), Shown{}) << "off by default";

	SettingValues().SetValue("ShowCurrentNoteOnScreen", "on");
	Registry().EnqueueSettingsUpdate([] {});
	EXPECT_EQ(Lines(GamePhase::Menu), Shown{ "menu: Current Note: E2" });
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "highway: E2" }) << "beside the highway in a song, without the menu's line";

	g_heardNote = 66;
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "highway: F#4" });
	g_heardNote = -1;
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "nothing sounds";
	g_heardNote.reset();
	EXPECT_EQ(Lines(GamePhase::Song), Shown{}) << "the game isn't listening";
}

// 3. It is still a feature of RSMods', so a plugin can hold it off.
TEST_F(ShowCurrentNoteIsolated, APluginCanHoldIt) {
	g_heardNote = 40;
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "highway: E2" });

	HolderMod::wants = true;
	Lines(GamePhase::Song);
	EXPECT_TRUE(HolderMod::held);
	EXPECT_EQ(Lines(GamePhase::Song), Shown{});

	HolderMod::wants = false;
	Lines(GamePhase::Song);
	EXPECT_EQ(Lines(GamePhase::Song), Shown{ "highway: E2" });
}

TEST(ShowCurrentNote, NamesNotes) {
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(-1), "");
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(28), "E1") << "a bass's lowest string";
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(40), "E2");
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(59), "B3");
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(60), "C4");
	EXPECT_EQ(ShowCurrentNoteMod::NameOf(63), "Eb4");
}
