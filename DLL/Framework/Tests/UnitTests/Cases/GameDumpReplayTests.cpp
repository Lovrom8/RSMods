// Game memory dumps: the text format, recording a read and replaying it, and every dump a Debug build of the
// DLL saved from the running game and that was committed to GameDumps/.

#include "GameReads/RecordedReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "Framework/Tests/UnitTests/TestPaths.h"

#include <fstream>
#include <sstream>

using Framework::GameMemoryDump;

namespace {
	using Address = FakeGameMemory::Address;

	// The same text without the one line that starts with prefix.
	std::string WithoutLine(const std::string& text, const std::string& prefix) {
		std::istringstream lines(text);
		std::string kept;
		for (std::string line; std::getline(lines, line);) {
			if (!line.starts_with(prefix))
				kept += line + "\n";
		}

		return kept;
	}

	std::optional<GameMemoryDump> ThroughText(const std::optional<GameMemoryDump>& dump) {
		return dump ? GameMemoryDump::FromText(dump->ToText()) : std::nullopt;
	}

	std::string ReadFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		std::ostringstream text;
		text << file.rdbuf();
		return text.str();
	}

	constexpr Address kRoot = 0x0135F54C;
	constexpr Address kService = 0x50000000;
	constexpr Address kSession = 0x50001000;
	constexpr Address kPlayer = 0x51000000;
	constexpr Address kChart = 0x40000000;
	constexpr Address kChartStrings = 0x41000000;
	constexpr Address kSongPlayerType = 0x011D1400;

	const SongSessionReads::SessionLayout kLayout{ kRoot, {}, { kSongPlayerType, 0, 0, 0 } };

	// A single-player song whose chart is in D standard.
	FakeGameMemory SongInDStandard() {
		FakeGameMemory game;
		game.PutPointer(kRoot, kService);
		game.PutPointer(kService + SongSessionReads::kServiceSession, kSession);
		game.PutPointer(kSession + SongSessionReads::kSessionActiveGame, kPlayer);
		game.PutPointer(kPlayer, kSongPlayerType);
		game.PutPointer(kPlayer + SongSessionReads::kPlayerChart, kChart);

		const std::array<int16_t, 6> strings{ -2, -2, -2, -2, -2, -2 };
		const Address end = kChartStrings + sizeof(strings);
		game.Put(kChart + SongTuningReads::kChartTuningVector, std::array<Address, 3>{ kChartStrings, end, end });
		game.Put(kChartStrings, strings);
		return game;
	}
}

TEST(GameDumpFormat, KeepsFactsAndBytes) {
	GameMemoryDump dump;
	dump.SetFact("state", "chart-tuning");
	dump.SetFact("result", "-2 0 0 0 0 0");
	dump.Record(0x1000, std::array<unsigned char, 3>{ 0xAB, 0x00, 0x7F }.data(), 3);
	dump.Record(0x2000, std::array<unsigned char, 20>{}.data(), 20);

	const auto loaded = GameMemoryDump::FromText(dump.ToText());
	ASSERT_TRUE(loaded);
	EXPECT_EQ(loaded->Fact("state"), "chart-tuning");
	EXPECT_EQ(loaded->Fact("result"), "-2 0 0 0 0 0") << "a value with spaces";
	EXPECT_EQ(loaded->Fact("build"), std::nullopt);
	EXPECT_EQ(loaded->Read<uint8_t>(0x1000), 0xAB);
	EXPECT_EQ(loaded->Read<uint8_t>(0x1002), 0x7F);
	EXPECT_EQ(loaded->Read<uint8_t>(0x1003), std::nullopt) << "a byte no read saw";
	using TwentyBytes = std::array<uint8_t, 20>;
	EXPECT_TRUE(loaded->Read<TwentyBytes>(0x2000)) << "a run longer than one line";
}

TEST(GameDumpFormat, ReadsWindowsLineEndingsAndComments) {
	const auto dump = GameMemoryDump::FromText("# a comment\r\nfact state tuner-tuning\r\n\r\nmem 00001000 01 02\r\n");
	ASSERT_TRUE(dump);
	EXPECT_EQ(dump->Fact("state"), "tuner-tuning");
	EXPECT_EQ(dump->Read<uint16_t>(0x1000), 0x0201);
}

