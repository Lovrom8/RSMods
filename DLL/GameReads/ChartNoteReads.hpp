#pragma once

#include "../Framework/GameMemory.hpp"
#include "../PickupSongNotes.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

// The chart's notes at every difficulty level, as the game's search for the next note (0x00559B50, LP RVA 0x15AF00)
// indexes them: levels at song +0x40 (100-byte records), each level's notes at +0x30 (456-byte records whose first 0x40
// bytes are the SNG note: mask +0x00, time +0x0C, string +0x10, fret +0x11). Written against GameMemory so a test can
// lay a chart out. A song that is still loading reads as nullopt.
namespace ChartNoteReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	inline constexpr GameAddress kSongLevels = 0x40;
	inline constexpr GameAddress kLevelNotes = 0x30;
	inline constexpr std::uint32_t kLevelSize = 100;
	inline constexpr std::uint32_t kNoteSize = 0x1C8;
	inline constexpr GameAddress kNoteMask = 0x00;
	inline constexpr GameAddress kNoteTime = 0x0C;
	inline constexpr GameAddress kNoteString = 0x10;
	inline constexpr GameAddress kNoteFret = 0x11;

	inline constexpr std::uint32_t kMaxLevels = 128;
	inline constexpr std::uint32_t kMaxNotesPerLevel = 100000;
	inline constexpr std::uint32_t kMaxNotes = 400000;

	struct Span {
		GameAddress begin = 0;
		std::uint32_t count = 0;
	};

	// The std::vector at object + offset as whole records, at most limit of them.
	inline std::optional<Span> ReadVector(const GameMemory& memory, GameAddress object, GameAddress offset,
		std::uint32_t size, std::uint32_t limit) {
		const auto range = memory.Read<std::array<GameAddress, 2>>(object + offset);
		if (!range)
			return std::nullopt;

		const auto [begin, end] = *range;
		const bool ordered = begin >= Framework::kLowestGameObject && end >= begin;
		const bool whole = ordered && (end - begin) % size == 0 && (end - begin) / size <= limit;
		if (!whole)
			return std::nullopt;

		return Span{ begin, (end - begin) / size };
	}

	// The SNG part of one note record, or nullopt when it cannot be read or is not a note.
	inline std::optional<PickupSongNotes::ChartNote> ReadNote(const GameMemory& memory, GameAddress note) {
		const auto mask = memory.Read<std::uint32_t>(note + kNoteMask);
		const auto time = memory.Read<float>(note + kNoteTime);
		const auto string = memory.Read<std::int8_t>(note + kNoteString);
		const auto fret = memory.Read<std::int8_t>(note + kNoteFret);
		const bool timed = time && std::isfinite(*time) && *time >= 0.0f && *time <= 4000.0f;
		if (!mask || !timed || !string || !fret)
			return std::nullopt;

		return PickupSongNotes::ChartNote{ *time, *string, *fret, *mask };
	}

	// Every note of every level. nullopt while the levels are not filled in.
	inline std::optional<std::vector<PickupSongNotes::ChartNote>> ReadAllLevels(const GameMemory& memory, GameAddress song) {
		if (song < Framework::kLowestGameObject)
			return std::nullopt;

		const auto levels = ReadVector(memory, song, kSongLevels, kLevelSize, kMaxLevels);
		if (!levels || !levels->count)
			return std::nullopt;

		std::vector<PickupSongNotes::ChartNote> notes;
		for (std::uint32_t level = 0; level < levels->count; ++level) {
			const auto records = ReadVector(memory, levels->begin + level * kLevelSize, kLevelNotes, kNoteSize, kMaxNotesPerLevel);
			if (!records)
				continue;

			for (std::uint32_t index = 0; index < records->count && notes.size() < kMaxNotes; ++index) {
				if (auto note = ReadNote(memory, records->begin + index * kNoteSize))
					notes.push_back(*note);
			}
		}

		return notes;
	}
}
