#pragma once

#include "../Framework/Framework.hpp"

#include <cstdint>

// Wait on missed notes in Learn a Song and Riff Repeater. When the game counts a note as missed, the song stops with
// the game's own freeze (the one the lessons use) and goes on when the game's onset detector hears that note.
//
// The game's Learn a Song Tick slot hosts the work, so the game is only touched on its own UI thread. The slot stays
// patched once installed; switched off, the hook ends any wait on its next tick and then only passes through.
class WaitOnMissedNotesMod final : public Framework::IMod {
public:
	MOD_ID(WaitOnMissedNotesMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;

private:
	// The hook's wait and resume counts this MainThread last logged.
	std::uint32_t loggedWaits_ = 0;
	std::uint32_t loggedResumes_ = 0;
};