TEST(GameDumpFormat, RejectsMalformedLines) {
	EXPECT_FALSE(GameMemoryDump::FromText("memory 00001000 01")) << "an unknown kind of line";
	EXPECT_FALSE(GameMemoryDump::FromText("mem 0000G000 01")) << "an address that isn't hex";
	EXPECT_FALSE(GameMemoryDump::FromText("mem 00001000 100")) << "a byte above FF";
	EXPECT_FALSE(GameMemoryDump::FromText("fact state")) << "a fact without a value";
}

TEST(GameDumpReplay, ChartTuningReplaysWhatItRecorded) {
	const auto dump = ThroughText(RecordedReads::RecordChartTuning(SongInDStandard(), kLayout, 0));
	ASSERT_TRUE(dump);
	EXPECT_EQ(dump->Fact("result"), "-2 -2 -2 -2 -2 -2");
	EXPECT_EQ(RecordedReads::Replay(*dump), dump->Fact("result"));
}

TEST(GameDumpReplay, TunerTuningReplaysWhatItRecorded) {
	constexpr Address kTuner = 0x20000000;
	constexpr Address kVtable = 0x01400000;
	FakeGameMemory game;
	game.PutPointer(kTuner, kVtable);
	game.Put(kTuner + SongTuningReads::kTunerStringOffsets, std::array<int32_t, 6>{ -5, -5, -5, -5, -5, -5 });
	game.Put(kTuner + SongTuningReads::kTunerHasTuning, int32_t{ 1 });

	const auto dump = ThroughText(RecordedReads::RecordTunerTuning(game, kTuner, kVtable));
	ASSERT_TRUE(dump);
	EXPECT_EQ(dump->Fact("result"), "-5 -5 -5 -5 -5 -5");
	EXPECT_EQ(RecordedReads::Replay(*dump), dump->Fact("result"));
}

TEST(GameDumpReplay, TrueTuningReplaysWhatItRecorded) {
	constexpr Address kChainBase = 0x00F5F000;
	const std::vector<unsigned int> chain{ 0x20, 0x104, 0x8 };
	FakeGameMemory game;
	game.Put(game.PutChain(kChainBase, chain, 0x10000000), 432.5f);

	const auto dump = ThroughText(RecordedReads::RecordTrueTuning(game, kChainBase, chain));
	ASSERT_TRUE(dump);
	EXPECT_EQ(dump->Fact("result"), "432");
	EXPECT_EQ(RecordedReads::Replay(*dump), dump->Fact("result"));
}

TEST(GameDumpReplay, NothingIsRecordedForAFailedRead) {
	FakeGameMemory noSong = SongInDStandard();
	noSong.PutPointer(kSession + SongSessionReads::kSessionActiveGame, 0);
	EXPECT_FALSE(RecordedReads::RecordChartTuning(noSong, kLayout, 0));
}

TEST(GameDumpReplay, AReadThatLeavesTheRecordingFails) {
	const auto dump = RecordedReads::RecordChartTuning(SongInDStandard(), kLayout, 0);
	ASSERT_TRUE(dump);

	// The chart's strings, as a read that looks for them somewhere else would miss them.
	const std::string stringsLine = "mem " + RecordedReads::Detail::Hex(kChartStrings);
	const auto moved = GameMemoryDump::FromText(WithoutLine(dump->ToText(), stringsLine));
	ASSERT_TRUE(moved);
	EXPECT_EQ(RecordedReads::Replay(*moved), "unreadable");

	const auto noFacts = GameMemoryDump::FromText(WithoutLine(dump->ToText(), "fact root"));
	ASSERT_TRUE(noFacts);
	EXPECT_EQ(RecordedReads::Replay(*noFacts), std::nullopt) << "a dump without the session root";
}

// Every dump saved from the game and committed. See GameDumps/README.md for how to record one.
TEST(GameDumpReplay, CommittedDumpsReplay) {
	const std::filesystem::path folder = TestPaths::UnitTestsDir() / "GameDumps";
	int replayed = 0;
	for (const auto& entry : std::filesystem::directory_iterator(folder)) {
		if (entry.path().extension() != ".txt")
			continue;

		const std::string name = entry.path().filename().string();
		const auto dump = GameMemoryDump::FromText(ReadFile(entry.path()));
		ASSERT_TRUE(dump) << name << " isn't a game memory dump";

		const auto result = dump->Fact("result");
		ASSERT_TRUE(result) << name << " has no recorded result";
		EXPECT_EQ(RecordedReads::Replay(*dump), *result) << name << " (" << dump->Fact("build").value_or("unknown build") << ")";
		++replayed;
	}

	if (replayed == 0)
		GTEST_SKIP() << "no dumps in " << folder.string() << " yet";
}
