#pragma once

// The hooks that speed up the clocks the game reads. Call both from MainThread.
namespace MenuSpeedClocks {
	// Safe to call again. Returns false when the clocks are not hooked.
	bool Install();

	// 1 is normal speed. Does nothing until Install has succeeded.
	void SetSpeed(int factor);
}
