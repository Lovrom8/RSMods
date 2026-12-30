#pragma once

// Cuts the capture stream into note segments for the pickup worker: finds onsets as an energy rise over the recent
// level above a -60 dBFS floor, and hands over each note once 0.5 s after its onset has arrived, with 50 ms before
// it. Each block of samples comes with the song clock at its end, so an onset gets a song time. Allocates once, in
// the constructor. Portable.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace PickupNotes {
	inline constexpr double kPreOnsetSeconds = 0.05;
	inline constexpr double kPostOnsetSeconds = 0.5;
	// Energy is measured per hop of about 5 ms.
	inline constexpr std::size_t kHopSamples = 256;
	inline constexpr float kFloorDb = -60.0f;
	// The hop's level must rise this far over the quietest of the hops just before it.
	inline constexpr float kRiseDb = 12.0f;
	inline constexpr std::size_t kLookbackHops = 10;
	inline constexpr double kRefractorySeconds = 0.1;
	inline constexpr double kHistorySeconds = 2.0;
	// The model's window: 4096 samples from 5 ms after the onset, past the pick's attack.
	inline constexpr double kWindowSkipSeconds = 0.005;
	inline constexpr std::size_t kWindowSamples = 4096;

	inline constexpr double kNoSongTime = std::numeric_limits<double>::quiet_NaN();

	struct Segment {
		// From kPreOnsetSeconds before the onset to kPostOnsetSeconds after it; valid during the callback only.
		std::span<const float> samples;
		std::size_t onsetOffset = 0;
		std::uint64_t onsetSample = 0;
		// NaN when the clock was not running.
		double onsetSongTime = kNoSongTime;
	};

	// The samples the model classifies, or an empty span when the segment is too short at this sample rate.
	inline std::span<const float> ClassifierWindow(const Segment& segment, std::uint32_t sampleRate) noexcept {
		const auto skip = static_cast<std::size_t>(kWindowSkipSeconds * sampleRate);
		const std::size_t start = segment.onsetOffset + skip;
		if (start + kWindowSamples > segment.samples.size())
			return {};

		return segment.samples.subspan(start, kWindowSamples);
	}

	class Segmenter {
	public:
		explicit Segmenter(std::uint32_t sampleRate)
			: sampleRate_(sampleRate),
			  pre_(static_cast<std::size_t>(kPreOnsetSeconds * sampleRate)),
			  post_(static_cast<std::size_t>(kPostOnsetSeconds * sampleRate)),
			  refractory_(static_cast<std::uint64_t>(kRefractorySeconds * sampleRate)),
			  history_(static_cast<std::size_t>(kHistorySeconds * sampleRate)),
			  segment_(pre_ + post_) {}

		std::uint32_t SampleRate() const noexcept { return sampleRate_; }

		// After a gap in the stream: pending notes and the level history are dropped.
		void Reset() noexcept {
			pendingCount_ = 0;
			hopEnergy_ = 0.0;
			hopFill_ = 0;
			levelCount_ = 0;
			anchorCount_ = 0;
			lastOnset_ = 0;
			hasOnset_ = false;
		}

		// samples continue the stream; songTimeAtEnd is the song clock when the last of them was captured, NaN outside a
		// song. Calls onSegment(const Segment&) for every note completed by these samples.
		template <typename OnSegment>
		void Append(std::span<const float> samples, double songTimeAtEnd, OnSegment&& onSegment) {
			RememberAnchor(total_ + samples.size(), songTimeAtEnd);
			for (const float sample : samples) {
				history_[total_ % history_.size()] = sample;
				++total_;
				hopEnergy_ += static_cast<double>(sample) * sample;
				if (++hopFill_ < kHopSamples)
					continue;

				EndHop();
				EmitCompleted(onSegment);
			}
		}

	private:
		struct Anchor {
			std::uint64_t endSample = 0;
			double songTime = kNoSongTime;
		};

		static constexpr std::size_t kMaxPending = 16;
		static constexpr std::size_t kMaxAnchors = 512;

		void RememberAnchor(std::uint64_t endSample, double songTime) noexcept {
			anchors_[anchorNext_] = { endSample, songTime };
			anchorNext_ = (anchorNext_ + 1) % kMaxAnchors;
			anchorCount_ = (std::min)(anchorCount_ + 1, kMaxAnchors);
		}

		// The clock at a sample from the first block that ended at or after it, assuming the clock ran at normal speed
		// for the few milliseconds in between.
		double SongTimeAt(std::uint64_t sample) const noexcept {
			for (std::size_t i = 0; i < anchorCount_; ++i) {
				const Anchor& anchor = anchors_[(anchorNext_ + kMaxAnchors - anchorCount_ + i) % kMaxAnchors];
				if (anchor.endSample < sample)
					continue;

				const double behind = static_cast<double>(anchor.endSample - sample) / sampleRate_;
				return anchor.songTime - behind;
			}

			return kNoSongTime;
		}

		void EndHop() noexcept {
			const float level = static_cast<float>(10.0 * std::log10(hopEnergy_ / kHopSamples + 1e-12));
			const std::uint64_t hopStart = total_ - kHopSamples;
			hopEnergy_ = 0.0;
			hopFill_ = 0;

			float quietest = level;
			for (std::size_t i = 0; i < levelCount_; ++i)
				quietest = (std::min)(quietest, levels_[i]);

			const bool audible = level >= kFloorDb;
			const bool rising = levelCount_ == kLookbackHops && level - quietest >= kRiseDb;
			const bool rested = !hasOnset_ || hopStart - lastOnset_ >= refractory_;
			if (audible && rising && rested)
				AddOnset(AttackStart(hopStart));

			levels_[levelNext_] = level;
			levelNext_ = (levelNext_ + 1) % kLookbackHops;
			levelCount_ = (std::min)(levelCount_ + 1, kLookbackHops);
		}

		// The hop only says the note began somewhere in it: the first sample at a tenth of the hop's peak.
		std::uint64_t AttackStart(std::uint64_t hopStart) const noexcept {
			float peak = 0.0f;
			for (std::uint64_t s = hopStart; s < hopStart + kHopSamples; ++s)
				peak = (std::max)(peak, std::fabs(history_[s % history_.size()]));

			for (std::uint64_t s = hopStart; s < hopStart + kHopSamples; ++s) {
				if (std::fabs(history_[s % history_.size()]) >= 0.1f * peak)
					return s;
			}

			return hopStart;
		}

		void AddOnset(std::uint64_t sample) noexcept {
			lastOnset_ = sample;
			hasOnset_ = true;
			const bool havePreOnset = sample >= pre_;
			if (!havePreOnset || pendingCount_ == kMaxPending)
				return;

			pending_[pendingCount_++] = { sample, SongTimeAt(sample) };
		}

		template <typename OnSegment>
		void EmitCompleted(OnSegment& onSegment) {
			std::size_t kept = 0;
			for (std::size_t i = 0; i < pendingCount_; ++i) {
				const Pending note = pending_[i];
				if (total_ < note.onset + post_) {
					pending_[kept++] = note;
					continue;
				}

				const std::uint64_t first = note.onset - pre_;
				for (std::size_t s = 0; s < segment_.size(); ++s)
					segment_[s] = history_[(first + s) % history_.size()];
				onSegment(Segment{ segment_, pre_, note.onset, note.songTime });
			}

			pendingCount_ = kept;
		}

		struct Pending {
			std::uint64_t onset = 0;
			double songTime = kNoSongTime;
		};

		std::uint32_t sampleRate_;
		std::size_t pre_;
		std::size_t post_;
		std::uint64_t refractory_;
		std::vector<float> history_;
		std::vector<float> segment_;
		std::uint64_t total_ = 0;

		double hopEnergy_ = 0.0;
		std::size_t hopFill_ = 0;
		std::array<float, kLookbackHops> levels_{};
		std::size_t levelNext_ = 0;
		std::size_t levelCount_ = 0;
		std::uint64_t lastOnset_ = 0;
		bool hasOnset_ = false;

		std::array<Pending, kMaxPending> pending_{};
		std::size_t pendingCount_ = 0;
		std::array<Anchor, kMaxAnchors> anchors_{};
		std::size_t anchorNext_ = 0;
		std::size_t anchorCount_ = 0;
	};
}
