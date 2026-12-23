#include "ScreenFades.hpp"

namespace Framework {
	namespace {
		// The game starts a fade a frame or more after it is asked for, and its clock isn't ours.
		constexpr std::chrono::milliseconds kMargin{ 500 };

		std::chrono::milliseconds LengthOf(const ScreenFade& fade) {
			return std::chrono::milliseconds(static_cast<long long>((fade.in + fade.hold + fade.out) * 1000.0f));
		}
	}

	bool ScreenFades::Request(const ScreenFade& fade, Clock::time_point now) {
		std::lock_guard<std::mutex> lock(mutex_);
		auto& busyUntil = busyUntil_[static_cast<std::size_t>(fade.effect)];
		if (now < busyUntil)
			return false;

		busyUntil = now + LengthOf(fade) + kMargin;
		pending_.push_back(fade);
		waiting_ = true;
		return true;
	}

	void ScreenFades::Apply(GameScreen& game) {
		if (!waiting_)
			return;

		{
			const std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
			if (!lock)
				return;

			starting_.swap(pending_);
			waiting_ = false;
		}

		for (const ScreenFade& fade : starting_)
			game.Start(fade);
		starting_.clear();
	}

	ScreenFades& Screen() {
		static ScreenFades fades;
		return fades;
	}
}
