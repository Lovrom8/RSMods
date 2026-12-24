#include "SimulatedGame.hpp"
#include "SongLibrary.hpp"
#include "TestHelpers.h"

#include <fstream>

using Framework::GamePhase;

namespace {
	// Every test here runs in one game, each on a song of its own, with the default settings: -16 LUFS, at most 12 dB up
	// and 18 dB down.
	class SongsIsolated : public testing::Test {
	protected:
		static void SetUpTestSuite() {
			folder = new TestHelpers::TempDir("AudioNormalization-songs-");
			std::ofstream(folder->Path() / "AudioNormalization_Cache.txt") << "# AudioNormalization cache v4\n"
				"knownsong\t100\t-6.00\t0.00\t0\t-28.00\n"
				"halfknown\t60\t-10.00\t0.00\t0\t-28.00\n"
				"loudpreview\t0\t-16.00\t0.00\t500\t-12.00\n";
			SimulatedGame::Get().Boot(folder->Path());
			SimulatedGame::Get().Run(1.0);
		}

		static void TearDownTestSuite() {
			SimulatedGame::Get().Shutdown();
			delete folder;
		}

		void TearDown() override {
			Leave();
			EXPECT_EQ(game.audioAllocations, 0) << "nothing is allocated on the audio threads";
		}

		void Enter(const std::string& key, const SimulatedGame::Track& track, double fromSeconds = 0.0) {
			game.songKey = key;
			game.phase = GamePhase::Song;
			game.songDecoder = game.Play(track, fromSeconds);
		}

		void Leave() {
			game.Stop(game.songDecoder);
			game.phase = GamePhase::Menu;
			game.paused = false;
			game.guitarLufs = -100.0;
			game.Run(1.0);
		}

		// What the plugin remembers, read back from its file.
		static AudioNorm::SongLevels Saved(const std::string& key) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			AudioNorm::SongLibrary library;
			library.Open(folder->Path() / "AudioNormalization_Cache.txt");
			return library.Find(key);
		}

		static inline TestHelpers::TempDir* folder = nullptr;
		SimulatedGame& game = SimulatedGame::Get();
	};
}

TEST_F(SongsIsolated, TurnsALoudSongDownAndRemembersIt) {
	const auto track = SimulatedGame::Steady(60.0, -7.0, -3.0);
	Enter("LoudSong", track);
	game.Run(8.0);
	EXPECT_NEAR(game.Heard(1.0), -16.0, 0.6) << "within a few seconds";
	game.Run(48.0);
	EXPECT_NEAR(game.Heard(5.0), -16.0, 0.2);
	EXPECT_LT(game.BiggestStep(20.0), 0.2) << "and then it stays put";

	const auto saved = Saved("loudsong");
	EXPECT_EQ(saved.songPercent, 100u);
	EXPECT_NEAR(saved.songLufs, -10.0f, 0.2f) << "as loud as it sounds after the game's mixer";
	Leave();

	Enter("LoudSong", track);
	game.Run(0.6);
	EXPECT_NEAR(game.Heard(0.2), -16.0, 0.3) << "the next time it starts at the right level";
}

TEST_F(SongsIsolated, TurnsAQuietSongUpWithCare) {
	Enter("QuietSong", SimulatedGame::Steady(60.0, -25.0));
	game.Run(20.0);
	EXPECT_NEAR(game.Heard(1.0), -20.0, 0.3) << "by 5 dB at most until half of it is heard";
	game.Run(36.0);
	EXPECT_NEAR(game.Heard(2.0), -16.0, 0.3);
}

TEST_F(SongsIsolated, StaysWithinTheLimits) {
	Enter("Whisper", SimulatedGame::Steady(40.0, -35.0));
	game.Run(38.0);
	EXPECT_NEAR(game.Heard(1.0), -23.0, 0.3) << "12 dB up is all";
}

TEST_F(SongsIsolated, PeaksDontClip) {
	// A quiet song with one shout, which 12 dB more would push past full scale.
	Enter("Shout", { 60.0, [](double at) { return at > 57.0 && at < 57.5 ? -4.0 : -26.0; }, 0.0 });
	game.Run(57.4);
	EXPECT_LE(game.Peak(0.3), 1.0);
	EXPECT_GT(game.Peak(0.3), 0.9) << "though it is as loud as it can be";
}

TEST_F(SongsIsolated, TheGuitarDoesntCount) {
	Enter("Jam", SimulatedGame::Steady(60.0, -8.0));
	for (int riff = 0; riff < 14; ++riff) {
		game.guitarLufs = -14.0;
		game.Run(2.0);
		game.guitarLufs = -100.0;
		game.Run(2.0);
	}
	EXPECT_NEAR(game.Heard(0.5), -16.0, 0.5) << "though it was louder than the music half the time";
}

