#pragma once

#include "../Framework/GameMemory.hpp"
#include "../Framework/SongChart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// The arrangement being played. The game's chart object keeps each part of the arrangement file, an SNG, as a vector of
// its records.
namespace ChartReads {
	using Framework::GameAddress;
	using Framework::GameMemory;
	using Framework::SongChart;

	// Where the chart object keeps its vectors, in the September 2022 build and in Learn & Play.
	inline constexpr GameAddress kBeats = 0x34;
	inline constexpr GameAddress kLevels = 0x40;
	inline constexpr GameAddress kPhrases = 0x58;
	inline constexpr GameAddress kPhraseIterations = 0x64;
	inline constexpr GameAddress kChords = 0x94;
	inline constexpr GameAddress kSections = 0xF4;
	inline constexpr GameAddress kLength = 0x148;

	// Beside the chart, the song player keeps how each phrase is going: a vector of 64-byte records, one per phrase
	// iteration. The game looks for the notes to show in the level named there.
	inline constexpr GameAddress kPhraseStates = 0x18;
	inline constexpr GameAddress kPhraseStateStride = 0x40;
	inline constexpr GameAddress kPhraseStateLevel = 0x04;
	inline constexpr int32_t kNothingShown = -1;

	inline constexpr uint8_t kUnusedString = 0xFF;

	struct BeatRecord {
		float time;
		int16_t measure;
		int16_t beat;
		int32_t phraseIteration;
		int32_t mask;
	};
	static_assert(sizeof(BeatRecord) == 16);

	struct PhraseRecord {
		uint8_t solo, disparity, ignore, padding;
		int32_t maxDifficulty;
		int32_t iterations;
		char name[32];
	};
	static_assert(sizeof(PhraseRecord) == 44);

	struct PhraseIterationRecord {
		int32_t phrase;
		float start;
		float end;
		int32_t difficulty[3];
	};
	static_assert(sizeof(PhraseIterationRecord) == 24);

	struct ChordRecord {
		uint32_t mask;
		uint8_t frets[6];
		uint8_t fingers[6];
		int32_t notes[6];
		char name[32];
	};
	static_assert(sizeof(ChordRecord) == 72);

	struct SectionRecord {
		char name[32];
		int32_t number;
		float start;
		float end;
		int32_t firstPhraseIteration;
		int32_t lastPhraseIteration;
		uint8_t strings[36];
	};
	static_assert(sizeof(SectionRecord) == 88);

	// An empty vector has begin == end, which may both be 0.
	struct Range {
		GameAddress begin = 0;
		GameAddress end = 0;

		bool operator==(const Range&) const = default;
		GameAddress Bytes() const { return end - begin; }
	};

	struct LevelRecord {
		uint8_t handPositions[0x30];
		Range notes;
		uint8_t noteCounts[0x28];
		int32_t difficulty;
	};
	static_assert(offsetof(LevelRecord, difficulty) == 0x60);
	static_assert(sizeof(LevelRecord) == 100);

	// The start of a note's record, up to the last field read here.
	struct NoteRecord {
		uint32_t mask;
		uint32_t flags;
		uint32_t hash;
		float time;
		uint8_t string;
		uint8_t fret;
		uint8_t anchorFret;
		uint8_t anchorWidth;
		int32_t chord;
		int32_t chordNotes;
		int32_t phrase;
		int32_t phraseIteration;
		uint8_t unread[0x18];
		float sustain;
	};
	static_assert(offsetof(NoteRecord, chord) == 0x14);
	static_assert(offsetof(NoteRecord, phraseIteration) == 0x20);
	static_assert(offsetof(NoteRecord, sustain) == 0x3C);
	inline constexpr GameAddress kNoteStride = 0x1C8;

	// Far above any chart, so more means the pointers are garbage.
	inline constexpr GameAddress kMaxRecords = 200'000;
	inline constexpr float kMaxSeconds = 100'000.0f;

