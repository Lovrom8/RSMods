#pragma once

#include "GameReads/RecordedReads.hpp"

#include <optional>

// Debug builds save the game memory behind each kind of read's first success of the run, next to the game in
// RSMods_GameDumps, for GameDumpReplayTests (see Framework/Tests/UnitTests/GameDumps/README.md). In Release
// SaveOnce does nothing and never calls record, so callers need no #ifdef.
namespace GameDumps {
	enum class Kind {
		ChartTuning,
		TunerTuning,
		TrueTuning,
	};

#ifdef _DEBUG
	bool Saved(Kind kind);

	// Saves dump as kind's file, unless another thread saved one first. Logs where it went.
	void SaveFirst(Kind kind, Framework::GameMemoryDump& dump);

	// Records with record(), which returns a dump or nullopt, until it first succeeds for kind, then saves that
	// dump. Writes a file once per kind per run, so call it only where logging is allowed: never in a hook.
	template <typename Record>
	void SaveOnce(Kind kind, Record record) {
		if (Saved(kind))
			return;

		std::optional<Framework::GameMemoryDump> dump = record();
		if (dump)
			SaveFirst(kind, *dump);
	}
#else
	template <typename Record>
	void SaveOnce(Kind, Record&&) {}
#endif
}
