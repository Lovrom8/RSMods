#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

// Loudness meters after ITU-R BS.1770-4: K-weighted energy averaged over blocks, with quiet blocks left out. They run
// on audio threads, so none of them allocates.
namespace AudioNorm {
	inline constexpr double kPi = 3.14159265358979323846;
	inline constexpr float kSilentLufs = -70.0f;

	inline double DbToLinear(double db) {
		return std::pow(10.0, db / 20.0);
	}

	inline double LinearToDb(double linear) {
		return linear > 1e-6 ? 20.0 * std::log10(linear) : -120.0;
	}

	inline float EnergyToLufs(double energy) {
		return energy > 1e-12 ? static_cast<float>(-0.691 + 10.0 * std::log10(energy)) : kSilentLufs;
	}

	inline double LufsToEnergy(double lufs) {
		return std::pow(10.0, (lufs + 0.691) / 10.0);
	}

	// Blocks quieter than -50 LUFS count as silence. Not a local static, whose first use takes a lock.
	inline const double kSilentEnergy = LufsToEnergy(-50.0);

	inline bool IsSilent(double energy) {
		return energy <= kSilentEnergy;
	}

	class Biquad {
	public:
		Biquad() = default;
		Biquad(double b0, double b1, double b2, double a1, double a2)
			: b0_(b0), b1_(b1), b2_(b2), a1_(a1), a2_(a2) {}

		double Process(double x) {
			const double y = b0_ * x + z1_;
			z1_ = b1_ * x - a1_ * y + z2_;
			z2_ = b2_ * x - a2_ * y;
			return y;
		}

		// Silence decays into denormals, which are many times slower to compute.
		void DropTinyState() {
			if (std::abs(z1_) < 1e-30)
				z1_ = 0.0;
			if (std::abs(z2_) < 1e-30)
				z2_ = 0.0;
		}

	private:
		double b0_ = 1.0;
		double b1_ = 0.0;
		double b2_ = 0.0;
		double a1_ = 0.0;
		double a2_ = 0.0;
		double z1_ = 0.0;
		double z2_ = 0.0;
	};

