#pragma once

// The game's side of Framework::Objects(). September 2022 only.
namespace GameObjectChanges {
	// MainThread. Whether this game's objects can be changed; the first call checks and logs why not.
	bool Available();

	// The game's frame thread, once per frame.
	void OnFrame();
}
