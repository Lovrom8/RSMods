// An arrangement read from a fake game.
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "GameReads/ChartReads.hpp"

#include <string_view>

using namespace ChartReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kChart = 0x50000000;
	constexpr Address kBeatRecords = 0x51000000;
	constexpr Address kLevelRecords = 0x52000000;
	constexpr Address kPhraseRecords = 0x53000000;
	constexpr Address kIterationRecords = 0x54000000;
	constexpr Address kChordRecords = 0x55000000;
	constexpr Address kSectionRecords = 0x56000000;
	constexpr Address kNoteRecords = 0x57000000;
	constexpr Address kStates = 0x58000000;
	constexpr Address kStateRecords = 0x59000000;

	constexpr uint32_t kSingleNote = 0x800000;

	template <typename Record>
	void PutVector(FakeGameMemory& game, Address vector, Address records, const std::vector<Record>& contents) {
		const auto bytes = static_cast<Address>(contents.size() * sizeof(Record));
		game.Put(vector, Range{ records, records + bytes });
		game.PutBytes(records, contents.data(), bytes);
	}

	template <size_t Size>
	void SetName(char (&to)[Size], std::string_view name) {
		name.copy(to, Size);
	}

	PhraseRecord Phrase(std::string_view name, int32_t maxDifficulty) {
		PhraseRecord phrase{ .maxDifficulty = maxDifficulty };
		SetName(phrase.name, name);
		return phrase;
	}

	SectionRecord Section(std::string_view name, int32_t number, float start, float end) {
		SectionRecord section{ .number = number, .start = start, .end = end };
		SetName(section.name, name);
		return section;
	}

	NoteRecord Note(float time, uint8_t string, uint8_t fret, int32_t phraseIteration, uint32_t mask = kSingleNote) {
		NoteRecord note{};
		note.mask = mask;
		note.time = time;
		note.string = string;
		note.fret = fret;
		note.chord = -1;
		note.phraseIteration = phraseIteration;
		return note;
	}

	void PutLevel(FakeGameMemory& game, int32_t difficulty, const std::vector<NoteRecord>& notes) {
		const Address begin = kNoteRecords + static_cast<Address>(difficulty) * 0x100000;
		for (size_t i = 0; i < notes.size(); ++i)
			game.Put(begin + static_cast<Address>(i) * kNoteStride, notes[i]);

		LevelRecord level{};
		level.notes = { begin, begin + static_cast<Address>(notes.size()) * kNoteStride };
		level.difficulty = difficulty;
		game.Put(kLevelRecords + static_cast<Address>(difficulty) * sizeof(LevelRecord), level);
	}

	// A verse with a hard and an easy level, then a chorus that has only the easy one, holding a chord.
	FakeGameMemory GameWithChart() {
		FakeGameMemory game;
		game.Put(kChart + kLength, 20.0f);
		PutVector<BeatRecord>(game, kChart + kBeats, kBeatRecords, { { 1.0f, 1, 0, 0, 1 }, { 1.5f, 1, 1, 0, 0 }, { 2.0f, 2, 0, 0, 1 } });
		PutVector<PhraseRecord>(game, kChart + kPhrases, kPhraseRecords, { Phrase("riff", 1), Phrase("hook", 0) });
		PutVector<PhraseIterationRecord>(game, kChart + kPhraseIterations, kIterationRecords,
			{ { 0, 1.0f, 5.0f, {} }, { 1, 5.0f, 9.0f, {} }, { 0, 9.0f, 13.0f, {} } });
		PutVector<SectionRecord>(game, kChart + kSections, kSectionRecords,
			{ Section("verse", 1, 1.0f, 5.0f), Section("chorus", 1, 5.0f, 9.0f), Section("verse", 2, 9.0f, 13.0f) });

		ChordRecord chord{ .frets = { kUnusedString, kUnusedString, 0, 2, 3, 2 } };
		SetName(chord.name, "D");
		PutVector<ChordRecord>(game, kChart + kChords, kChordRecords, { chord });

		NoteRecord chordNote = Note(6.0f, 0xFF, 0xFF, 1, 0x4000002);
		chordNote.chord = 0;
		game.Put(kChart + kLevels, Range{ kLevelRecords, kLevelRecords + 2 * sizeof(LevelRecord) });
		PutLevel(game, 0, { Note(2.0f, 0, 3, 0), chordNote, Note(10.0f, 0, 3, 2) });

		NoteRecord bend = Note(2.5f, 5, 12, 0, kSingleNote | 0x1000 | 0x200);
		bend.sustain = 0.75f;
		PutLevel(game, 1, { Note(2.0f, 0, 3, 0), bend, Note(10.0f, 1, 5, 2, kSingleNote | kIgnoredNote), Note(11.0f, 0, 0, kNoPhrase) });
		return game;
	}

	std::shared_ptr<const SongChart> Settle(Follower& follower, const GameMemory& game) {
		follower.Follow(game, kChart);
		return follower.Follow(game, kChart);
	}
}

