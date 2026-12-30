#pragma once

// Auto pickup switching for one instrument: the evidence accumulator behind an optional stale-model pause. When a
// long run of clean charted notes stops matching the fitted model (strings, cable, tone knob or another guitar; the
// cause is not known), a pausing policy takes no further evidence, and the notes stop training the session pool until
// the player resumes; the pause is off by default (kOnStaleModel). A note the chart puts on one string but the player
// fretted on another can still land inside another position's class; the alternate-fingering guard turns such a vote
// into an abstention. Pure policy, portable, no allocation.

#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace PickupAutoSwitch {
	using PickupPositionModel::Abstain;
	using PickupPositionModel::Extractor;
	using PickupPositionModel::Model;
	using PickupPositionModel::NoteFeatures;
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

	enum class OnStaleModel : std::uint8_t { Continue, Pause };
	// Off: the drift thresholds come from the synthetic model, not from recordings. On held-out EGFxSet streams the
	// pause fired in 18 of 30 unchanged ten-minute streams and caught 2 of 29 real switches, which it then blocked.
	// The monitor still measures, so a calibrated threshold can turn the pause back on.
	inline constexpr OnStaleModel kOnStaleModel = OnStaleModel::Continue;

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
		AutoSwitch(const Model& model, std::uint8_t current, OnStaleModel onStale = kOnStaleModel,
			float margin = PickupPositionModel::kMinimumMargin) noexcept
			: evidence_(current, margin), monitor_(model), onStale_(onStale) {}

		// Every clean charted note's vote, in order. True when this vote changed the position. While paused, and on
		// the note that pauses, nothing reaches the evidence.
		bool Add(const Vote& vote) noexcept {
			if (state_ == State::InputChanged)
				return false;

			const bool stale = monitor_.Observe(vote);
			if (stale && onStale_ == OnStaleModel::Pause) {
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
		OnStaleModel onStale_ = kOnStaleModel;
		State state_ = State::Running;
	};

	// Another string sounds the same pitch when its nearest fret is within this many semitones of it.
	inline constexpr float kSamePitchSemitones = 0.25f;
	// An alternative explains an opposing vote only when it is this much closer to the current position's class
	// than the charted fingering is to the class it voted for, in Mahalanobis units, and no farther from it than
	// the fit's cross-validated median.
	inline constexpr float kAlternativeMargin = 0.5f;

	// Where a note can be fretted on this instrument now.
	struct Fretboard {
		// Sounding pitch of each open string in the current tuning, lowest string first.
		std::span<const float> openStringsHz;
		float scaleLengthMm = 648.0f;
		int capo = 0;
		int highestFret = 22;
	};

	struct Fingering {
		int string = 0;
		int fret = 0;
	};

	// The fret that sounds the charted pitch on another string, when that string can reach it above the capo.
	inline std::optional<int> SamePitchFret(const Fretboard& board, Fingering charted, int string) noexcept {
		const float chartedOpenHz = board.openStringsHz[static_cast<std::size_t>(charted.string)];
		const float pitch = chartedOpenHz * std::exp2(static_cast<float>(charted.fret) / 12.0f);
		const float semitones = 12.0f * std::log2(pitch / board.openStringsHz[static_cast<std::size_t>(string)]);
		const float fret = std::round(semitones);
		const bool samePitch = std::fabs(semitones - fret) < kSamePitchSemitones;
		const bool reachable = fret >= static_cast<float>(board.capo) && fret <= static_cast<float>(board.highestFret);
		if (!samePitch || !reachable)
			return std::nullopt;

		return static_cast<int>(fret);
	}

	// The alternative fits the current position as well as an ordinary calibration note does, and better than the
	// charted fingering fits the position it voted for.
	inline bool ExplainsVote(const Model& model, const NoteFeatures& alternative, std::uint8_t current,
		const Vote& vote) noexcept {
		const float distance = PickupPositionModel::ClassDistance(model, alternative, current);
		const bool strongFit = distance <= model.baselineDistance;
		const bool closer = distance + kAlternativeMargin <= vote.distance;
		return strongFit && closer;
	}

	// Run on every clean charted note before it reaches AutoSwitch::Add, with the extractor that just measured it;
	// a note it abstains on is also kept out of session profiling. Only an in-set, confident vote against the current
	// position is checked: each other string that can sound the pitch costs one mm curve (37 x 30 cosines) and one
	// class distance (49 x 49), with no FFT. When one of them explains the vote, the vote becomes
	// Abstain::AlternateFingering. Returns the number of fingerings scored.
	inline std::size_t GuardAlternateFingering(const Model& model, const Extractor& extractor, const NoteFeatures& features,
		const Fretboard& board, Fingering charted, std::uint8_t current, Vote& vote) noexcept {
		const int strings = static_cast<int>(board.openStringsHz.size());
		const bool opposing = vote.reason == Abstain::None && vote.position != current;
		const bool onTheBoard = charted.string >= 0 && charted.string < strings;
		if (!opposing || !onTheBoard)
			return 0;

		std::size_t scored = 0;
		for (int string = 0; string < strings; ++string) {
			if (string == charted.string)
				continue;

			const auto fret = SamePitchFret(board, charted, string);
			if (!fret)
				continue;

			++scored;
			const float lengthMm = PickupPositionModel::VibratingLengthMm(board.scaleLengthMm, *fret);
			if (ExplainsVote(model, extractor.AtLength(features, lengthMm), current, vote)) {
				vote.reason = Abstain::AlternateFingering;
				break;
			}
		}

		return scored;
	}
}
