#pragma once

#include <atomic>

// The volume a mixer channel goes back to after we silence it for a while.
// MainThread changes it, and Crowd Control's threads read it.
class HeldVolume {
	static constexpr float kNotHeld = -1.f;
	std::atomic<float> volume_{ kNotHeld };

public:
	void Hold(float volume) noexcept { volume_.store(volume); }
	void Release() noexcept { volume_.store(kNotHeld); }

	bool IsHeld() const noexcept { return volume_.load() != kNotHeld; }

	// The volume the player has set. A live volume above zero was set by the game or an effect since, so it wins.
	float Current(float liveVolume) const noexcept {
		const float held = volume_.load();
		const bool silencedByUs = held != kNotHeld && liveVolume <= 0.f;
		return silencedByUs ? held : liveVolume;
	}
};