	// A note's bits in the file, and what plugins get for them.
	inline constexpr uint32_t kIgnoredNote = 0x40000;
	inline constexpr std::array<std::pair<uint32_t, RSTechnique>, 16> kTechniques{ {
		{ 0x8, RSTechniqueMute },
		{ 0x10, RSTechniqueTremolo },
		{ 0x20, RSTechniqueHarmonic },
		{ 0x40, RSTechniquePalmMute },
		{ 0x80, RSTechniqueSlap },
		{ 0x100, RSTechniquePluck },
		{ 0x200, RSTechniqueHammerOn },
		{ 0x400, RSTechniquePullOff },
		{ 0x800, RSTechniqueSlide },
		{ 0x1000, RSTechniqueBend },
		{ 0x4000, RSTechniqueTap },
		{ 0x8000, RSTechniquePinchHarmonic },
		{ 0x10000, RSTechniqueVibrato },
		{ 0x20000, RSTechniqueMute },
		{ 0x400000, RSTechniqueUnpitchedSlide },
		{ 0x4000000, RSTechniqueAccent },
	} };

	// Where one chart keeps everything read here. Another chart's is different, and so is the same one's while it loads.
	struct Layout {
		GameAddress chart = 0;
		float length = 0.0f;
		Range beats, levels, phrases, iterations, chords, sections;

		bool operator==(const Layout&) const = default;
	};

	inline bool HoldsRecords(const Range& range, GameAddress stride) {
		if (range.begin == range.end)
			return true;

		const bool ordered = range.begin >= Framework::kLowestGameObject && range.end > range.begin;
		return ordered && range.Bytes() % stride == 0 && range.Bytes() / stride <= kMaxRecords;
	}

	// nullopt when the vector doesn't hold such records or they can't all be read.
	template <typename Record>
	std::optional<std::vector<Record>> ReadRecords(const GameMemory& memory, const Range& range) {
		if (!HoldsRecords(range, sizeof(Record)))
			return std::nullopt;

		std::vector<Record> records(range.Bytes() / sizeof(Record));
		if (!records.empty() && !memory.ReadBytes(range.begin, records.data(), range.Bytes()))
			return std::nullopt;

		return records;
	}

	// nullopt while the chart isn't there or has no beats and levels yet. Runs every tick, so it allocates nothing.
	inline std::optional<Layout> ReadLayout(const GameMemory& memory, GameAddress chart) {
		if (chart < Framework::kLowestGameObject)
			return std::nullopt;

		Layout layout{ .chart = chart };
		const std::array<std::pair<GameAddress, Range*>, 6> vectors{ {
			{ kBeats, &layout.beats },
			{ kLevels, &layout.levels },
			{ kPhrases, &layout.phrases },
			{ kPhraseIterations, &layout.iterations },
			{ kChords, &layout.chords },
			{ kSections, &layout.sections },
		} };
		for (const auto& [offset, range] : vectors) {
			const auto read = memory.Read<Range>(chart + offset);
			if (!read)
				return std::nullopt;
			*range = *read;
		}

		const auto length = memory.Read<float>(chart + kLength);
		const bool playable = length && std::isfinite(*length) && *length > 0.0f && *length <= kMaxSeconds;
		if (!playable || layout.beats.Bytes() == 0 || layout.levels.Bytes() == 0)
			return std::nullopt;

		layout.length = *length;
		return layout;
	}

	inline bool SameNotes(const std::vector<LevelRecord>& first, const std::vector<LevelRecord>& second) {
		return std::ranges::equal(first, second, [](const LevelRecord& a, const LevelRecord& b) {
			return a.notes == b.notes && a.difficulty == b.difficulty;
		});
	}

	// The file pads a name with zeros; a full one has none.
	template <size_t Size>
	void CopyName(const char (&name)[Size], char (&out)[36]) {
		static_assert(Size < sizeof(out));
		std::memcpy(out, name, Size);
	}

	inline uint32_t Techniques(uint32_t mask) {
		uint32_t techniques = 0;
		for (const auto& [bit, technique] : kTechniques) {
			if (mask & bit)
				techniques |= technique;
		}

		return techniques;
	}

