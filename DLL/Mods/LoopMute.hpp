#pragma once

// Tracks which passes of a loop are silent: every other one. The first pass is always audible.
class LoopMute {
	bool silentPass_ = false;

public:
	void Restart() noexcept { silentPass_ = false; }
	void NextPass() noexcept { silentPass_ = !silentPass_; }

	bool IsSilentPass() const noexcept { return silentPass_; }
};
