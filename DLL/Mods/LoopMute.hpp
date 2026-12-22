#pragma once

#include <optional>

// Silences the backing track on every other pass of a loop. The first pass is always audible.
class LoopMute {
	bool silentPass = false;
	bool silenced = false;
	float volumeBefore = 100.f;

public:
	void Restart() noexcept { silentPass = false; }
	void NextPass() noexcept { silentPass = !silentPass; }

	bool IsSilentPass() const noexcept { return silentPass; }
	bool IsSilenced() const noexcept { return silenced; }

	// Returns the volume to set, or nullopt to leave the volume alone.
	std::optional<float> SetSilenced(bool silence, float currentVolume) noexcept {
		if (silence == silenced)
			return std::nullopt;

		silenced = silence;
		if (silence) {
			volumeBefore = currentVolume;
			return 0.f;
		}

		// The player turned the song up during the silent pass, so keep their volume.
		const bool turnedUp = currentVolume > 0.f;
		if (turnedUp)
			return std::nullopt;

		return volumeBefore;
	}
};
