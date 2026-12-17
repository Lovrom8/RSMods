#pragma once

#include "../Framework/Framework.hpp"

// Per-player input mode on the Multiplayer Options screen.
//
// Stock Rocksmith lets only player 1 choose an input mode; player 2 is forced back onto the Real Tone
// Cable whenever that screen builds. The "Input" slider and "Available Inputs" button rows for each
// player come from the multiplayer menu asset (ui_menu_pillar_multiplayer.database.json + mp_options.gfx)
// that the GUI's Add Direct Connect action injects into cache.psarc. This mod is what makes those rows
// work. It is always installed and stays in passthrough until it sees the complete set of rows, so a
// game without the menu asset behaves exactly like stock.
class MultiplayerInputModeMod : public Framework::IMod {
public:
	MOD_ID(MultiplayerInputModeMod)

	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};

namespace MultiplayerInputMode {
	// Values the game stores in the per-profile "InputMode" property.
	enum InputMode : unsigned char {
		RealToneCable = 0,
		Microphone = 1,
		Disconnected = 2,
		DirectConnect = 3,
		Unset = 4, // Read-only: the game's setter rejects anything >= 4.
	};

	// Player indexes as the menu code uses them. Not the same numbering as player input ids, where
	// player 1 is 0 but player 2 is 2 (1 is player 1's microphone).
	inline constexpr unsigned int PlayerOne = 0;
	inline constexpr unsigned int PlayerTwo = 1;
}
