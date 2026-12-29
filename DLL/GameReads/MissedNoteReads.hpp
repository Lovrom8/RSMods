#pragma once

#include "../Framework/GameMemory.hpp"
#include "../WaitOnMissedNotesPolicy.hpp"

#include <array>
#include <cstdint>
#include <optional>

// What wait on missed notes reads from a Learn a Song game, written against GameMemory so a test can lay it out.
// Each function returns nullopt (or an empty target) when a link is missing.
namespace MissedNoteReads {
	using Framework::GameAddress;
	using Framework::GameMemory;
	using WaitOnMissedNotesPolicy::NoteTarget;

	// GamePlaysong's active flags, which DispatchGameFlags sets and clears: pause is 1, freeze is 2.
	inline constexpr GameAddress kGameFlags = 0x10;
	inline constexpr std::uint32_t kPauseFlag = 1;
	inline constexpr std::uint32_t kFreezeFlag = 2;

	// GameComponentRepetitionSong's count of missed notes and chords.
	inline constexpr GameAddress kMissedTotal = 0x40;

	// GameComponentMissedBeat keeps a NoteRating of the last missed note while the game still listens for it late.
	inline constexpr GameAddress kMissedRating = 0x28;
	// The NoteRating: the note's MIDI number, and for a chord its chord record, whose six MIDI notes start at +0x10.
	inline constexpr GameAddress kRatingNote = 0x0;
	inline constexpr GameAddress kRatingChord = 0x1C;
	inline constexpr GameAddress kChordNotes = 0x10;

	inline std::optional<std::uint32_t> GameFlags(const GameMemory& memory, GameAddress game) {
		if (game < Framework::kLowestGameObject)
			return std::nullopt;

		return memory.Read<std::uint32_t>(game + kGameFlags);
	}

	inline std::int32_t MissedTotal(const GameMemory& memory, GameAddress counters) {
		if (counters < Framework::kLowestGameObject)
			return -1;

		const auto total = memory.Read<std::int32_t>(counters + kMissedTotal);
		if (!total || *total < 0)
			return -1;

		return *total;
	}

	// The notes of the last missed note or chord, or an empty target when the game holds none.
	inline NoteTarget MissedNote(const GameMemory& memory, GameAddress missedBeat) {
		NoteTarget target;
		const auto rating = memory.ReadPointer(missedBeat, kMissedRating);
		if (!rating)
			return target;

		const auto chord = memory.ReadPointer(*rating, kRatingChord);
		if (!chord) {
			const auto note = memory.Read<std::int32_t>(*rating + kRatingNote);
			if (note)
				target.Add(*note);

			return target;
		}

		const auto notes = memory.Read<std::array<std::int32_t, WaitOnMissedNotesPolicy::kMaxNotes>>(*chord + kChordNotes);
		if (!notes)
			return target;

		for (const std::int32_t note : *notes)
			target.Add(note);

		return target;
	}
}
