#pragma once

#include <chrono>
#include <string_view>

namespace PlayerMute {
	// IsInSong also includes the tuner and other menus.
	constexpr bool CanToggle(std::string_view menu) noexcept {
		return menu == "LearnASong_Game" || menu == "Split_Game" ||
			menu == "NonStopPlay_Game" || menu == "ScoreAttack_Game" ||
			menu == "LearnASong_RiffRepeater" || menu == "RiffRepeater";
	}

	class Popup {
		using Time = std::chrono::steady_clock::time_point;
		Time until{};
		std::string_view message;

	public:
		void Show(bool player2, bool muted, Time now) {
			message = player2
				? (muted ? "Player 2 muted" : "Player 2 unmuted")
				: (muted ? "Player 1 muted" : "Player 1 unmuted");
			until = now + std::chrono::seconds(3);
		}

		std::string_view Text(Time now) const {
			return now < until ? message : std::string_view{};
		}
	};
}