TEST(ChartReads, ReadsBeatsSectionsPhrasesAndChords) {
	const FakeGameMemory game = GameWithChart();
	Follower follower;
	const auto chart = Settle(follower, game);
	ASSERT_TRUE(chart);

	EXPECT_EQ(chart->length, 20.0f);
	ASSERT_EQ(chart->beats.size(), 3u);
	EXPECT_TRUE(chart->beats[1].time == 1.5f && chart->beats[1].measure == 1 && chart->beats[1].beat == 1);
	ASSERT_EQ(chart->sections.size(), 3u);
	EXPECT_TRUE(std::string_view(chart->sections[2].name) == "verse" && chart->sections[2].number == 2);
	EXPECT_TRUE(chart->sections[2].start == 9.0f && chart->sections[2].end == 13.0f);
	ASSERT_EQ(chart->phrases.size(), 3u);
	EXPECT_TRUE(std::string_view(chart->phrases[2].name) == "riff" && chart->phrases[2].phrase == 0);
	EXPECT_TRUE(chart->phrases[1].start == 5.0f && chart->phrases[1].end == 9.0f && chart->phrases[1].maxDifficulty == 0);
	ASSERT_EQ(chart->chords.size(), 1u);
	EXPECT_EQ(std::string_view(chart->chords[0].name), "D");
	EXPECT_EQ(std::vector<int32_t>(std::begin(chart->chords[0].frets), std::end(chart->chords[0].frets)),
		(std::vector<int32_t>{ -1, -1, 0, 2, 3, 2 }));
	EXPECT_EQ(chart->notes[0].structSize, sizeof(RSChartNote));
}

TEST(ChartReads, TakesEachPhrasesNotesFromItsHardestLevel) {
	const FakeGameMemory game = GameWithChart();
	Follower follower;
	const auto chart = Settle(follower, game);
	ASSERT_TRUE(chart);
	ASSERT_EQ(chart->notes.size(), 4u) << "two in the verse, one in the chorus, one in the verse again";

	const RSChartNote& bend = chart->notes[1];
	EXPECT_TRUE(bend.time == 2.5f && bend.sustain == 0.75f && bend.string == 5 && bend.fret == 12 && bend.chord == -1);
	EXPECT_EQ(bend.techniques, static_cast<uint32_t>(RSTechniqueBend | RSTechniqueHammerOn));
	EXPECT_EQ(bend.counted, 1);

	const RSChartNote& chord = chart->notes[2];
	EXPECT_TRUE(chord.time == 6.0f && chord.phrase == 1 && chord.chord == 0 && chord.string == -1 && chord.fret == -1);
	EXPECT_EQ(chord.techniques, static_cast<uint32_t>(RSTechniqueAccent));

	EXPECT_TRUE(chart->notes[3].time == 10.0f && chart->notes[3].string == 1) << "the hard one, not the easy one";
	EXPECT_EQ(chart->notes[3].counted, 0) << "the game doesn't score it";
}

TEST(ChartReads, AChartWithoutChordsOrSectionsIsWhole) {
	FakeGameMemory game = GameWithChart();
	game.Put(kChart + kChords, Range{});
	game.Put(kChart + kSections, Range{});
	PutLevel(game, 0, { Note(6.0f, 2, 7, 1) });
	Follower follower;
	const auto chart = Settle(follower, game);
	EXPECT_TRUE(chart && chart->chords.empty() && chart->sections.empty() && !chart->notes.empty());
}

TEST(ChartReads, ReadsAChartOnceItHasSettled) {
	FakeGameMemory game = GameWithChart();
	Follower follower;
	EXPECT_FALSE(follower.Follow(game, kChart)) << "the game may still be filling it";
	const auto first = follower.Follow(game, kChart);
	EXPECT_TRUE(first && follower.Follow(game, kChart) == first) << "and is read once";

	PutVector<BeatRecord>(game, kChart + kBeats, kBeatRecords + 0x1000, { { 3.0f, 1, 0, 0, 1 } });
	EXPECT_FALSE(follower.Follow(game, kChart)) << "another chart where the last one was";
	const auto second = follower.Follow(game, kChart);
	EXPECT_TRUE(second && second != first && second->beats.size() == 1);
	EXPECT_EQ(first->beats.size(), 3u) << "whoever still holds the last one keeps it";

	EXPECT_FALSE(follower.Follow(game, 0)) << "outside a song";
	EXPECT_FALSE(follower.Follow(game, kChart));
	EXPECT_TRUE(follower.Follow(game, kChart));
}

