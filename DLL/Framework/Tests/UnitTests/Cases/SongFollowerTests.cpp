// Which song rsmods.game reports from the tuner to the score screen, on the game's own menu names.

#include "Framework/GameModes.hpp"
#include "Framework/SongFollower.hpp"

#include <optional>
#include <string>
#include <string_view>

using namespace Framework::GameModes;

namespace {
	using Reading = SongFollower::Reading;

	Reading InTuning(int lowest, std::string songKey = "MySong") {
		Reading reading;
		reading.songKey = std::move(songKey);
		reading.tuning.fill(static_cast<std::int8_t>(lowest));
		reading.referenceHz = 440.0f;
		return reading;
	}

	// The game as the follower sees it. The tuner and the arrangement report different tunings, to tell them apart.
	struct Game {
		SongFollower follower;
		std::optional<Reading> tuner = InTuning(-2);
		std::optional<Reading> arrangement;
		std::string songKey = "MySong";

		// The lowest string of the song reported on `menu`, or nullopt when there is none.
		std::optional<int> On(std::string_view menu) {
			const bool inSong = Contains(menu, GameState::songModes);
			const auto song = follower.Follow({ menu, ModeOfMenu(menu, RSModeOther), inSong, songKey },
				[this](SongSource source) { return source == SongSource::Tuner ? tuner : arrangement; });
			return song ? std::optional<int>(song->tuning[0]) : std::nullopt;
		}
	};
}

TEST(SongFollower, ReportsTheTunerUntilTheSongIsRead) {
	Game game;
	EXPECT_EQ(game.On("LearnASong_SongOptions"), std::nullopt) << "nothing before the tuner";
	EXPECT_EQ(game.On("LearnASong_PreSongTuner"), -2) << "the tuner's targets";

	game.tuner.reset();
	EXPECT_EQ(game.On("LearnASong_PreSongTuner"), -2) << "the tuner has closed, and its name is still up";
	EXPECT_EQ(game.On("where are we actually"), -2) << "no menu can be read while the song loads";
	EXPECT_EQ(game.On("LearnASong_CalibrationMeter_PreGame"), -2) << "a calibration before the song";
	EXPECT_EQ(game.On("SelectionListDialog"), -2) << "a prompt before the song";
	EXPECT_EQ(game.On("LearnASong_Game"), -2) << "the song is up before its arrangement can be read";

	game.arrangement = InTuning(-1);
	EXPECT_EQ(game.On("LearnASong_Game"), -1) << "from then on it is the arrangement's";
	EXPECT_EQ(game.On("LearnASong_Pause"), -1);
}

TEST(SongFollower, ATunerPassedUnreadLeavesTheArrangement) {
	Game game;
	game.tuner.reset();
	EXPECT_EQ(game.On("LearnASong_PreSongTuner"), std::nullopt) << "the tuner wasn't read yet";

	game.arrangement = InTuning(-1);
	EXPECT_EQ(game.On("LearnASong_PreSongTuner"), std::nullopt) << "at the tuner only the tuner counts";
	EXPECT_EQ(game.On("where are we actually"), -1) << "after it, what the game has loaded";
}

TEST(SongFollower, LeavingTheTunerEndsIt) {
	for (const std::string_view menu : { "LearnASong_SongOptions", "ScoreAttack_Songs", "NonStopPlay_Hub", "MP_Options",
			"SessionMode_BandSettings", "LessonsMenu", "MainMenu" }) {
		Game game;
		game.arrangement = InTuning(-1);
		EXPECT_EQ(game.On("LearnASong_PreSongTuner"), -2);
		EXPECT_EQ(game.On(menu), std::nullopt) << menu;
		EXPECT_EQ(game.On("where are we actually"), std::nullopt) << "and it doesn't come back after " << menu;
	}
}

TEST(SongFollower, TheSongEndsWithItsScreens) {
	Game game;
	game.On("LearnASong_PreSongTuner");
	game.arrangement = InTuning(-1);
	EXPECT_EQ(game.On("LearnASong_Game"), -1);
	EXPECT_EQ(game.On("LearnASong_SongReview"), std::nullopt) << "the arrangement may still be loaded there";
	EXPECT_EQ(game.On("where are we actually"), std::nullopt);

	game.arrangement.reset();
	EXPECT_EQ(game.On("LearnASong_Game"), std::nullopt) << "a song without a tuner can't be read yet";
}

TEST(SongFollower, AnotherSongDropsTheReading) {
	Game game;
	EXPECT_EQ(game.On("LearnASong_PreSongTuner"), -2);

	game.songKey = "NextSong";
	EXPECT_EQ(game.On("where are we actually"), std::nullopt) << "it was the other song's";

	game.tuner = InTuning(-4, "NextSong");
	EXPECT_EQ(game.On("NonStopPlay_PreSongTuner"), -4);
	EXPECT_EQ(game.On("where are we actually"), -4);
}
