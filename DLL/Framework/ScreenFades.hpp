#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <vector>

namespace Framework {
	enum class ScreenEffect { Saturation, Color };
	inline constexpr std::size_t kScreenEffects = 2;

	struct ScreenFade {
		ScreenEffect effect{};
		// Red, green and blue; a saturation uses only the first.
		std::array<float, 3> amount{};
		// Seconds to get there, to stay, and to come back.
		float in = 0;
		float hold = 0;
		float out = 0;
	};

	// The game's side, called on its frame thread only.
	class GameScreen {
	public:
		virtual ~GameScreen() = default;
		virtual void Start(const ScreenFade& fade) = 0;
	};

	// Fades of the whole picture. The game runs each to its end and back by itself, so nothing has to undo them.
	class ScreenFades {
	public:
		using Clock = std::chrono::steady_clock;

		// MainThread. False while an earlier fade of the same effect runs: the game would come back to that one's middle.
		bool Request(const ScreenFade& fade, Clock::time_point now);

		// The game's frame thread, once per frame. Never waits for MainThread.
		void Apply(GameScreen& game);

	private:
		std::mutex mutex_;
		std::vector<ScreenFade> pending_;
		std::array<Clock::time_point, kScreenEffects> busyUntil_{};

		// So a frame without a fade costs one read.
		std::atomic<bool> waiting_ = false;

		// The frame thread's own.
		std::vector<ScreenFade> starting_;
	};

	ScreenFades& Screen();
}
