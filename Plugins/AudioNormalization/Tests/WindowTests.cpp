#include "SimulatedGame.hpp"
#include "TestHelpers.h"

#include "Framework/MenuRegistry.hpp"
#include "Lib/ImGUI/imgui.h"
#include "Lib/ImGUI/imgui_internal.h"

using Framework::GamePhase;

namespace {
	// Draws the plugin's windows as RSMods does, without a screen.
	class WindowsIsolated : public testing::Test {
	protected:
		static void SetUpTestSuite() {
			ImGui::CreateContext();
			ImGuiIO& io = ImGui::GetIO();
			io.DisplaySize = ImVec2(1280.0f, 720.0f);
			io.IniFilename = nullptr;
			unsigned char* pixels = nullptr;
			int width = 0;
			int height = 0;
			io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

			folder = new TestHelpers::TempDir("AudioNormalization-windows-");
			SimulatedGame::Get().Boot(folder->Path(), { { "LiveMeter", "on" } });
			SimulatedGame::Get().Run(1.0);
		}

		static void TearDownTestSuite() {
			SimulatedGame::Get().Shutdown();
			delete folder;
			ImGui::DestroyContext();
		}

		// One frame of Menu.cpp's.
		void Frame(bool menuOpen) {
			ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
			ImGui::NewFrame();
			for (const Framework::MenuEntry& entry : Framework::Menus().GetEntries()) {
				if (entry.overlay) {
					entry.drawFn();
				}
				else if (menuOpen) {
					if (ImGui::Begin(entry.title.c_str()))
						entry.drawFn();
					ImGui::End();
				}
			}
			ImGui::Render();
		}

		void Watch(double seconds, bool menuOpen) {
			for (double at = 0.0; at < seconds; at += 1.0 / 60.0) {
				game.Run(1.0 / 60.0);
				Frame(menuOpen);
			}
		}

		static bool Shown(const char* window) {
			const ImGuiWindow* found = ImGui::FindWindowByName(window);
			return found && found->Active && !found->DrawList->VtxBuffer.empty();
		}

		void Click(const char* window, const char* button) {
			ImGuiWindow* found = ImGui::FindWindowByName(window);
			ASSERT_NE(found, nullptr);
			ImGui::ActivateItemByID(found->GetID(button));
			Watch(0.3, true);
		}

		static constexpr char kMenu[] = "Audio Normalization";
		static constexpr char kGraph[] = "##AudioNormalizationGraph";
		static constexpr char kQuestion[] = "Reset this song's volume?";

		static inline TestHelpers::TempDir* folder = nullptr;
		SimulatedGame& game = SimulatedGame::Get();
	};
}

TEST_F(WindowsIsolated, ShowTheSong) {
	Watch(0.2, true);
	EXPECT_TRUE(Shown(kMenu)) << "the menu's window has something to say without a song too";
	EXPECT_FALSE(Shown(kGraph));

	game.songKey = "Song";
	game.phase = GamePhase::Song;
	game.songDecoder = game.Play(SimulatedGame::Steady(120.0, -10.0));
	Watch(5.0, false);
	EXPECT_TRUE(Shown(kGraph)) << "the graph stays on screen when asked to";
	Watch(0.5, true);
	EXPECT_FALSE(Shown(kGraph)) << "but not beside the menu's larger one";

	Click(kMenu, "+1 dB");
	EXPECT_NE(game.OnScreen().find("yours"), std::string::npos) << game.OnScreen();

	game.Press("H");
	Watch(0.1, false);
	EXPECT_TRUE(Shown(kQuestion));
	game.Press("H");
	Watch(0.1, false);
	EXPECT_FALSE(Shown(kQuestion));

	Click(kMenu, "Reset & Restart Song");
	EXPECT_EQ(game.restarts, 1);
	game.Stop(game.songDecoder);
}

TEST_F(WindowsIsolated, ShowThePreview) {
	game.phase = GamePhase::Menu;
	game.Run(0.5);
	game.songKey = "Preview";
	const auto preview = game.Play(SimulatedGame::Steady(30.0, -10.0));
	Watch(3.0, false);
	EXPECT_TRUE(Shown(kGraph));

	Watch(0.2, true);
	const ImGuiWindow* menu = ImGui::FindWindowByName(kMenu);
	EXPECT_TRUE(menu && menu->Active);
	Click(kMenu, "Measure This Preview Again");
	Watch(1.5, true);
	EXPECT_NEAR(game.Heard(0.3), -28.0, 0.5);

	game.Stop(preview);
	Watch(3.0, false);
	EXPECT_FALSE(Shown(kGraph)) << "gone a moment after the preview";
}

// On a game RSMods doesn't know.
TEST(NoPlaybackIsolated, TheModStopsAndSaysSo) {
	const TestHelpers::TempDir folder("AudioNormalization-no-playback-");
	SimulatedGame& game = SimulatedGame::Get();
	game.playbackHooked = false;
	game.Boot(folder.Path());
	game.phase = GamePhase::Song;
	game.songKey = "Song";
	game.Run(1.0);
	EXPECT_EQ(game.Status(), Framework::ModStatusKind::Faulted);
	EXPECT_EQ(game.OnScreen(), "") << "nothing claims to be measuring";
	game.Shutdown();
}
