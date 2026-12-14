#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

namespace ScoreAttackSpeedPolicy {
	// Wwise can report small float drift at the default speed.
	inline bool IsModifiedTimeStretch(float value) noexcept {
		return std::isfinite(value) && (value <= 99.5f || value >= 100.5f);
	}

	class RunLatch {
	public:
		void BeginRun(bool modifiedAtStart) noexcept {
			const std::uint8_t state = static_cast<std::uint8_t>(kRunActive | (modifiedAtStart ? kSpeedModified : 0));
			state_.store(state, std::memory_order_relaxed);
		}

		void EndRun() noexcept {
			state_.fetch_and(kSpeedModified, std::memory_order_relaxed);
		}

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

	private:
		static constexpr std::uint8_t kRunActive = 0x01;
		static constexpr std::uint8_t kSpeedModified = 0x02;

		std::atomic<std::uint8_t> state_{};
	};
}
