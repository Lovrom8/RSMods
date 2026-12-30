#pragma once

// Auto pickup switching for one instrument: the evidence accumulator behind a stale-model pause. When a long run
// of clean charted notes stops matching the fitted model (strings, cable, tone knob or another guitar; the cause is
// not known), Auto pauses, takes no further evidence, and the notes stop training the session pool until the player
// resumes. Pure policy, portable, no allocation.

#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace PickupAutoSwitch {
	using PickupPositionModel::Abstain;
	using PickupPositionModel::Model;
	using PickupPositionModel::Vote;

	// Far longer than the three-note switch rule: about 17 s of notes at three a second.
	inline constexpr std::size_t kDriftWindow = 50;
	// Rise of the window's median distance over the fit's cross-validated median, in Mahalanobis units. Small
	// electrical changes moved it 0.1-0.6 without hurting accuracy; tone at 0 and wrong lengths 1.5-4.0.
	inline constexpr float kDriftDistance = 1.0f;
	// Share of the window outside the out-of-set limit, required as well. Tone at 0 left 38-54% of notes out of set,
	// so a higher bar would miss it; the distance rise is what separates it from ordinary notes (20-43%).
	inline constexpr float kDriftOutOfSetRate = 0.35f;

	enum class State : std::uint8_t {
		Running,
		// "Input changed - Auto paused": the notes no longer match the model, for a reason the model cannot name.
		InputChanged,
	};

	// Compares the last kDriftWindow notes that reached the model with the fit's cross-validated baseline.
	class StaleModelMonitor {
	public:
		explicit StaleModelMonitor(const Model& model) noexcept
			: baseline_(model.baselineDistance), limit_(model.outOfSetDistance) {}

		// True when the window is full and shows a stale model.
		bool Observe(const Vote& vote) noexcept {
			if (!Measured(vote))
				return false;

			Remember(vote.distance);
			if (count_ < kDriftWindow)
				return false;

			const bool distanceRose = MedianDistance() - baseline_ >= kDriftDistance;
			const bool oftenOutOfSet = OutOfSetRate() >= kDriftOutOfSetRate;
			return distanceRose && oftenOutOfSet;
		}

		void Clear() noexcept {
			count_ = 0;
			next_ = 0;
		}

		float MedianDistance() const noexcept {
			std::array<float, kDriftWindow> sorted = distances_;
			const auto middle = sorted.begin() + static_cast<std::ptrdiff_t>(count_ / 2);
			std::nth_element(sorted.begin(), middle, sorted.begin() + static_cast<std::ptrdiff_t>(count_));
			return *middle;
		}

		float OutOfSetRate() const noexcept {
			std::size_t outside = 0;
			for (std::size_t i = 0; i < count_; ++i) {
				if (!(distances_[i] <= limit_))
					++outside;
			}

			return count_ == 0 ? 0.0f : static_cast<float>(outside) / static_cast<float>(count_);
		}

	private:
		// The note passed the extractor's abstain rules and a trained model measured its distance.
		static bool Measured(const Vote& vote) noexcept {
			return vote.reason == Abstain::None || vote.reason == Abstain::LowConfidence
				|| vote.reason == Abstain::OutOfSet;
		}

		void Remember(float distance) noexcept {
			distances_[next_] = distance;
			next_ = (next_ + 1) % kDriftWindow;
			count_ = (std::min)(count_ + 1, kDriftWindow);
		}

		float baseline_ = 0.0f;
		float limit_ = 0.0f;
		std::array<float, kDriftWindow> distances_{};
		std::size_t next_ = 0;
		std::size_t count_ = 0;
	};

	class AutoSwitch {
	public:
		AutoSwitch(const Model& model, std::uint8_t current, float margin = PickupPositionModel::kMinimumMargin) noexcept
			: evidence_(current, margin), monitor_(model) {}

		// Every clean charted note's vote, in order. True when this vote changed the position. While paused, and on
		// the note that pauses, nothing reaches the evidence.
		bool Add(const Vote& vote) noexcept {
			if (state_ == State::InputChanged)
				return false;

			if (monitor_.Observe(vote)) {
				state_ = State::InputChanged;
				return false;
			}

			return evidence_.Add(vote);
		}

		// The player accepts the input as it is now: the evidence and the monitor's window start over.
		void Resume() noexcept {
			state_ = State::Running;
			evidence_.Reset(evidence_.Current());
			monitor_.Clear();
		}

		// A manual change restarts the evidence; it does not resume a pause, since the input is still unexplained.
		void Reset(std::uint8_t current) noexcept {
			evidence_.Reset(current);
		}

		State Status() const noexcept { return state_; }
		std::uint8_t Position() const noexcept { return evidence_.Current(); }
		const StaleModelMonitor& Monitor() const noexcept { return monitor_; }

	private:
		PickupPositionModel::EvidenceAccumulator evidence_;
		StaleModelMonitor monitor_;
		State state_ = State::Running;
	};
}
