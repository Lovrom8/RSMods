#pragma once

#include "NoteJudgedQueue.hpp"

#include <vector>

// Reports every note the game counts as hit or missed. The game can report a note some time after the strum, so
// use the note's hitTime rather than the moment it arrives here.
namespace NoteJudgedHook {
	// MainThread, before a song can start. Hooks the game on its first call and returns whether the hook is in place;
	// a build it doesn't recognise is left untouched.
	bool Install();

	// MainThread, once per tick before the mods tick: takes over the notes judged since the last one.
	void Tick();

	// MainThread. The notes this tick took over, in the order the game judged them.
	const std::vector<NoteJudgedReads::NoteJudged>& Latest();
}