	inline RSChartNote ToNote(const NoteRecord& record) {
		const bool isChord = record.chord >= 0;
		RSChartNote note{ .structSize = sizeof(RSChartNote) };
		note.time = record.time;
		note.sustain = record.sustain;
		note.string = isChord ? -1 : record.string;
		note.fret = isChord ? -1 : record.fret;
		note.chord = isChord ? record.chord : -1;
		note.phrase = record.phraseIteration;
		note.techniques = Techniques(record.mask);
		note.counted = (record.mask & kIgnoredNote) == 0 ? 1 : 0;
		return note;
	}

	// What the game gives a note that belongs to no phrase, which it doesn't score either.
	inline constexpr int32_t kNoPhrase = -1;

	// False when a note can't be read or isn't one.
	inline bool AddLevel(const GameMemory& memory, const LevelRecord& level, SongChart& chart) {
		if (!HoldsRecords(level.notes, kNoteStride))
			return false;

		std::vector<RSChartNote>& notes = chart.levels.emplace_back();
		for (GameAddress at = level.notes.begin; at != level.notes.end; at += kNoteStride) {
			const auto record = memory.Read<NoteRecord>(at);
			const bool timed = record && std::isfinite(record->time) && std::isfinite(record->sustain);
			const bool hasPhrase = record && record->phraseIteration >= kNoPhrase
				&& record->phraseIteration < static_cast<int64_t>(chart.phrases.size());
			const bool hasChord = record && record->chord < static_cast<int64_t>(chart.chords.size());
			if (!timed || !hasPhrase || !hasChord)
				return false;

			if (record->phraseIteration != kNoPhrase)
				notes.push_back(ToNote(*record));
		}

		return true;
	}

	// Where each phrase's hardest level is among the levels.
	inline std::vector<int32_t> HardestLevels(const SongChart& chart, const std::vector<LevelRecord>& levels) {
		std::vector<int32_t> hardest;
		for (const RSChartPhrase& phrase : chart.phrases) {
			const auto level = std::ranges::find(levels, phrase.maxDifficulty, &LevelRecord::difficulty);
			hardest.push_back(level != levels.end() ? static_cast<int32_t>(level - levels.begin()) : kNothingShown);
		}

		return hardest;
	}

	inline bool AddPhrases(const GameMemory& memory, const Layout& layout, SongChart& chart) {
		const auto phrases = ReadRecords<PhraseRecord>(memory, layout.phrases);
		const auto iterations = ReadRecords<PhraseIterationRecord>(memory, layout.iterations);
		if (!phrases || !iterations)
			return false;

		for (const PhraseIterationRecord& iteration : *iterations) {
			if (iteration.phrase < 0 || static_cast<size_t>(iteration.phrase) >= phrases->size())
				return false;

			const PhraseRecord& phrase = (*phrases)[iteration.phrase];
			RSChartPhrase& added = chart.phrases.emplace_back(RSChartPhrase{ .structSize = sizeof(RSChartPhrase) });
			CopyName(phrase.name, added.name);
			added.phrase = iteration.phrase;
			added.start = iteration.start;
			added.end = iteration.end;
			added.maxDifficulty = phrase.maxDifficulty;
		}

		return true;
	}

	inline bool AddBeats(const GameMemory& memory, const Layout& layout, SongChart& chart) {
		const auto beats = ReadRecords<BeatRecord>(memory, layout.beats);
		if (!beats)
			return false;

		for (const BeatRecord& beat : *beats)
			chart.beats.push_back({ sizeof(RSChartBeat), beat.time, beat.measure, beat.beat });
		return std::ranges::is_sorted(chart.beats, {}, &RSChartBeat::time);
	}

