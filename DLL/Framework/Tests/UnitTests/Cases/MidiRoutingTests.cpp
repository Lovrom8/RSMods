#include "Mods/MidiRouting.hpp"

using namespace MidiRouting;

TEST(MidiRouting, PlayerTwoCanRunAloneOnlyInMultiplayer) {
	EXPECT_TRUE(SeatAvailable(0, true, false, false)) << "legacy single-player player one";
	EXPECT_TRUE(SeatAvailable(0, true, true, true)) << "player one remains independent";
	EXPECT_FALSE(SeatAvailable(0, false, true, true)) << "player two does not enable player one";
	EXPECT_TRUE(SeatAvailable(1, false, true, true)) << "player two can run alone";
	EXPECT_FALSE(SeatAvailable(1, true, false, true)) << "player two is opt-in";
	EXPECT_FALSE(SeatAvailable(1, true, true, false)) << "single-player never routes to player two";
}

TEST(MidiRouting, SharedOutputKeepsDistinctChannelMessagesAndResets) {
	constexpr int port = 3;
	EXPECT_FALSE(OutputsOverlap(port, ChannelBit(0), port, ChannelBit(5))) << "same physical output supports two channels";
	EXPECT_TRUE(OutputsOverlap(port, ChannelBit(0) | ChannelBit(5), port, ChannelBit(5))) << "a true-tuning channel can collide";
	EXPECT_FALSE(OutputsOverlap(port, ChannelBit(0), 4, ChannelBit(0))) << "separate outputs may share a channel";

	const auto first = ProgramChange(0, 58);
	const auto second = ControlChange(5, 11, 91);
	const auto resetSecond = ControlChange(5, 11, 0);
	EXPECT_TRUE((first == std::array<unsigned char, 2>{ 0xC0, 58 })) << "P1 keeps its legacy program change";
	EXPECT_TRUE((second == std::array<unsigned char, 3>{ 0xB5, 11, 91 })) << "P2 has its own channel and controller";
	EXPECT_TRUE((resetSecond == std::array<unsigned char, 3>{ 0xB5, 11, 0 })) << "P2 reset targets the same route";
}

TEST(MidiRouting, BassAndGuitarUseTheirOwnStringsAndPitchReference) {
	constexpr std::array<unsigned char, 6> guitar{ 254, 254, 254, 254, 254, 254 };
	constexpr std::array<unsigned char, 6> bass{ 251, 251, 251, 251, 0, 12 };
	EXPECT_EQ(HighestString(guitar, false, false, 432), -2) << "D standard guitar at A432";
	EXPECT_EQ(HighestString(bass, true, false, 220), -17) << "bass uses four strings and accounts for the lower reference";
	EXPECT_EQ(HighestString(bass, false, true, 440), -5) << "legacy extended-range bass correction";
}

TEST(MidiRouting, SongModesAndNonstopTransitions) {
	for (const auto menu : { "LearnASong_Game", "ScoreAttack_Game", "NonStopPlay_Game", "Split_Game", "SplitDuet_Game", "SplitH2H_Game" })
		EXPECT_TRUE(IsPlayingSong(menu)) << menu;
	EXPECT_FALSE(IsPlayingSong("SplitDuet_Pause")) << "pause keeps the current tuning";
	EXPECT_TRUE(IsLaunchTransition("NonStopPlay_CalibrationMeter_PreGame")) << "preserve tuning between tuner and song";
	EXPECT_TRUE(IsLaunchTransition("SelectionListDialog")) << "dialog can appear between multiplayer tuners";
	EXPECT_FALSE(IsLaunchTransition("ScoreAttack_SongReview")) << "song review ends the run";

	const SongIdentity prior{ 0x100, 0x200, 80.f };
	EXPECT_TRUE((SongIdentity{ 0x100, 0x300, 0.f }.ChangedFrom(prior, true))) << "next setlist chart";
	EXPECT_TRUE((SongIdentity{ 0x100, 0x200, 0.f }.ChangedFrom(prior, true))) << "repeated chart in Nonstop Play";
	EXPECT_FALSE((SongIdentity{ 0x100, 0x200, 0.f }.ChangedFrom(prior, false))) << "ordinary rewind keeps the current tune";
	EXPECT_FALSE((SongIdentity{ 0, 0, 0.f }.ChangedFrom(prior, true))) << "missing chart does not end the prior song";
}