	// The high shelf of BS.1770-4, computed for any sample rate.
	inline Biquad HeadShelf(double sampleRate) {
		constexpr double frequency = 1681.974450955533;
		constexpr double gainDb = 3.999843853973347;
		constexpr double q = 0.7071752369554196;
		const double k = std::tan(kPi * frequency / sampleRate);
		const double vh = DbToLinear(gainDb);
		const double vb = std::pow(vh, 0.4996667741545416);
		const double a0 = 1.0 + k / q + k * k;

		return Biquad((vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
			2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0);
	}

	// Its low-frequency roll-off.
	inline Biquad LowCut(double sampleRate) {
		constexpr double frequency = 38.13547087602444;
		constexpr double q = 0.5003270373238773;
		const double k = std::tan(kPi * frequency / sampleRate);
		const double a0 = 1.0 + k / q + k * k;

		return Biquad(1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0);
	}

	// Averages a stereo signal's K-weighted energy over blocks of a fixed length.
	class EnergyBlocks {
	public:
		explicit EnergyBlocks(std::uint32_t blocksPerSecond)
			: blocksPerSecond_(blocksPerSecond) {}

		void Reset() {
			sampleRate_ = 0;
		}

		// Calls onBlock(energy, frame) at the frame each block ends on.
		template <typename OnBlock>
		void Feed(const float* left, const float* right, std::uint32_t frames, std::uint32_t sampleRate, OnBlock&& onBlock) {
			if (sampleRate != sampleRate_)
				Configure(sampleRate);

			for (std::uint32_t frame = 0; frame < frames; ++frame) {
				const double weightedLeft = lowCut_[0].Process(shelf_[0].Process(left[frame]));
				const double weightedRight = lowCut_[1].Process(shelf_[1].Process(right[frame]));
				sum_ += weightedLeft * weightedLeft + weightedRight * weightedRight;

				if (++count_ == framesPerBlock_) {
					onBlock(sum_ / count_, frame);
					sum_ = 0.0;
					count_ = 0;
				}
			}

			for (std::size_t channel = 0; channel < 2; ++channel) {
				shelf_[channel].DropTinyState();
				lowCut_[channel].DropTinyState();
			}
		}

	private:
		void Configure(std::uint32_t sampleRate) {
			sampleRate_ = sampleRate;
			framesPerBlock_ = std::max<std::uint32_t>(1, sampleRate / blocksPerSecond_);
			shelf_.fill(HeadShelf(sampleRate));
			lowCut_.fill(LowCut(sampleRate));
			sum_ = 0.0;
			count_ = 0;
		}

		std::uint32_t blocksPerSecond_;
		std::uint32_t sampleRate_ = 0;
		std::uint32_t framesPerBlock_ = 1;
		std::array<Biquad, 2> shelf_;
		std::array<Biquad, 2> lowCut_;
		double sum_ = 0.0;
		std::uint32_t count_ = 0;
	};

	// The mean of `energies` without those more than 10 dB below their average, as BS.1770-4 gates them.
	inline double GatedMean(std::span<const float> energies) {
		double sum = 0.0;
		for (float energy : energies)
			sum += energy;

		const double average = energies.empty() ? 0.0 : sum / static_cast<double>(energies.size());
		const double gate = average / 10.0;
		double loudSum = 0.0;
		std::size_t loud = 0;
		for (float energy : energies) {
			if (energy > gate) {
				loudSum += energy;
				++loud;
			}
		}

		return loud > 0 ? loudSum / static_cast<double>(loud) : average;
	}

	// The last second, for comparing the same music at two points of the game's audio.
	class SecondMeter {
	public:
		void Reset() {
			*this = SecondMeter();
		}

		// True when the reading changed.
		bool Feed(const float* left, const float* right, std::uint32_t frames, std::uint32_t sampleRate) {
			const std::uint32_t before = blocks_;
			energy_.Feed(left, right, frames, sampleRate, [this](double energy, std::uint32_t) {
				window_[blocks_ % window_.size()] = energy;
				++blocks_;
			});

			return blocks_ != before;
		}

		[[nodiscard]] bool Ready() const { return blocks_ >= window_.size(); }
		[[nodiscard]] std::uint32_t Blocks() const { return blocks_; }

		[[nodiscard]] float Lufs() const {
			double sum = 0.0;
			for (double energy : window_)
				sum += energy;

			return EnergyToLufs(sum / static_cast<double>(window_.size()));
		}

	private:
		EnergyBlocks energy_{ 10 };
		std::array<double, 10> window_{};
		std::uint32_t blocks_ = 0;
	};

	// Rises quickly and falls slowly, for a level on screen.
	class LiveMeter {
	public:
		float Feed(const float* left, const float* right, std::uint32_t frames, std::uint32_t sampleRate) {
			energy_.Feed(left, right, frames, sampleRate, [this](double energy, std::uint32_t) {
				const double seconds = energy > smoothed_ ? 0.06 : 0.22;
				smoothed_ += (energy - smoothed_) * (1.0 - std::exp(-kBlockSeconds / seconds));
			});

			return EnergyToLufs(smoothed_);
		}

	private:
		static constexpr double kBlockSeconds = 0.01;

		EnergyBlocks energy_{ 100 };
		double smoothed_ = 0.0;
	};

	// The loudness of the last ten seconds heard, ready after 60 ms.
	class PreviewMeter {
	public:
		static constexpr std::uint32_t kBlocksPerSecond = 50;
		static constexpr std::uint32_t kMaxBlocks = 10 * kBlocksPerSecond;

		void Reset() {
			*this = PreviewMeter();
		}

		void Feed(const float* left, const float* right, std::uint32_t frames, std::uint32_t sampleRate) {
			energy_.Feed(left, right, frames, sampleRate, [this](double energy, std::uint32_t) {
				if (IsSilent(energy))
					return;

				blocks_[count_ % kMaxBlocks] = static_cast<float>(energy);
				++count_;
			});
		}

		[[nodiscard]] bool Ready() const { return count_ >= 3; }

		// How many blocks that weren't silent it has heard.
		[[nodiscard]] std::uint32_t Blocks() const { return count_; }

		[[nodiscard]] float Lufs() const {
			return EnergyToLufs(GatedMean(std::span(blocks_).first(std::min(count_, kMaxBlocks))));
		}

	private:
		EnergyBlocks energy_{ kBlocksPerSecond };
		std::array<float, kMaxBlocks> blocks_{};
		std::uint32_t count_ = 0;
	};

	// A whole song's loudness. It averages each hundredth of the song's timeline on its own, so repeating a section in
	// Riff Repeater changes neither the result nor how much of the song counts as heard.
	class SongMeter {
	public:
		static constexpr std::size_t kSlices = 100;

		void Reset() {
			*this = SongMeter();
		}

		// `position` is the first frame's place in a song `length` frames long.
		void Feed(const float* left, const float* right, std::uint32_t frames, std::uint32_t sampleRate,
			std::uint32_t position, std::uint32_t length) {
			MarkHeard(position + frames / 2, frames, sampleRate, length);

			energy_.Feed(left, right, frames, sampleRate, [&](double energy, std::uint32_t frame) {
				if (IsSilent(energy))
					return;

				++activeBlocks_;
				Slice& slice = slices_[SliceAt(position + frame, length)];
				slice.energy += energy;
				++slice.blocks;
				Integrate();
			});
		}

		// How many 100 ms blocks that weren't silent it has heard.
		[[nodiscard]] std::uint32_t ActiveBlocks() const { return activeBlocks_; }

		// How much of the song it has heard, silent parts included.
		[[nodiscard]] std::uint32_t HeardPercent() const { return heardSlices_; }

		[[nodiscard]] float IntegratedLufs() const { return integratedLufs_; }

		// The level its loudest parts reach.
		[[nodiscard]] float LoudPartsLufs() const { return loudPartsLufs_; }

		// The loudness to normalize by. Ordinarily the integrated one; a song with a quiet start and a loud end goes by
		// its loud parts instead, which would otherwise come out far too loud.
		[[nodiscard]] float Lufs() const { return std::max(integratedLufs_, loudPartsLufs_ - 2.0f); }

	private:
		struct Slice {
			double energy = 0.0;
			std::uint32_t blocks = 0;
			std::uint32_t framesHeard = 0;
			bool heard = false;
		};

		static std::size_t SliceAt(std::uint64_t position, std::uint32_t length) {
			return std::min<std::size_t>(kSlices - 1, static_cast<std::size_t>(position * kSlices / length));
		}

		// A slice counts as heard after a fifth of a second of it, or less in a short song.
		void MarkHeard(std::uint32_t position, std::uint32_t frames, std::uint32_t sampleRate, std::uint32_t length) {
			Slice& slice = slices_[SliceAt(position, length)];
			slice.framesHeard += frames;
			if (slice.heard || slice.framesHeard < std::min(sampleRate / 5, length / 250))
				return;

			slice.heard = true;
			++heardSlices_;
		}

		void Integrate() {
			std::array<float, kSlices> energies{};
			std::size_t count = 0;
			for (const Slice& slice : slices_) {
				if (slice.blocks > 0)
					energies[count++] = static_cast<float>(slice.energy / slice.blocks);
			}

			integratedLufs_ = EnergyToLufs(GatedMean(std::span(energies).first(count)));
			loudPartsLufs_ = integratedLufs_;
			if (count < 6)
				return;

			std::sort(energies.begin(), energies.begin() + static_cast<std::ptrdiff_t>(count));
			loudPartsLufs_ = EnergyToLufs(energies[count * 92 / 100]);
		}

		EnergyBlocks energy_{ 10 };
		std::array<Slice, kSlices> slices_{};
		std::uint32_t activeBlocks_ = 0;
		std::uint32_t heardSlices_ = 0;
		float integratedLufs_ = kSilentLufs;
		float loudPartsLufs_ = kSilentLufs;
	};
}
