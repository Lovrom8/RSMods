#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace AudioNorm {
	constexpr double kPi = 3.14159265358979323846;
	constexpr double kSilentLufs = -70.0;
	constexpr double kAbsoluteGateLufs = -50.0;
	constexpr double kRelativeGateOffsetDb = -10.0;

	// ITU-R BS.1770-4 two-stage K-weighting biquad filter (high-shelf pre-filter + RLB high-pass).
	struct Biquad {
		double b0 = 1.0;
		double b1 = 0.0;
		double b2 = 0.0;
		double a1 = 0.0;
		double a2 = 0.0;
		double z1 = 0.0;
		double z2 = 0.0;

		void ResetState() {
			z1 = 0.0;
			z2 = 0.0;
		}

		double Process(double x) {
			const double y = b0 * x + z1;
			z1 = b1 * x - a1 * y + z2;
			z2 = b2 * x - a2 * y;
			return y;
		}
	};

	inline double DbToLinear(double db) {
		return std::pow(10.0, db / 20.0);
	}

	inline double EnergyToLufs(double meanSquareSum) {
		if (meanSquareSum <= 1e-12)
			return kSilentLufs;

		return -0.691 + 10.0 * std::log10(meanSquareSum);
	}

	inline double LufsToEnergy(double lufs) {
		return std::pow(10.0, (lufs + 0.691) / 10.0);
	}

	// Transparent below -1 dBFS; smoothly saturates peaks above it so boosted quiet audio never hard-clips.
	inline double SoftLimitSample(double x) {
		constexpr double kThreshold = 0.8912509381337456;
		constexpr double kHeadroom = 1.0 - kThreshold;
		const double mag = std::abs(x);
		if (mag <= kThreshold)
			return x;

		const double excess = (mag - kThreshold) / kHeadroom;
		const double limited = kThreshold + kHeadroom * std::tanh(excess);
		return (x < 0.0) ? -limited : limited;
	}

	inline void ConfigureKWeighting(uint32_t sampleRate, Biquad& stage1L, Biquad& stage1R, Biquad& stage2L, Biquad& stage2R) {
		const double fs = static_cast<double>(sampleRate);

		// Stage 1: high-shelf pre-filter (+4 dB around 1682 Hz).
		constexpr double kF0Shelf = 1681.974450955533;
		constexpr double kGainDb = 3.999843853973347;
		constexpr double kQShelf = 0.7071752369554196;
		const double k1 = std::tan(kPi * kF0Shelf / fs);
		const double vh = std::pow(10.0, kGainDb / 20.0);
		const double vb = std::pow(vh, 0.4996667741545416);
		const double a0Shelf = 1.0 + k1 / kQShelf + k1 * k1;

		stage1L.b0 = (vh + vb * k1 / kQShelf + k1 * k1) / a0Shelf;
		stage1L.b1 = 2.0 * (k1 * k1 - vh) / a0Shelf;
		stage1L.b2 = (vh - vb * k1 / kQShelf + k1 * k1) / a0Shelf;
		stage1L.a1 = 2.0 * (k1 * k1 - 1.0) / a0Shelf;
		stage1L.a2 = (1.0 - k1 / kQShelf + k1 * k1) / a0Shelf;
		stage1L.ResetState();
		stage1R = stage1L;

		// Stage 2: RLB high-pass filter (38 Hz).
		constexpr double kF0Hp = 38.13547087602444;
		constexpr double kQHp = 0.5003270373238773;
		const double k2 = std::tan(kPi * kF0Hp / fs);
		const double a0Hp = 1.0 + k2 / kQHp + k2 * k2;

		stage2L.b0 = 1.0;
		stage2L.b1 = -2.0;
		stage2L.b2 = 1.0;
		stage2L.a1 = 2.0 * (k2 * k2 - 1.0) / a0Hp;
		stage2L.a2 = (1.0 - k2 / kQHp + k2 * k2) / a0Hp;
		stage2L.ResetState();
		stage2R = stage2L;
	}

	// Fast K-weighted momentary loudness meter (60 ms attack / 220 ms release) for smooth live UI visualization.
	class LiveMomentaryMeter {
	public:
		void Reset(uint32_t sampleRate = 48000) {
			Configure(sampleRate);
			smoothedEnergy = 0.0;
			currentLufs = static_cast<float>(kSilentLufs);
		}

		void BeginBuffer(uint32_t sampleRate) {
			if (sampleRate == 0)
				return;

			if (sampleRate != currentSampleRate) {
				Configure(sampleRate);
			}

			bufferSumSq = 0.0;
			bufferFrames = 0;
		}

		void FeedSample(double left, double right) {
			const double kL = stage2L.Process(stage1L.Process(left));
			const double kR = stage2R.Process(stage1R.Process(right));
			bufferSumSq += (kL * kL) + (kR * kR);
			++bufferFrames;
		}

		float EndBuffer(uint32_t sampleRate) {
			if (bufferFrames == 0 || sampleRate == 0)
				return currentLufs;

			const double blockEnergy = bufferSumSq / static_cast<double>(bufferFrames);
			const double dt = static_cast<double>(bufferFrames) / static_cast<double>(sampleRate);
			const double tau = (blockEnergy > smoothedEnergy) ? 0.06 : 0.22;
			const double alpha = 1.0 - std::exp(-dt / tau);
			smoothedEnergy += (blockEnergy - smoothedEnergy) * alpha;
			currentLufs = static_cast<float>(EnergyToLufs(smoothedEnergy));
			return currentLufs;
		}

		float Lufs() const { return currentLufs; }

	private:
		void Configure(uint32_t sampleRate) {
			currentSampleRate = sampleRate;
			ConfigureKWeighting(sampleRate, stage1L, stage1R, stage2L, stage2R);
		}

		uint32_t currentSampleRate = 0;
		Biquad stage1L;
		Biquad stage1R;
		Biquad stage2L;
		Biquad stage2R;
		double bufferSumSq = 0.0;
		uint32_t bufferFrames = 0;
		double smoothedEnergy = 0.0;
		float currentLufs = static_cast<float>(kSilentLufs);
	};

	// Zero-allocation rolling K-weighted meter (WindowBlocks x 100 ms) for comparing pre- and post-.bnk levels.
	template <size_t WindowBlocks>
	class RollingMeter {
	public:
		void Reset(uint32_t sampleRate = 48000) {
			Configure(sampleRate);
			blockSumSq = 0.0;
			blockFrames = 0;
			blocks.fill(0.0f);
			blockCount = 0;
			writeIndex = 0;
			totalBlocks = 0;
			windowLufs = static_cast<float>(kSilentLufs);
		}

		bool FeedFrame(double left, double right, uint32_t sampleRate) {
			if (sampleRate == 0)
				return false;

			if (sampleRate != currentSampleRate) {
				Configure(sampleRate);
			}

			const double kL = stage2L.Process(stage1L.Process(left));
			const double kR = stage2R.Process(stage1R.Process(right));
			blockSumSq += (kL * kL) + (kR * kR);
			++blockFrames;

			if (blockFrames < framesPerBlock)
				return false;

			const double meanSquare = blockSumSq / static_cast<double>(blockFrames);
			blockSumSq = 0.0;
			blockFrames = 0;

			blocks[writeIndex] = static_cast<float>(meanSquare);
			writeIndex = (writeIndex + 1) % WindowBlocks;
			if (blockCount < WindowBlocks) {
				++blockCount;
			}
			++totalBlocks;

			double sum = 0.0;
			for (size_t i = 0; i < blockCount; ++i) {
				sum += blocks[i];
			}

			windowLufs = static_cast<float>(EnergyToLufs(sum / static_cast<double>(blockCount)));
			return true;
		}

		bool Ready() const { return blockCount >= WindowBlocks; }
		uint32_t TotalBlocks() const { return totalBlocks; }
		float WindowLufs() const { return windowLufs; }

	private:
		void Configure(uint32_t sampleRate) {
			currentSampleRate = sampleRate;
			framesPerBlock = std::max<uint32_t>(1, sampleRate / 10);
			ConfigureKWeighting(sampleRate, stage1L, stage1R, stage2L, stage2R);
		}

		uint32_t currentSampleRate = 0;
		uint32_t framesPerBlock = 4800;
		Biquad stage1L;
		Biquad stage1R;
		Biquad stage2L;
		Biquad stage2R;

		double blockSumSq = 0.0;
		uint32_t blockFrames = 0;
		std::array<float, WindowBlocks> blocks{};
		size_t blockCount = 0;
		size_t writeIndex = 0;
		uint32_t totalBlocks = 0;
		float windowLufs = static_cast<float>(kSilentLufs);
	};

	using RollingOneSecMeter = RollingMeter<10>;

	// Fast 20 ms gated K-weighted meter (10.0 s full integration window, guides after 60 ms) for post-mixer preview leveling.
	class FastPreviewMeter {
	public:
		static constexpr size_t kWindowBlocks = 500; // 500 x 20 ms = 10.0 s

		void Reset(uint32_t sampleRate = 48000) {
			Configure(sampleRate);
			blockSumSq = 0.0;
			blockFrames = 0;
			blocks.fill(0.0f);
			blockCount = 0;
			writeIndex = 0;
			activeBlocks = 0;
			lufs = static_cast<float>(kSilentLufs);
		}

		bool FeedFrame(double left, double right, uint32_t sampleRate) {
			if (sampleRate == 0)
				return false;

			if (sampleRate != currentSampleRate) {
				Configure(sampleRate);
			}

			const double kL = stage2L.Process(stage1L.Process(left));
			const double kR = stage2R.Process(stage1R.Process(right));
			blockSumSq += (kL * kL) + (kR * kR);
			++blockFrames;

			if (blockFrames < framesPerBlock)
				return false;

			const double meanSquare = blockSumSq / static_cast<double>(blockFrames);
			blockSumSq = 0.0;
			blockFrames = 0;

			static const double kAbsGateEnergy = LufsToEnergy(kAbsoluteGateLufs);
			if (meanSquare <= kAbsGateEnergy)
				return false;

			blocks[writeIndex] = static_cast<float>(meanSquare);
			writeIndex = (writeIndex + 1) % kWindowBlocks;
			if (blockCount < kWindowBlocks) {
				++blockCount;
			}
			++activeBlocks;

			double sumAll = 0.0;
			for (size_t i = 0; i < blockCount; ++i) {
				sumAll += blocks[i];
			}

			const double avgAll = sumAll / static_cast<double>(blockCount);
			const double relThreshold = avgAll * std::pow(10.0, kRelativeGateOffsetDb / 10.0);

			double gatedSum = 0.0;
			size_t gatedCount = 0;
			for (size_t i = 0; i < blockCount; ++i) {
				if (blocks[i] > relThreshold) {
					gatedSum += blocks[i];
					++gatedCount;
				}
			}

			const double finalEnergy = (gatedCount > 0) ? (gatedSum / static_cast<double>(gatedCount)) : avgAll;
			lufs = static_cast<float>(EnergyToLufs(finalEnergy));
			return true;
		}

		bool Ready() const { return activeBlocks >= 3; }
		uint32_t ActiveBlocks() const { return activeBlocks; }
		float Lufs() const { return lufs; }

	private:
		void Configure(uint32_t sampleRate) {
			currentSampleRate = sampleRate;
			framesPerBlock = std::max<uint32_t>(1, sampleRate / 50);
			ConfigureKWeighting(sampleRate, stage1L, stage1R, stage2L, stage2R);
		}

		uint32_t currentSampleRate = 0;
		uint32_t framesPerBlock = 960;
		Biquad stage1L;
		Biquad stage1R;
		Biquad stage2L;
		Biquad stage2R;

		double blockSumSq = 0.0;
		uint32_t blockFrames = 0;
		std::array<float, kWindowBlocks> blocks{};
		size_t blockCount = 0;
		size_t writeIndex = 0;
		uint32_t activeBlocks = 0;
		float lufs = static_cast<float>(kSilentLufs);
	};

	// Zero-allocation 100-slice whole-song BS.1770-4 + climax-safe loudness meter safe for Wwise's render thread.
	// Each slice represents 1% of the song's timeline so looping in Riff Repeater never skews confidence or loudness.
	class LoudnessMeter {
	public:
		static constexpr size_t kSliceCount = 100;
		static constexpr size_t kShortTermBlocks = 30; // 3 seconds rolling window
		static constexpr uint32_t kMaxBlocksPerSlice = 2000;

		void Reset(uint32_t sampleRate = 48000) {
			ConfigureFilters(sampleRate);
			blockSumSq = 0.0;
			blockFrames = 0;
			activeBlockCount = 0;
			visitedSliceCount = 0;
			sliceEnergySum.fill(0.0);
			sliceEnergyCount.fill(0);
			sliceDecodedFrames.fill(0);
			sliceVisited.fill(false);
			shortTermCount = 0;
			shortTermWrite = 0;
			anchoredLufs = static_cast<float>(kSilentLufs);
			integratedLufs = static_cast<float>(kSilentLufs);
			climaxLufs = static_cast<float>(kSilentLufs);
			shortTermLufs = static_cast<float>(kSilentLufs);
		}

		// Returns true whenever a new 100 ms block or newly visited timeline slice updates telemetry.
		bool FeedStereoInt16(const int16_t* samples, uint32_t frameCount, uint32_t sampleRate,
			uint32_t positionStart, uint32_t totalFrames) {
			if (sampleRate == 0 || samples == nullptr || frameCount == 0)
				return false;

			if (sampleRate != currentSampleRate) {
				ConfigureFilters(sampleRate);
			}

			const bool hasValidTimeline = (totalFrames >= sampleRate * 10)
			&& (totalFrames <= sampleRate * 1800)
			&& (positionStart <= totalFrames);

			bool updated = false;

			// Track unique timeline coverage even through quiet/silent lead-in and outro sections.
			if (hasValidTimeline) {
				const uint64_t midPos = std::min<uint64_t>(totalFrames, static_cast<uint64_t>(positionStart) + (frameCount / 2));
				const size_t covSlice = std::min<size_t>(kSliceCount - 1,
					static_cast<size_t>((midPos * kSliceCount) / totalFrames));
				const uint32_t minFramesToMark = std::max<uint32_t>(1,
					std::min<uint32_t>(sampleRate / 5, totalFrames / 250));

				if (!sliceVisited[covSlice]) {
					sliceDecodedFrames[covSlice] += frameCount;
					if (sliceDecodedFrames[covSlice] >= minFramesToMark) {
						sliceVisited[covSlice] = true;
						++visitedSliceCount;
						updated = true;
					}
				}
			}

			constexpr double kInvInt16 = 1.0 / 32768.0;
			for (uint32_t i = 0; i < frameCount; ++i) {
				const double left = static_cast<double>(samples[i * 2]) * kInvInt16;
				const double right = static_cast<double>(samples[i * 2 + 1]) * kInvInt16;

				const double kLeft = stage2L.Process(stage1L.Process(left));
				const double kRight = stage2R.Process(stage1R.Process(right));
				blockSumSq += (kLeft * kLeft) + (kRight * kRight);
				++blockFrames;

				if (blockFrames >= framesPerBlock) {
					const double meanSquare = blockSumSq / static_cast<double>(blockFrames);
					blockSumSq = 0.0;
					blockFrames = 0;

					size_t blockSlice = 0;
					if (hasValidTimeline) {
						const uint64_t curPos = std::min<uint64_t>(totalFrames, static_cast<uint64_t>(positionStart) + i);
						blockSlice = std::min<size_t>(kSliceCount - 1,
							static_cast<size_t>((curPos * kSliceCount) / totalFrames));
					}
					else {
						// Fallback when totalFrames is unavailable: advance 1% every 0.6 s of active music (60 s total).
						blockSlice = std::min<size_t>(kSliceCount - 1, activeBlockCount / 6);
						if (!sliceVisited[blockSlice]) {
							sliceVisited[blockSlice] = true;
							++visitedSliceCount;
							updated = true;
						}
					}

					if (CommitBlock(meanSquare, blockSlice)) {
						updated = true;
					}
				}
			}

			return updated;
		}

		uint32_t GatedBlockCount() const { return activeBlockCount; }
		uint32_t VisitedSliceCount() const { return visitedSliceCount; }
		float AnchoredLufs() const { return anchoredLufs; }
		float IntegratedLufs() const { return integratedLufs; }
		float ClimaxLufs() const { return climaxLufs; }
		float ShortTermLufs() const { return shortTermLufs; }

	private:
		void ConfigureFilters(uint32_t sampleRate) {
			currentSampleRate = sampleRate;
			framesPerBlock = std::max<uint32_t>(1, sampleRate / 10);
			ConfigureKWeighting(sampleRate, stage1L, stage1R, stage2L, stage2R);
		}

		bool CommitBlock(double meanSquare, size_t slice) {
			static const double kAbsGateEnergy = LufsToEnergy(kAbsoluteGateLufs);
			if (meanSquare <= kAbsGateEnergy)
				return false;

			++activeBlockCount;

			shortTermEnergies[shortTermWrite] = static_cast<float>(meanSquare);
			shortTermWrite = (shortTermWrite + 1) % kShortTermBlocks;
			if (shortTermCount < kShortTermBlocks) {
				++shortTermCount;
			}

			double shortSum = 0.0;
			for (size_t i = 0; i < shortTermCount; ++i) {
				shortSum += shortTermEnergies[i];
			}
			shortTermLufs = static_cast<float>(EnergyToLufs(shortSum / static_cast<double>(shortTermCount)));

			// Each timeline slice keeps its own average so replaying one section in Riff Repeater never distorts weights.
			if (sliceEnergyCount[slice] < kMaxBlocksPerSlice) {
				sliceEnergySum[slice] += meanSquare;
				++sliceEnergyCount[slice];
			}

			RecomputeLoudness();
			return true;
		}

		void RecomputeLoudness() {
			std::array<float, kSliceCount> sliceMeans{};
			size_t activeSlices = 0;
			double sumAll = 0.0;

			for (size_t s = 0; s < kSliceCount; ++s) {
				if (sliceEnergyCount[s] == 0)
					continue;

				const double mean = sliceEnergySum[s] / static_cast<double>(sliceEnergyCount[s]);
				sliceMeans[activeSlices++] = static_cast<float>(mean);
				sumAll += mean;
			}

			if (activeSlices == 0)
				return;

			const double avgAll = sumAll / static_cast<double>(activeSlices);
			const double relThreshold = avgAll * std::pow(10.0, kRelativeGateOffsetDb / 10.0);

			double gatedSum = 0.0;
			size_t gatedCount = 0;
			for (size_t i = 0; i < activeSlices; ++i) {
				if (sliceMeans[i] > relThreshold) {
					gatedSum += sliceMeans[i];
					++gatedCount;
				}
			}

			const double finalEnergy = (gatedCount > 0) ? (gatedSum / static_cast<double>(gatedCount)) : avgAll;
			const double integrated = EnergyToLufs(finalEnergy);
			integratedLufs = static_cast<float>(integrated);

			// Climax-safe anchor: 92nd-percentile slice minus 2.0 dB.
			// Leaves normal rock/metal songs on pure BS.1770-4, while keeping quiet-intro / loud-finale epics ear-safe.
			double anchored = integrated;
			double p92 = integrated;
			if (activeSlices >= 6) {
				std::sort(sliceMeans.begin(), sliceMeans.begin() + static_cast<std::ptrdiff_t>(activeSlices));
				const size_t p92Idx = std::min(activeSlices - 1, (activeSlices * 92) / 100);
				p92 = EnergyToLufs(static_cast<double>(sliceMeans[p92Idx]));
				anchored = std::max(integrated, p92 - 2.0);
			}

			climaxLufs = static_cast<float>(p92);
			anchoredLufs = static_cast<float>(anchored);
		}

		uint32_t currentSampleRate = 0;
		uint32_t framesPerBlock = 4800;
		Biquad stage1L;
		Biquad stage1R;
		Biquad stage2L;
		Biquad stage2R;

		double blockSumSq = 0.0;
		uint32_t blockFrames = 0;
		uint32_t activeBlockCount = 0;
		uint32_t visitedSliceCount = 0;

		std::array<double, kSliceCount> sliceEnergySum{};
		std::array<uint32_t, kSliceCount> sliceEnergyCount{};
		std::array<uint32_t, kSliceCount> sliceDecodedFrames{};
		std::array<bool, kSliceCount> sliceVisited{};

		std::array<float, kShortTermBlocks> shortTermEnergies{};
		size_t shortTermCount = 0;
		size_t shortTermWrite = 0;

		float anchoredLufs = static_cast<float>(kSilentLufs);
		float integratedLufs = static_cast<float>(kSilentLufs);
		float climaxLufs = static_cast<float>(kSilentLufs);
		float shortTermLufs = static_cast<float>(kSilentLufs);
	};
}
