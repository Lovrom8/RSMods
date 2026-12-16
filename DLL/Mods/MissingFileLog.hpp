#pragma once

#include <windows.h>

namespace MissingFileLog {
	// Logs each path the game's file system could not open, once per path, unless it is a known expected miss.
	void Install();

	// Called from the game thread's frame hook so misses can be tagged main or worker.
	void NoteGameThread();
}
