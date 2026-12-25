#include "SimulatedGame.hpp"
#include "SongLibrary.hpp"
#include "TestHelpers.h"

#include <fstream>

namespace {
	// Every test here runs in one game's menus. By default previews play at -28 LUFS, 12 dB below songs.
	class PreviewsIsolated : public testing::Test {
	protected:
		static void SetUpTestSuite() {
			folder = new TestHelpers::TempDir("AudioNormalization-previews-");
			std::ofstream(folder->Path() / "AudioNormalization_Cache.txt") << "# AudioNormalization cache v4\n"
				"known\t0\t-16.00\t0.00\t500\t-10.00\n"
				"barelyknown\t0\t-16.00\t0.00\t100\t-20.00\n";
			SimulatedGame::Get().Boot(folder->Path());
			SimulatedGame::Get().Run(1.0);
		}

		static void TearDownTestSuite() {
			SimulatedGame::Get().Shutdown();
			delete folder;
		}

		void TearDown() override {
			game.Stop(preview);
			game.Run(2.0);
			EXPECT_EQ(game.audioAllocations, 0) << "nothing is allocated on the audio threads";
		}

		// The player moves to a song in the list: the last preview stops and the new one starts.
		void Select(const std::string& key, const SimulatedGame::Track& track) {
			game.Stop(preview);
			game.songKey = key;
			preview = game.Play(track);
		}

		static AudioNorm::SongLevels Saved(const std::string& key) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			AudioNorm::SongLibrary library;
			library.Open(folder->Path() / "AudioNormalization_Cache.txt");
			return library.Find(key);
		}

		static inline TestHelpers::TempDir* folder = nullptr;
		static inline std::uint32_t preview = 0;
		SimulatedGame& game = SimulatedGame::Get();
	};
}

TEST_F(PreviewsIsolated, LevelsAPreviewAndRemembersIt) {
	Select("Loud", SimulatedGame::Steady(30.0, -12.0));
	game.Run(1.5);
	EXPECT_NEAR(game.Heard(0.3), -28.0, 0.5) << "within a second or so";
	game.Run(12.0);
	const auto saved = Saved("loud");
	EXPECT_EQ(saved.previewBlocks, 500u) << "ten seconds are enough";
	EXPECT_NEAR(saved.previewLufs, -12.0f, 0.2f);
}

TEST_F(PreviewsIsolated, AKnownPreviewStartsAtTheRightLevel) {
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(0.35);
	EXPECT_NEAR(game.Heard(0.2), -28.0, 0.3);
}

TEST_F(PreviewsIsolated, AShortPreviewNeedsLess) {
	Select("Short", SimulatedGame::Steady(6.0, -14.0));
	game.Run(4.5);
	EXPECT_EQ(Saved("short").previewBlocks, 500u) << "two thirds of it";
}

TEST_F(PreviewsIsolated, AGlimpseIsKeptUntilThereIsMore) {
	Select("BarelyKnown", SimulatedGame::Steady(30.0, -22.0));
	game.Run(1.5);
	EXPECT_NEAR(game.Heard(0.5), -30.0, 0.3) << "it goes by the two seconds it knows, which said -20";
	game.Run(3.0);
	EXPECT_NEAR(game.Heard(0.5), -28.0, 0.3) << "until it has heard more";
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(0.5);
	EXPECT_GT(Saved("barelyknown").previewBlocks, 200u) << "and moving on saves it";
}

// Custom songs' previews are often exactly as long as each other.
TEST_F(PreviewsIsolated, TellsPreviewsOfTheSameLengthApart) {
	Select("First", SimulatedGame::Steady(28.0, -10.0));
	game.Run(3.0);
	Select("Second", SimulatedGame::Steady(28.0, -24.0));
	game.Run(3.0);
	EXPECT_NEAR(game.Heard(0.5), -28.0, 0.5);
	Select("Third", SimulatedGame::Steady(28.0, -15.0));
	game.Run(0.5);
	EXPECT_NEAR(Saved("first").previewLufs, -10.0f, 0.3f);
	EXPECT_NEAR(Saved("second").previewLufs, -24.0f, 0.3f);
}