TEST_F(SongsIsolated, AmbienceKeepsItsVolume) {
	const auto ambience = game.Play(SimulatedGame::Steady(30.0, -20.0));
	Enter("KnownSong", SimulatedGame::Steady(60.0, -100.0));
	game.Run(10.0);
	EXPECT_NEAR(game.Heard(2.0), -20.0, 0.1) << "only the song is turned down";
	game.Stop(ambience);
}

TEST_F(SongsIsolated, CarriesOnWhereAnEarlierVisitStopped) {
	Enter("HalfKnown", SimulatedGame::Steady(60.0, -10.0));
	game.Run(1.0);
	EXPECT_NEAR(game.Heard(0.4), -16.0, 0.3) << "what is known already counts";
	EXPECT_NE(game.OnScreen().find("60% measured"), std::string::npos) << game.OnScreen();
	game.Run(20.0);
	Leave();
	EXPECT_EQ(Saved("halfknown").songPercent, 60u) << "a shorter visit teaches nothing new";

	Enter("HalfKnown", SimulatedGame::Steady(60.0, -10.0));
	game.Run(45.0);
	Leave();
	EXPECT_NEAR(Saved("halfknown").songPercent, 74u, 2u) << "a longer one does";
}

TEST_F(SongsIsolated, RepeatingAPartTeachesNothingNew) {
	Enter("Riff", SimulatedGame::Steady(100.0, -10.0));
	for (int repeat = 0; repeat < 8; ++repeat) {
		game.Run(10.0);
		game.Seek(game.songDecoder, 0.0);
	}
	Leave();
	EXPECT_NEAR(Saved("riff").songPercent, 11u, 2u);
}

TEST_F(SongsIsolated, ALoudPreviewIsAWarning) {
	Enter("LoudPreview", SimulatedGame::Steady(60.0, -7.0));
	game.Run(0.6);
	EXPECT_NEAR(game.Heard(0.2), -16.0, 0.3) << "the preview's -12 LUFS says to start 9 dB down";
}

TEST_F(SongsIsolated, TheKeysAdjustASong) {
	Enter("Mine", SimulatedGame::Steady(60.0, -10.0));
	game.Run(15.0);
	game.Press("K");
	game.Press("K");
	game.Press("K");
	game.Press("J");
	EXPECT_NE(game.OnScreen().find("yours"), std::string::npos) << game.OnScreen();
	game.Run(2.0);
	EXPECT_NEAR(game.Heard(1.0), -14.0, 0.3) << "three up and one down";
	game.Run(40.0);
	EXPECT_NEAR(game.Heard(1.0), -14.0, 0.3) << "and there it stays";
	Leave();

	const auto saved = Saved("mine");
	EXPECT_TRUE(saved.songPercent == 100) << "a volume chosen by hand is final";
	EXPECT_NEAR(saved.trimDb, 2.0f, 0.3f);

	Enter("Mine", SimulatedGame::Steady(60.0, -10.0));
	game.Run(1.0);
	EXPECT_NEAR(game.Heard(0.4), -14.0, 0.3) << "for the next time too";
}

TEST_F(SongsIsolated, ResettingAsksFirst) {
	Enter("Reset", SimulatedGame::Steady(60.0, -10.0));
	game.Run(15.0);
	game.Press("K");
	game.Press("H");
	EXPECT_TRUE(game.paused) << "the song waits for the answer";
	game.Press("J");
	EXPECT_FALSE(game.paused) << "no";
	EXPECT_EQ(Saved("reset").songPercent, 100u);

	const int restarts = game.restarts;
	game.Press("H");
	game.Press("K");
	EXPECT_TRUE(!game.paused && game.restarts == restarts + 1) << "yes";
	EXPECT_EQ(Saved("reset").songPercent, 0u);
	game.Run(8.0);
	EXPECT_NEAR(game.Heard(1.0), -16.0, 0.6) << "measured from the start, without the trim";
}

TEST_F(SongsIsolated, TheKeysDoNothingInMenus) {
	game.Press("K");
	game.Press("H");
	EXPECT_FALSE(game.paused);
	EXPECT_EQ(game.OnScreen(), "");
}

TEST_F(SongsIsolated, ANewTargetAppliesAtOnce) {
	Enter("Target", SimulatedGame::Steady(60.0, -10.0));
	game.Run(15.0);
	game.Change("TargetLufs", "-20");
	game.Run(1.0);
	EXPECT_NEAR(game.Heard(0.4), -20.0, 0.3);
	game.Change("TargetLufs", "-16");
	game.Run(1.0);
}

TEST_F(SongsIsolated, SwitchedOffItChangesNothing) {
	Enter("KnownSong", SimulatedGame::Steady(60.0, -6.0));
	game.Run(1.0);
	EXPECT_NEAR(game.Heard(0.4), -16.0, 0.3);
	game.Change("Enabled", "off");
	game.Run(1.0);
	EXPECT_NEAR(game.Heard(0.4), -6.0, 0.05);
	game.Change("Enabled", "on");
	game.Run(1.5);
	EXPECT_NEAR(game.Heard(0.4), -16.0, 0.3) << "and back on in the middle of the song";
}
