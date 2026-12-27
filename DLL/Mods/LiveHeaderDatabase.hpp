#pragma once

#include "LiveHeaderSession.hpp"

// The game's song header database, Static.Songs.Headers, written through the game's own JSON setter.
namespace LiveHeaderDatabase {
	// Byte-checks the game functions the writes call, on the first call only. False leaves the feature off.
	bool Available();

	// Game thread only. Sets the string attributes of the listed entries. Every entry is checked before the first
	// write: Retry when one is not loaded yet, Failed when the game's code faults or refuses a write.
	LiveHeaderEdits::Session::Write Write(const LiveHeaderEdits::Entries& changes);
}
