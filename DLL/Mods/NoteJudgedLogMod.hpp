#pragma once

#ifdef _DEBUG
#include "../Framework/Framework.hpp"
#include "../GameReads/NoteJudgedReads.hpp"

#include <map>

// Debug builds only: logs every judged note, and our running count beside the game's own totals.
class NoteJudgedLogMod final : public Framework::IMod {
public:
	MOD_ID(NoteJudgedLogMod)
	void OnInitialize(Framework::ModContext& c) override;
	void OnSongEnter(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;

private:
	struct Counts {
		int hit = 0;
		int missed = 0;
		bool changed = false;
	};

	void LogNote(const NoteJudgedReads::NoteJudged& note);
	void LogTotals(Framework::GameAddress player, const Counts& counts) const;

	std::map<Framework::GameAddress, Counts> players_;
};
#endif
