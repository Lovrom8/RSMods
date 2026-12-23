#pragma once

#include "../Framework/GameMemory.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

// What the game knows about a note at the moment it is counted as hit or missed. A chord is one note here.
namespace NoteJudgedReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	struct NoteJudged {
		GameAddress player = 0;
		// The player's vtable, which tells the game modes apart.
		GameAddress playerType = 0;
		bool hit = false;
		// The chart's time and, for a hit, the song time the game registered it. In seconds.
		float noteTime = 0.f;
		float hitTime = 0.f;
		// The chart's technique bits.
		uint32_t flags = 0;
		// Both 255 for a chord.
		uint8_t string = 0;
		uint8_t fret = 0;
		// -1 for a single note.
		int32_t chordId = -1;
		// -1 for a note the game reports but leaves out of its totals.
		int32_t phraseIteration = -1;
	};

	inline constexpr GameAddress kNoteChart = 0x2C;
	inline constexpr GameAddress kNoteHitTime = 0xC4;

	// The start of a chart note, up to the last field read here.
	struct ChartNote {
		uint32_t flags;
		uint32_t unknown04[2];
		float time;
		uint8_t string;
		uint8_t fret;
		uint8_t anchor[2];
		int32_t chordId;
		uint32_t unknown18[2];
		int32_t phraseIteration;
	};
	static_assert(offsetof(ChartNote, time) == 0xC);
	static_assert(offsetof(ChartNote, string) == 0x10);
	static_assert(offsetof(ChartNote, chordId) == 0x14);
	static_assert(offsetof(ChartNote, phraseIteration) == 0x20);

	// nullopt when the player, the note or its chart entry can't be read.
	inline std::optional<NoteJudged> Read(const GameMemory& memory, GameAddress player, GameAddress note, bool hit) {
		const auto playerType = memory.ReadPointer(player, 0);
		const auto chartAddress = memory.ReadPointer(note, kNoteChart);
		if (!playerType || !chartAddress)
			return std::nullopt;

		const auto chart = memory.Read<ChartNote>(*chartAddress);
		const auto hitTime = memory.Read<float>(note + kNoteHitTime);
		if (!chart || !hitTime)
			return std::nullopt;

		return NoteJudged{
			.player = player,
			.playerType = *playerType,
			.hit = hit,
			.noteTime = chart->time,
			.hitTime = hit ? *hitTime : 0.f,
			.flags = chart->flags,
			.string = chart->string,
			.fret = chart->fret,
			.chordId = chart->chordId,
			.phraseIteration = chart->phraseIteration,
		};
	}
}