TEST(ChartReads, AChartTheGameLetsGoOfIsDropped) {
	FakeGameMemory game = GameWithChart();
	Follower follower;
	follower.Follow(game, kChart);
	game.ChangeAfterReading(kChordRecords, [&] { game.Put(kChart + kLevels, Range{}); });
	EXPECT_FALSE(follower.Follow(game, kChart)) << "it went while it was read";
}

namespace {
	// The player's record of each phrase, of which only the level matters here.
	void PutShownLevels(FakeGameMemory& game, const std::vector<int32_t>& levels) {
		const auto end = kStateRecords + static_cast<Address>(levels.size()) * kPhraseStateStride;
		game.Put(kStates + kPhraseStates, Range{ kStateRecords, end });
		for (size_t phrase = 0; phrase < levels.size(); ++phrase)
			game.Put(kStateRecords + static_cast<Address>(phrase) * kPhraseStateStride + kPhraseStateLevel, levels[phrase]);
	}

	std::vector<int32_t> ShownLevels(const FakeGameMemory& game, const SongChart& chart, Address states = kStates) {
		// What the last tick left there.
		std::vector<int32_t> levels{ 7, 7, 7, 7, 7 };
		ReadShownLevels(game, states, chart, levels);
		return levels;
	}

	std::vector<float> Times(const std::vector<RSChartNote>& notes) {
		std::vector<float> times;
		for (const RSChartNote& note : notes)
			times.push_back(note.time);
		return times;
	}
}

TEST(ChartReads, KnowsWhatThePlayerIsShown) {
	FakeGameMemory game = GameWithChart();
	Follower follower;
	const auto chart = Settle(follower, game);
	ASSERT_TRUE(chart);

	PutShownLevels(game, { 0, 0, 1 });
	EXPECT_EQ(ShownLevels(game, *chart), (std::vector<int32_t>{ 0, 0, 1 }));

	const auto easy = Framework::NotesAt(*chart, std::vector<int32_t>{ 0, 0, 0 });
	EXPECT_EQ(Times(easy), (std::vector<float>{ 2.0f, 6.0f, 10.0f }));
	EXPECT_EQ(easy[2].string, 0) << "the easy level's own note";

	const auto mixed = Framework::NotesAt(*chart, std::vector<int32_t>{ 1, kNothingShown, 0 });
	EXPECT_EQ(Times(mixed), (std::vector<float>{ 2.0f, 2.5f, 10.0f })) << "a phrase without a level has no notes";
	EXPECT_TRUE(Framework::NotesAt(*chart, {}).empty());
}

TEST(ChartReads, ShownLevelsThatDontFitTheChartAreUnknown) {
	FakeGameMemory game = GameWithChart();
	Follower follower;
	const auto chart = Settle(follower, game);
	ASSERT_TRUE(chart);

	EXPECT_TRUE(ShownLevels(game, *chart, 0).empty()) << "no player";
	EXPECT_TRUE(ShownLevels(game, *chart).empty()) << "nothing there yet";
	PutShownLevels(game, { 0, 0 });
	EXPECT_TRUE(ShownLevels(game, *chart).empty()) << "another chart's";
	PutShownLevels(game, { 0, 2, 0 });
	EXPECT_TRUE(ShownLevels(game, *chart).empty()) << "a level the chart doesn't have";
	PutShownLevels(game, { 0, -2, 0 });
	EXPECT_TRUE(ShownLevels(game, *chart).empty());
}

TEST(ChartReads, RefusesWhatIsNotAChart) {
	const auto refuses = [](const std::function<void(FakeGameMemory&)>& spoil) {
		FakeGameMemory game = GameWithChart();
		spoil(game);
		Follower follower;
		return !Settle(follower, game);
	};

	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kChart + kLength, 0.0f); })) << "no length yet";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kChart + kBeats, Range{}); })) << "no beats yet";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kChart + kLevels, Range{}); })) << "no levels yet";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kChart + kChords, Range{ kChordRecords, kChordRecords + 5 }); }))
		<< "half a chord";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kChart + kSections, Range{ 0x20000, 0xF0000000 }); }))
		<< "more sections than any chart has";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Erase(kNoteRecords + 0x100000, 4); })) << "a note that isn't there";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kNoteRecords + 0x14, int32_t{ 1 }); })) << "a chord that isn't there";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kIterationRecords, int32_t{ 2 }); })) << "a phrase that isn't there";
	EXPECT_TRUE(refuses([](FakeGameMemory& game) { game.Put(kBeatRecords, 9.0f); })) << "beats out of order";
}
