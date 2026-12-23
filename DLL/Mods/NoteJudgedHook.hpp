#pragma once

#include "NoteJudgedQueue.hpp"

// Reports every note the game counts as hit or missed. The game can report a note some time after the strum, so
// use the note's hitTime rather than the moment it arrives here.
namespace NoteJudgedHook {
	// Call before a song can start. Returns false, leaving the game untouched, on a build it doesn't recognise.
	bool Install();

	// The queue has one reader, on MainThread.
	NoteJudgedQueue& Queue();
}
