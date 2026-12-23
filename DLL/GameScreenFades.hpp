#pragma once

// The game's side of Framework::Screen().
namespace GameScreenFades {
	// MainThread. Whether this game's picture can be faded; the first call checks and logs why not.
	bool Available();

	// The game's frame thread, once per frame.
	void OnFrame();
}