// The mod notices a new song up to a tick after its preview starts.
TEST_F(PreviewsIsolated, KeepsUpWithAQuickPlayer) {
	game.Stop(preview);
	game.songKey = "NoPreview";
	game.Run(1.0);
	Select("AfterNone", SimulatedGame::Steady(28.0, -12.0));
	game.Run(2.0);
	EXPECT_NEAR(game.Heard(0.3), -28.0, 0.5) << "one song had no preview at all";

	Select("PassedBy", SimulatedGame::Steady(30.0, -8.0));
	game.Run(0.2);
	const std::uint32_t fading = preview;
	game.songKey = "Stopped";
	preview = game.Play(SimulatedGame::Steady(28.0, -20.0));
	game.Run(0.1);
	game.Stop(fading);
	game.Run(3.0);
	EXPECT_NEAR(game.Heard(0.5), -28.0, 0.5) << "another was up for a fifth of a second, and faded out into the next";
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(0.5);
	EXPECT_NEAR(Saved("stopped").previewLufs, -20.0f, 0.5f);
	EXPECT_EQ(Saved("passedby").previewBlocks, 0u);
}

TEST_F(PreviewsIsolated, GivesTheMenuItsVolumeBack) {
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(2.0);
	game.Stop(preview);
	const auto ambience = game.Play(SimulatedGame::Steady(200.0, -25.0));
	game.Run(3.0);
	EXPECT_NEAR(game.Heard(1.0), -25.0, 0.1);
	game.Stop(ambience);
}

TEST_F(PreviewsIsolated, APreviewThatPlaysAgainKeepsItsLevel) {
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(2.0);
	game.Stop(preview);
	game.Run(2.0);
	preview = game.Play(SimulatedGame::Steady(30.0, -10.0));
	game.Run(1.5);
	EXPECT_NEAR(game.Heard(0.5), -28.0, 0.3) << "though the song in the list is the same";
}

// After a song the game still names it, and the menu's music starts.
TEST_F(PreviewsIsolated, MenuMusicAfterASongIsNoPreview) {
	game.Stop(preview);
	game.phase = Framework::GamePhase::Song;
	game.songKey = "JustPlayed";
	game.Run(1.0);
	game.phase = Framework::GamePhase::Menu;
	const auto music = game.Play(SimulatedGame::Steady(90.0, -18.0));
	game.Run(12.0);
	EXPECT_NEAR(game.Heard(1.0), -18.0, 0.1);
	EXPECT_EQ(Saved("justplayed").previewBlocks, 0u);
	game.Stop(music);
}

TEST_F(PreviewsIsolated, SwitchedOffPreviewsKeepTheirVolume) {
	game.Change("Previews", "off");
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(2.0);
	EXPECT_NEAR(game.Heard(0.5), -10.0, 0.05);
	game.Change("Previews", "on");
	game.Run(1.0);
}

TEST_F(PreviewsIsolated, SwitchingTheModOffFadesTheGainOut) {
	Select("Known", SimulatedGame::Steady(30.0, -10.0));
	game.Run(2.0);
	game.Change("Enabled", "off");
	game.Run(2.0);
	EXPECT_LT(game.Click(2.0), 0.002);
	EXPECT_NEAR(game.Heard(0.5), -10.0, 0.05);
	game.Change("Enabled", "on");
	game.Run(1.0);
	EXPECT_LT(game.Click(1.0), 0.002);
}

TEST_F(PreviewsIsolated, AnySampleRateAndBufferWorks) {
	game.Stop(preview);
	const SimulatedGame::Format formats[] = { { 44100, 1024, 48000, 256, 2 }, { 48000, 1024, 192000, 4096, 8 }, { 48000, 480, 44100, 32, 1 } };
	for (const SimulatedGame::Format& format : formats) {
		SCOPED_TRACE(testing::Message() << "played at " << format.deviceRate << " Hz in " << format.deviceFrames);
		game.Use(format);
		Select("Preview" + std::to_string(format.deviceRate), SimulatedGame::Steady(30.0, -12.0));
		game.Run(3.0);
		EXPECT_NEAR(game.Heard(0.5), -28.0, 0.5);
		game.Stop(preview);
	}
	game.Use({});
}
