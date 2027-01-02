#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace ScoreAttackSpeedPolicy {
	inline bool IsLearnASongRunMenu(std::string_view menu) noexcept {
		return menu == "LearnASong_Game" || menu == "Split_Game" || menu == "LearnASong_Pause";
	}

	inline bool SameRun(std::uintptr_t player, std::uintptr_t currentPlayer,
		std::string_view key, std::string_view currentKey) noexcept {
		return player && player == currentPlayer && !key.empty() && key == currentKey;
	}

	// Wwise can report small float drift at the default speed.
	inline bool IsModifiedTimeStretch(float value) noexcept {
		return std::isfinite(value) && value > 0.f && (value <= 99.5f || value >= 100.5f);
	}

	class RunLatch {
	public:
		void BeginRun(bool modifiedAtStart) noexcept {
			const std::uint8_t state = static_cast<std::uint8_t>(kRunActive | (modifiedAtStart ? kSpeedModified : 0));
			state_.store(state, std::memory_order_relaxed);
		}

		void RestartRun() noexcept {
			std::uint8_t state = state_.load(std::memory_order_relaxed);
			while ((state & kRunActive) != 0 && (state & kSpeedModified) != 0) {
				const auto restarted = static_cast<std::uint8_t>(kRunActive | kNeedsFullReplay);
				if (state_.compare_exchange_weak(state, restarted, std::memory_order_relaxed))
					return;
			}
		}

		void EndRun() noexcept {
			state_.fetch_and(kSpeedModified | kNeedsFullReplay, std::memory_order_relaxed);
		}

		void Reset() noexcept {
			state_.store(0, std::memory_order_relaxed);
		}

		// Takes a Time_Stretch value or a speed in percent: both are 100 at normal speed.
		void ObserveTimeStretch(bool available, float value) noexcept {
			if (!available || !IsModifiedTimeStretch(value))
				return;

			std::uint8_t state = state_.load(std::memory_order_relaxed);
			while ((state & kRunActive) != 0 && (state & kSpeedModified) == 0) {
				const auto modifiedState = static_cast<std::uint8_t>(state | kSpeedModified);
				if (state_.compare_exchange_weak(state, modifiedState, std::memory_order_relaxed))
					return;
			}
		}

		bool IsActive() const noexcept {
			return (state_.load(std::memory_order_relaxed) & kRunActive) != 0;
		}

		bool IsModified() const noexcept {
			return (state_.load(std::memory_order_relaxed) & kSpeedModified) != 0;
		}

		bool NeedsFullReplay() const noexcept {
			return (state_.load(std::memory_order_relaxed) & kNeedsFullReplay) != 0;
		}

	private:
		static constexpr std::uint8_t kRunActive = 0x01;
		static constexpr std::uint8_t kSpeedModified = 0x02;
		static constexpr std::uint8_t kNeedsFullReplay = 0x04;

		std::atomic<std::uint8_t> state_{};
	};
}
