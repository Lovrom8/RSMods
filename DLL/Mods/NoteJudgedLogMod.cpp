#include "../stdafx.h"
#include "NoteJudgedLogMod.hpp"

#ifdef _DEBUG
#include "../MemUtil.hpp"
#include "../SongSession.hpp"
#include "NoteJudgedHook.hpp"

using Framework::ModContext;

namespace {
	const char* ModeName(Framework::GameAddress playerType) {
		// In the order of SessionLayout::songPlayerTypes.
		constexpr const char* kNames[] = { "Song", "Learn a Song", "Score Attack", "Lesson" };
		const auto types = SongSession::Layout().songPlayerTypes;
		static_assert(std::size(kNames) == std::tuple_size_v<decltype(types)>);

		for (size_t i = 0; i < types.size(); ++i) {
			if (types[i] == playerType)
				return kNames[i];
		}

		return "Unknown mode";
	}
}

void NoteJudgedLogMod::OnInitialize(ModContext&) {
	if (NoteJudgedHook::Install())
		LOG_INFO("(NOTE JUDGED) Logging hits and misses" << std::endl);
	else
		LOG_WARNING("(NOTE JUDGED) The hook could not be installed" << std::endl);
}

void NoteJudgedLogMod::OnSongEnter(ModContext&) {
	players_.clear();
}

void NoteJudgedLogMod::OnTick(ModContext&) {
	while (const auto note = NoteJudgedHook::Queue().Pop())
		LogNote(*note);

	for (auto& [player, counts] : players_) {
		if (counts.changed)
			LogTotals(player, counts);
		counts.changed = false;
	}

	if (const size_t dropped = NoteJudgedHook::Queue().TakeDropped())
		LOG_WARNING("(NOTE JUDGED) Dropped " << dropped << " notes" << std::endl);
}

void NoteJudgedLogMod::LogNote(const NoteJudgedReads::NoteJudged& note) {
	const bool counted = note.phraseIteration != -1;
	if (counted) {
		Counts& counts = players_[note.player];
		++(note.hit ? counts.hit : counts.missed);
		counts.changed = true;
	}

	LOG_INFO("(NOTE JUDGED) " << ModeName(note.playerType) << ", " << (note.hit ? "hit" : "miss") << (counted ? "" : ", not counted")
		<< ": string " << static_cast<int>(note.string) << ", fret " << static_cast<int>(note.fret)
		<< ", chord " << note.chordId << ", flags 0x" << std::hex << note.flags << std::dec
		<< ", note time " << note.noteTime << ", hit time " << note.hitTime << std::endl);
}

void NoteJudgedLogMod::LogTotals(Framework::GameAddress player, const Counts& counts) const {
	const bool scoreAttack = SongSession::IsScoreAttackPlayer(player);
	const uintptr_t data = SongSession::GetNoteDataForPlayer(player, scoreAttack);

	int32_t gameHit = 0;
	int32_t gameMissed = 0;
	bool read = data
		&& MemUtil::TryRead(data + (scoreAttack ? 0x4C : 0x30), gameHit)
		&& MemUtil::TryRead(data + (scoreAttack ? 0x50 : 0x40), gameMissed);

	// Score Attack counts chords apart from single notes.
	if (read && scoreAttack) {
		int32_t chordsHit = 0;
		int32_t chordsMissed = 0;
		read = MemUtil::TryRead(data + 0x5C, chordsHit) && MemUtil::TryRead(data + 0x60, chordsMissed);
		gameHit += chordsHit;
		gameMissed += chordsMissed;
	}

	LOG_INFO("(NOTE JUDGED) Player 0x" << std::hex << player << std::dec << ": "
		<< counts.hit << " hit, " << counts.missed << " missed" << std::endl);
	if (read)
		LOG_INFO("(NOTE JUDGED) The game's totals: " << gameHit << " hit, " << gameMissed << " missed" << std::endl);
}

static Framework::ModRegistrar<NoteJudgedLogMod> _noteJudgedLogModReg;
#endif