	inline bool AddSections(const GameMemory& memory, const Layout& layout, SongChart& chart) {
		const auto sections = ReadRecords<SectionRecord>(memory, layout.sections);
		if (!sections)
			return false;

		for (const SectionRecord& section : *sections) {
			RSChartSection& added = chart.sections.emplace_back(RSChartSection{ .structSize = sizeof(RSChartSection) });
			CopyName(section.name, added.name);
			added.number = section.number;
			added.start = section.start;
			added.end = section.end;
		}

		return true;
	}

	inline bool AddChords(const GameMemory& memory, const Layout& layout, SongChart& chart) {
		const auto chords = ReadRecords<ChordRecord>(memory, layout.chords);
		if (!chords)
			return false;

		for (const ChordRecord& chord : *chords) {
			RSChartChord& added = chart.chords.emplace_back(RSChartChord{ .structSize = sizeof(RSChartChord) });
			CopyName(chord.name, added.name);
			std::ranges::transform(chord.frets, added.frets, [](uint8_t fret) { return fret == kUnusedString ? -1 : fret; });
		}

		return true;
	}

	// nullopt when any part can't be read or doesn't fit the others.
	inline std::optional<SongChart> Read(const GameMemory& memory, const Layout& layout, const std::vector<LevelRecord>& levels) {
		SongChart chart{ .length = layout.length };
		const bool described = AddBeats(memory, layout, chart) && AddSections(memory, layout, chart)
			&& AddPhrases(memory, layout, chart) && AddChords(memory, layout, chart);
		if (!described)
			return std::nullopt;

		for (const LevelRecord& level : levels) {
			if (!AddLevel(memory, level, chart))
				return std::nullopt;
		}

		chart.notes = Framework::NotesAt(chart, HardestLevels(chart, levels));
		return chart;
	}

	// The level each phrase is shown at now, from the player's phrase states; `levels` is empty when they can't be read or
	// aren't this chart's. Runs every tick, so it reuses the vector's memory.
	inline void ReadShownLevels(const GameMemory& memory, GameAddress states, const SongChart& chart, std::vector<int32_t>& levels) {
		levels.clear();
		const auto range = states >= Framework::kLowestGameObject ? memory.Read<Range>(states + kPhraseStates) : std::nullopt;
		if (!range || !HoldsRecords(*range, kPhraseStateStride) || range->Bytes() / kPhraseStateStride != chart.phrases.size())
			return;

		for (GameAddress at = range->begin; at != range->end; at += kPhraseStateStride) {
			const auto level = memory.Read<int32_t>(at + kPhraseStateLevel);
			const bool known = level && *level >= kNothingShown && *level < static_cast<int64_t>(chart.levels.size());
			if (!known) {
				levels.clear();
				return;
			}
			levels.push_back(*level);
		}
	}

	// Keeps one player's chart, reading it once.
	class Follower {
	public:
		// Once per tick, with the player's chart object or 0. Null while there is no chart that can be read. The game makes
		// the vectors before it fills them, so a chart is read once it has looked the same on two ticks.
		std::shared_ptr<const SongChart> Follow(const GameMemory& memory, GameAddress chart) {
			const auto layout = ReadLayout(memory, chart);
			const bool sameLayout = layout && layout == layout_;
			if (sameLayout && chart_)
				return chart_;

			auto levels = layout ? ReadRecords<LevelRecord>(memory, layout->levels) : std::nullopt;
			const bool settled = sameLayout && levels && SameNotes(*levels, levels_);
			layout_ = layout;
			levels_ = std::move(levels).value_or(std::vector<LevelRecord>{});
			chart_ = settled ? ReadSettled(memory) : nullptr;
			return chart_;
		}

	private:
		std::shared_ptr<const SongChart> ReadSettled(const GameMemory& memory) const {
			auto chart = Read(memory, *layout_, levels_);
			// The game may have let go of it meanwhile.
			const bool whole = chart && ReadLayout(memory, layout_->chart) == layout_;
			return whole ? std::make_shared<const SongChart>(std::move(*chart)) : nullptr;
		}

		std::optional<Layout> layout_;
		std::vector<LevelRecord> levels_;
		std::shared_ptr<const SongChart> chart_;
	};
}
