#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "../Framework/GamePhase.hpp"

namespace PlayerMute {
	// IsInSong also includes the tuner and other menus.
	constexpr bool CanToggle(Framework::GamePhase phase, std::string_view menu) noexcept {
		const bool songPhase = phase == Framework::GamePhase::Song;
		const bool playableMenu = menu == "LearnASong_Game" || menu == "Split_Game" ||
			menu == "NonStopPlay_Game" || menu == "ScoreAttack_Game" ||
			menu == "LearnASong_RiffRepeater" || menu == "RiffRepeater";
		return songPhase && playableMenu;
	}

	// One mixer channel's mute, and the volume to go back to.
	class ChannelMute {
		bool muted = false;
		float volumeBeforeMute = 100.f;

	public:
		// Returns the volume to set. A channel turned up since it was muted is audible again, so it gets muted.
		float Toggle(float currentVolume) noexcept {
			const bool silenced = muted && currentVolume <= 0.f;
			if (silenced) {
				muted = false;
				return volumeBeforeMute;
			}

			volumeBeforeMute = currentVolume;
			muted = true;
			return 0.f;
		}

		bool IsMuted() const noexcept { return muted; }
	};

	class Popup {
		using Time = std::chrono::steady_clock::time_point;
		Time until{};
		std::string message;

	public:
		void Show(std::string_view channel, bool muted, Time now) {
			message = std::string(channel) + (muted ? " muted" : " unmuted");
			until = now + std::chrono::seconds(3);
		}

		std::string_view Text(Time now) const {
			return now < until ? std::string_view(message) : std::string_view{};
		}
	};
}
