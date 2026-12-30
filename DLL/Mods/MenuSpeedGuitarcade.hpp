#pragma once

// Tells a Guitarcade round apart from its menus and score screens, which the menu name does not.
namespace MenuSpeedGuitarcade {
	// Call from MainThread. Safe to call again. Returns false when rounds cannot be told apart.
	bool Install();

	// Also true where Install has not succeeded, so Guitarcade then stays at normal speed.
	bool RoundLive();

	// For a round that was left without a result.
	void Reset();
}
