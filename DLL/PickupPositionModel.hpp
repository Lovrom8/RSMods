#pragma once

// Pickup position from one note: the pickup's comb in millimetres from the bridge, read from the harmonic
// amplitudes at the note's vibrating length, classified by a shrunk-covariance LDA fitted per instrument.
// Portable: no Windows headers, no SIMD. Fitting allocates; extraction allocates only when a window grows.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace PickupPositionModel {
	// Bump when the feature layout or extraction changes; saved rows of another version load as untrained.
	inline constexpr int kFeatureVersion = 1;
	inline constexpr std::size_t kHarmonics = 30;
	inline constexpr std::size_t kCurvePoints = 37;
	inline constexpr float kCurveFirstMm = 20.0f;
	inline constexpr float kCurveStepMm = 5.0f;
	inline constexpr std::size_t kShapeHarmonics = 12;
	inline constexpr std::size_t kFeatures = kCurvePoints + kShapeHarmonics;
	inline constexpr std::size_t kMaxPositions = 5;

	// The peak search follows each harmonic within 2% of where the previous ones put it.
	inline constexpr double kHarmonicTolerance = 0.02;
	inline constexpr std::size_t kPadFactor = 4;
	inline constexpr double kRangeDb = 60.0;
	inline constexpr std::size_t kMinimumHarmonics = 6;

	inline constexpr float kMaximumCentsOff = 50.0f;
	// Share of the spectrum's power inside the harmonic peaks; noise and chords fall below it.
	inline constexpr float kMinimumHarmonicity = 0.7f;
	inline constexpr float kClipLevel = 0.99f;
	inline constexpr int kClippedSamples = 3;

	inline constexpr double kShrinkage = 0.3;
	inline constexpr std::size_t kMinimumRowsPerPosition = 8;
	inline constexpr std::size_t kValidationFolds = 5;
	inline constexpr double kOutOfSetPercentile = 0.95;
	inline constexpr float kMinimumPosterior = 0.6f;

	inline constexpr float kEvidenceLeak = 0.8f;
	inline constexpr float kMinimumMargin = 6.0f;
	inline constexpr float kMaximumMargin = 8.0f;
	inline constexpr std::size_t kAgreeingNotes = 3;

	using FeatureVector = std::array<float, kFeatures>;

	enum class Abstain : std::uint8_t {
		None,
		Chord,
		Clipped,
		NonPeriodic,
		OffPitch,
		TooFewHarmonics,
		Untrained,
		OutOfSet,
		LowConfidence,
		// Another legal fingering of the same pitch fits the current position: the chart's string may be wrong.
		AlternateFingering,
	};

	// One note: the window starts just after the onset; string and fret come from the chart or the prompt.
	struct NoteInput {
		std::span<const float> samples;
		float sampleRate = 48000.0f;
		float expectedF0 = 0.0f;
		float vibratingLengthMm = 0.0f;
		// The chart marks a chord, a mute, a harmonic or a slide.
		bool chord = false;
	};

	struct NoteFeatures {
		Abstain reason = Abstain::None;
		float measuredF0 = 0.0f;
		float centsOff = 0.0f;
		float harmonicity = 0.0f;
		FeatureVector values{};
	};

	inline float VibratingLengthMm(float scaleLengthMm, int fret) noexcept {
		return scaleLengthMm * std::exp2(-static_cast<float>(fret) / 12.0f);
	}

	inline float CurvePointMm(std::size_t point) noexcept {
		return kCurveFirstMm + kCurveStepMm * static_cast<float>(point);
	}

	inline void Fft(std::span<std::complex<double>> data) noexcept {
		const std::size_t n = data.size();
		for (std::size_t i = 1, j = 0; i < n; ++i) {
			std::size_t bit = n >> 1;
			for (; j & bit; bit >>= 1)
				j ^= bit;
			j ^= bit;
			if (i < j)
				std::swap(data[i], data[j]);
		}

		constexpr double kTwoPi = 6.283185307179586;
		for (std::size_t length = 2; length <= n; length <<= 1) {
			const double angle = -kTwoPi / static_cast<double>(length);
			const std::complex<double> step(std::cos(angle), std::sin(angle));
			const std::size_t half = length / 2;
			for (std::size_t start = 0; start < n; start += length) {
				std::complex<double> twiddle(1.0, 0.0);
				for (std::size_t k = 0; k < half; ++k) {
					const std::complex<double> even = data[start + k];
					const std::complex<double> odd = data[start + k + half] * twiddle;
					data[start + k] = even + odd;
					data[start + k + half] = even - odd;
					twiddle *= step;
				}
			}
		}
	}

	inline bool IsClipped(std::span<const float> samples) noexcept {
		int clipped = 0;
		for (const float sample : samples) {
			if (std::fabs(sample) >= kClipLevel)
				++clipped;
		}

		return clipped >= kClippedSamples;
	}

	// Harmonic levels in dB, NaN past the last harmonic below 0.45 of the sample rate.
	using HarmonicLevels = std::array<double, kHarmonics>;

	// Mean-referenced harmonic shape: H1..H12 in dB around their mean, floored 60 dB below the strongest.
	inline void ShapeFeatures(const HarmonicLevels& levels, std::span<float, kShapeHarmonics> out) noexcept {
		double strongest = -std::numeric_limits<double>::infinity();
		for (std::size_t k = 0; k < kShapeHarmonics; ++k) {
			if (!std::isnan(levels[k]))
				strongest = (std::max)(strongest, levels[k]);
		}

		std::array<double, kShapeHarmonics> shape{};
		double sum = 0.0;
		for (std::size_t k = 0; k < kShapeHarmonics; ++k) {
			const double level = std::isnan(levels[k]) ? strongest - kRangeDb : levels[k];
			shape[k] = (std::max)(level, strongest - kRangeDb);
			sum += shape[k];
		}

		const double mean = sum / static_cast<double>(kShapeHarmonics);
		for (std::size_t k = 0; k < kShapeHarmonics; ++k)
			out[k] = static_cast<float>((shape[k] - mean) / 10.0);
	}

	// Log-correlation of the flattened harmonic spectrum with the comb a pickup at each distance would leave.
	// Past the fretted end there is no string, so those points read 0. False with fewer than 6 harmonics.
	inline bool CurveFeatures(const HarmonicLevels& levels, double lengthMm, std::span<float, kCurvePoints> out) noexcept {
		std::size_t count = 0;
		while (count < kHarmonics && !std::isnan(levels[count]))
			++count;
		if (count < kMinimumHarmonics || lengthMm <= 0.0)
			return false;

		constexpr double kLn10 = 2.302585092994046;
		std::array<double, kHarmonics> logPower{};
		double strongest = -std::numeric_limits<double>::infinity();
		for (std::size_t k = 0; k < count; ++k) {
			logPower[k] = levels[k] / 10.0 * kLn10;
			strongest = (std::max)(strongest, logPower[k]);
		}

		double meanX = 0.0;
		double meanY = 0.0;
		for (std::size_t k = 0; k < count; ++k) {
			logPower[k] = (std::max)(logPower[k], strongest - kRangeDb / 10.0 * kLn10);
			meanX += std::log(static_cast<double>(k + 1));
			meanY += logPower[k];
		}
		meanX /= static_cast<double>(count);
		meanY /= static_cast<double>(count);

		double covariance = 0.0;
		double variance = 0.0;
		for (std::size_t k = 0; k < count; ++k) {
			const double dx = std::log(static_cast<double>(k + 1)) - meanX;
			covariance += dx * (logPower[k] - meanY);
			variance += dx * dx;
		}
		const double slope = covariance / variance;
		for (std::size_t k = 0; k < count; ++k)
			logPower[k] -= meanY + slope * (std::log(static_cast<double>(k + 1)) - meanX);

		constexpr double kTwoPi = 6.283185307179586;
		for (std::size_t point = 0; point < kCurvePoints; ++point) {
			const double positionMm = CurvePointMm(point);
			double sum = 0.0;
			for (std::size_t k = 0; positionMm < lengthMm && k < count; ++k)
				sum += std::cos(kTwoPi * positionMm / lengthMm * static_cast<double>(k + 1)) * logPower[k];
			out[point] = static_cast<float>(sum / static_cast<double>(count));
		}

		return true;
	}

	// Reuses its buffers across notes, so only a longer window than any before allocates.
	class Extractor {
	public:
		NoteFeatures Extract(const NoteInput& note) {
			NoteFeatures features{};
			if (note.chord)
				return Abstained(features, Abstain::Chord);
			if (IsClipped(note.samples))
				return Abstained(features, Abstain::Clipped);
			if (note.samples.size() < 64 || note.expectedF0 <= 0.0f || note.sampleRate <= 0.0f)
				return Abstained(features, Abstain::NonPeriodic);

			ComputeSpectrum(note.samples);
			features.measuredF0 = static_cast<float>(MeasureF0(note.expectedF0, note.sampleRate));
			features.centsOff = 1200.0f * std::log2(features.measuredF0 / note.expectedF0);

			// As the reference does: trust the measured pitch only within a semitone of the chart's.
			const bool nearChart = std::fabs(features.centsOff) < 100.0f;
			const double f0 = nearChart ? features.measuredF0 : note.expectedF0;
			features.harmonicity = static_cast<float>(TrackHarmonics(f0, note.sampleRate, levels_));

			if (features.harmonicity < kMinimumHarmonicity)
				return Abstained(features, Abstain::NonPeriodic);
			if (std::fabs(features.centsOff) > kMaximumCentsOff)
				return Abstained(features, Abstain::OffPitch);

			auto values = std::span<float, kFeatures>(features.values);
			if (!CurveFeatures(levels_, note.vibratingLengthMm, values.first<kCurvePoints>()))
				return Abstained(features, Abstain::TooFewHarmonics);

			ShapeFeatures(levels_, values.last<kShapeHarmonics>());
			return features;
		}

		// The last extracted note's features as if it had been fretted at another vibrating length: the same
		// harmonic levels, only the mm curve recomputed. No FFT; valid until the next Extract.
		NoteFeatures AtLength(const NoteFeatures& features, float lengthMm) const noexcept {
			NoteFeatures moved = features;
			auto curve = std::span<float, kFeatures>(moved.values).first<kCurvePoints>();
			if (!CurveFeatures(levels_, lengthMm, curve))
				moved.reason = Abstain::TooFewHarmonics;
			return moved;
		}

	private:
		static NoteFeatures Abstained(NoteFeatures& features, Abstain reason) noexcept {
			features.reason = reason;
			return features;
		}

		void ComputeSpectrum(std::span<const float> samples) {
			const std::size_t n = samples.size();
			std::size_t size = 1;
			while (size < n * kPadFactor)
				size <<= 1;
			spectrum_.assign(size, std::complex<double>(0.0, 0.0));
			power_.resize(size / 2 + 1);

			double mean = 0.0;
			for (const float sample : samples)
				mean += sample;
			mean /= static_cast<double>(n);

			constexpr double kTwoPi = 6.283185307179586;
			for (std::size_t i = 0; i < n; ++i) {
				const double hann = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(n - 1));
				spectrum_[i] = std::complex<double>((samples[i] - mean) * hann, 0.0);
			}

			Fft(spectrum_);
			for (std::size_t bin = 0; bin < power_.size(); ++bin)
				power_[bin] = std::norm(spectrum_[bin]);
		}

		double BinWidth(float sampleRate) const noexcept {
			return static_cast<double>(sampleRate) / static_cast<double>(spectrum_.size());
		}

		// First strongest bin in [low, high) Hz, clamped to the spectrum.
		std::size_t PeakBin(double lowHz, double highHz, double binWidth) const noexcept {
			const auto last = power_.size() - 1;
			const auto first = (std::min)(static_cast<std::size_t>((std::max)(0.0, std::floor(lowHz / binWidth))), last);
			const auto end = (std::min)(static_cast<std::size_t>(std::ceil(highHz / binWidth)) + 1, last + 1);
			std::size_t best = first;
			for (std::size_t bin = first; bin < end; ++bin) {
				if (power_[bin] > power_[best])
					best = bin;
			}

			return best;
		}

		// Power-weighted pitch from harmonics 1-3, each searched within a semitone of the chart's.
		double MeasureF0(float expectedF0, float sampleRate) const noexcept {
			const double binWidth = BinWidth(sampleRate);
			const double semitone = std::exp2(1.0 / 12.0);
			double weighted = 0.0;
			double weights = 0.0;
			for (int k = 1; k <= 3; ++k) {
				const double centre = static_cast<double>(expectedF0) * k;
				if (centre * semitone >= 0.45 * sampleRate)
					break;

				const std::size_t bin = PeakBin(centre / semitone, centre * semitone, binWidth);
				weighted += power_[bin] * InterpolatedBin(bin) * binWidth / k;
				weights += power_[bin];
			}

			return weights > 0.0 ? weighted / weights : static_cast<double>(expectedF0);
		}

		double InterpolatedBin(std::size_t bin) const noexcept {
			if (bin == 0 || bin + 1 >= power_.size())
				return static_cast<double>(bin);

			const double left = std::log(power_[bin - 1] + 1e-30);
			const double centre = std::log(power_[bin] + 1e-30);
			const double right = std::log(power_[bin + 1] + 1e-30);
			const double curvature = left - 2.0 * centre + right;
			const double offset = curvature < 0.0 ? 0.5 * (left - right) / curvature : 0.0;
			return static_cast<double>(bin) + (std::clamp)(offset, -0.5, 0.5);
		}

		// Fills levels following inharmonic drift and returns the share of power inside the found peaks.
		double TrackHarmonics(double f0, float sampleRate, HarmonicLevels& levels) const noexcept {
			levels.fill(std::numeric_limits<double>::quiet_NaN());
			const double binWidth = BinWidth(sampleRate);
			const std::size_t lobe = 2 * kPadFactor;
			const std::size_t lastBin = static_cast<std::size_t>(0.45 * sampleRate / binWidth);
			std::size_t coveredUpTo = 0;
			double harmonicPower = 0.0;
			double unit = f0;
			for (std::size_t k = 1; k <= kHarmonics; ++k) {
				const double centre = static_cast<double>(k) * unit;
				if (centre * (1.0 + kHarmonicTolerance) >= 0.45 * sampleRate)
					break;

				const std::size_t bin = PeakBin(centre * (1.0 - kHarmonicTolerance), centre * (1.0 + kHarmonicTolerance), binWidth);
				levels[k - 1] = 10.0 * std::log10(power_[bin] + 1e-12);
				if (k >= 2)
					unit = 0.5 * unit + 0.5 * (static_cast<double>(bin) * binWidth / static_cast<double>(k));

				const std::size_t from = (std::max)(coveredUpTo, bin > lobe ? bin - lobe : 0);
				const std::size_t to = (std::min)(bin + lobe + 1, lastBin);
				for (std::size_t i = from; i < to; ++i)
					harmonicPower += power_[i];
				coveredUpTo = (std::max)(coveredUpTo, to);
			}

			double total = 0.0;
			for (std::size_t i = 1; i < lastBin && i < power_.size(); ++i)
				total += power_[i];

			return total > 0.0 ? harmonicPower / total : 0.0;
		}

		std::vector<std::complex<double>> spectrum_;
		std::vector<double> power_;
		HarmonicLevels levels_{};
	};

	// A labelled training row: features of a confirmed note on a physically confirmed position. Rows collected
	// from songs carry a lower weight than prompted ones.
	struct Row {
		FeatureVector values{};
		std::uint8_t position = 0;
		float weight = 1.0f;
	};

	struct Model {
		bool trained = false;
		std::size_t classes = 0;
		std::array<std::uint8_t, kMaxPositions> positions{};
		FeatureVector mean{};
		FeatureVector scale{};
		std::array<FeatureVector, kMaxPositions> centroids{};
		std::array<FeatureVector, kMaxPositions> weights{};
		std::array<float, kMaxPositions> biases{};
		std::array<FeatureVector, kFeatures> precision{};
		float outOfSetDistance = std::numeric_limits<float>::infinity();
		// The median of the same cross-validated distances: what a note the model still describes looks like.
		float baselineDistance = std::numeric_limits<float>::infinity();
	};

	namespace Detail {
		using Matrix = std::vector<double>;

		// Gauss-Jordan with partial pivoting; false when the matrix is singular.
		inline bool Invert(Matrix& matrix, std::size_t n) {
			Matrix inverse(n * n, 0.0);
			for (std::size_t i = 0; i < n; ++i)
				inverse[i * n + i] = 1.0;

			for (std::size_t column = 0; column < n; ++column) {
				std::size_t pivot = column;
				for (std::size_t row = column + 1; row < n; ++row) {
					if (std::fabs(matrix[row * n + column]) > std::fabs(matrix[pivot * n + column]))
						pivot = row;
				}
				if (std::fabs(matrix[pivot * n + column]) < 1e-12)
					return false;

				for (std::size_t j = 0; j < n; ++j) {
					std::swap(matrix[column * n + j], matrix[pivot * n + j]);
					std::swap(inverse[column * n + j], inverse[pivot * n + j]);
				}

				const double scale = 1.0 / matrix[column * n + column];
				for (std::size_t j = 0; j < n; ++j) {
					matrix[column * n + j] *= scale;
					inverse[column * n + j] *= scale;
				}

				for (std::size_t row = 0; row < n; ++row) {
					const double factor = matrix[row * n + column];
					if (row == column || factor == 0.0)
						continue;

					for (std::size_t j = 0; j < n; ++j) {
						matrix[row * n + j] -= factor * matrix[column * n + j];
						inverse[row * n + j] -= factor * inverse[column * n + j];
					}
				}
			}

			matrix = std::move(inverse);
			return true;
		}

		inline bool UsableRow(const Row& row) noexcept {
			const bool finite = std::all_of(row.values.begin(), row.values.end(), [](float v) { return std::isfinite(v); });
			return finite && row.position < kMaxPositions && std::isfinite(row.weight) && row.weight > 0.0f;
		}

		inline void FitScaling(std::span<const Row* const> rows, Model& model) {
			for (std::size_t f = 0; f < kFeatures; ++f) {
				double sum = 0.0;
				double squares = 0.0;
				double count = 0.0;
				for (const Row* row : rows) {
					sum += static_cast<double>(row->weight) * row->values[f];
					squares += static_cast<double>(row->weight) * row->values[f] * row->values[f];
					count += row->weight;
				}

				const double mean = sum / count;
				const double deviation = std::sqrt((std::max)(0.0, squares / count - mean * mean));
				model.mean[f] = static_cast<float>(mean);
				model.scale[f] = deviation < 1e-6 ? 1.0f : static_cast<float>(deviation);
			}
		}

		inline FeatureVector Standardized(const FeatureVector& values, const Model& model) noexcept {
			FeatureVector z{};
			for (std::size_t f = 0; f < kFeatures; ++f)
				z[f] = (values[f] - model.mean[f]) / model.scale[f];
			return z;
		}

		inline bool FitCentroids(std::span<const Row* const> rows, Model& model) {
			std::array<double, kMaxPositions> counts{};
			for (const Row* row : rows)
				counts[row->position] += row->weight;

			model.classes = 0;
			for (std::uint8_t position = 0; position < kMaxPositions; ++position) {
				if (counts[position] <= 0.0)
					continue;

				std::array<double, kFeatures> sum{};
				for (const Row* row : rows) {
					if (row->position != position)
						continue;

					const FeatureVector z = Standardized(row->values, model);
					for (std::size_t f = 0; f < kFeatures; ++f)
						sum[f] += static_cast<double>(row->weight) * z[f];
				}

				for (std::size_t f = 0; f < kFeatures; ++f)
					model.centroids[model.classes][f] = static_cast<float>(sum[f] / counts[position]);
				model.positions[model.classes] = position;
				++model.classes;
			}

			return model.classes >= 2;
		}

		inline std::size_t ClassOf(const Model& model, std::uint8_t position) noexcept {
			for (std::size_t c = 0; c < model.classes; ++c) {
				if (model.positions[c] == position)
					return c;
			}

			return model.classes;
		}

		// Pooled within-class covariance, shrunk towards its mean variance, inverted.
		inline bool FitPrecision(std::span<const Row* const> rows, Model& model) {
			Matrix covariance(kFeatures * kFeatures, 0.0);
			double totalWeight = 0.0;
			for (const Row* row : rows) {
				totalWeight += row->weight;
				const FeatureVector z = Standardized(row->values, model);
				const FeatureVector& centroid = model.centroids[ClassOf(model, row->position)];
				std::array<double, kFeatures> residual{};
				for (std::size_t f = 0; f < kFeatures; ++f)
					residual[f] = static_cast<double>(z[f]) - centroid[f];
				for (std::size_t i = 0; i < kFeatures; ++i) {
					for (std::size_t j = 0; j < kFeatures; ++j)
						covariance[i * kFeatures + j] += static_cast<double>(row->weight) * residual[i] * residual[j];
				}
			}

			const double dof = (std::max)(1.0, totalWeight - static_cast<double>(model.classes));
			double trace = 0.0;
			for (std::size_t i = 0; i < kFeatures; ++i)
				trace += covariance[i * kFeatures + i] / dof;
			const double ridge = kShrinkage * trace / static_cast<double>(kFeatures);
			for (std::size_t i = 0; i < kFeatures; ++i) {
				for (std::size_t j = 0; j < kFeatures; ++j)
					covariance[i * kFeatures + j] *= (1.0 - kShrinkage) / dof;
				covariance[i * kFeatures + i] += ridge;
			}

			if (!Invert(covariance, kFeatures))
				return false;

			for (std::size_t i = 0; i < kFeatures; ++i) {
				for (std::size_t j = 0; j < kFeatures; ++j)
					model.precision[i][j] = static_cast<float>(covariance[i * kFeatures + j]);
			}

			return true;
		}

		inline void FitDiscriminants(Model& model) noexcept {
			for (std::size_t c = 0; c < model.classes; ++c) {
				double bias = 0.0;
				for (std::size_t i = 0; i < kFeatures; ++i) {
					double weight = 0.0;
					for (std::size_t j = 0; j < kFeatures; ++j)
						weight += static_cast<double>(model.centroids[c][j]) * model.precision[j][i];
					model.weights[c][i] = static_cast<float>(weight);
					bias += weight * model.centroids[c][i];
				}
				model.biases[c] = static_cast<float>(-0.5 * bias);
			}
		}

		inline bool FitCore(std::span<const Row* const> rows, Model& model) {
			model = Model{};
			FitScaling(rows, model);
			if (!FitCentroids(rows, model) || !FitPrecision(rows, model))
				return false;

			FitDiscriminants(model);
			model.trained = true;
			return true;
		}

		// Mahalanobis distance from standardized features to one class's centroid.
		inline float DistanceTo(const Model& model, const FeatureVector& z, std::size_t c) noexcept {
			std::array<double, kFeatures> d{};
			for (std::size_t f = 0; f < kFeatures; ++f)
				d[f] = static_cast<double>(z[f]) - model.centroids[c][f];

			double squared = 0.0;
			for (std::size_t i = 0; i < kFeatures; ++i) {
				double row = 0.0;
				for (std::size_t j = 0; j < kFeatures; ++j)
					row += static_cast<double>(model.precision[i][j]) * d[j];
				squared += d[i] * row;
			}

			return static_cast<float>(std::sqrt((std::max)(0.0, squared)));
		}

		inline float NearestDistance(const Model& model, const FeatureVector& z) noexcept {
			float nearest = std::numeric_limits<float>::infinity();
			for (std::size_t c = 0; c < model.classes; ++c)
				nearest = (std::min)(nearest, DistanceTo(model, z, c));

			return nearest;
		}

		inline double Percentile(std::vector<double> values, double fraction) {
			std::sort(values.begin(), values.end());
			const double index = fraction * static_cast<double>(values.size() - 1);
			const auto below = static_cast<std::size_t>(std::floor(index));
			const std::size_t above = (std::min)(below + 1, values.size() - 1);
			return values[below] + (index - static_cast<double>(below)) * (values[above] - values[below]);
		}

		// Stratified folds: each position's rows are dealt out in turn, so every fold holds every position whatever
		// order the rows were recorded in. A fold missing a whole position measures distances to the wrong classes.
		inline std::vector<std::size_t> StratifiedFolds(std::span<const Row* const> rows) {
			std::array<std::size_t, kMaxPositions> dealt{};
			std::vector<std::size_t> folds(rows.size());
			for (std::size_t i = 0; i < rows.size(); ++i)
				folds[i] = dealt[rows[i]->position]++ % kValidationFolds;

			return folds;
		}

		// Each row's distance to its nearest class under a model fitted without its fold.
		inline std::vector<double> CrossValidatedDistances(std::span<const Row* const> rows) {
			const std::vector<std::size_t> folds = StratifiedFolds(rows);
			std::vector<double> distances;
			for (std::size_t fold = 0; fold < kValidationFolds; ++fold) {
				std::vector<const Row*> training;
				std::vector<const Row*> heldOut;
				for (std::size_t i = 0; i < rows.size(); ++i)
					(folds[i] == fold ? heldOut : training).push_back(rows[i]);

				Model foldModel{};
				if (!FitCore(training, foldModel))
					continue;

				for (const Row* row : heldOut)
					distances.push_back(NearestDistance(foldModel, Standardized(row->values, foldModel)));
			}

			return distances;
		}
	}

	// Untrained unless at least two positions have kMinimumRowsPerPosition usable rows each.
	inline Model Fit(std::span<const Row> rows) {
		std::array<std::size_t, kMaxPositions> counts{};
		std::vector<const Row*> usable;
		for (const Row& row : rows) {
			if (!Detail::UsableRow(row))
				continue;

			usable.push_back(&row);
			++counts[row.position];
		}

		const auto ready = std::count_if(counts.begin(), counts.end(),
			[](std::size_t count) { return count >= kMinimumRowsPerPosition; });
		std::erase_if(usable, [&](const Row* row) { return counts[row->position] < kMinimumRowsPerPosition; });
		if (ready < 2)
			return Model{};

		Model model{};
		if (!Detail::FitCore(usable, model))
			return Model{};

		const std::vector<double> distances = Detail::CrossValidatedDistances(usable);
		if (!distances.empty()) {
			model.outOfSetDistance = static_cast<float>(Detail::Percentile(distances, kOutOfSetPercentile));
			model.baselineDistance = static_cast<float>(Detail::Percentile(distances, 0.5));
		}

		return model;
	}

	// Distance from a note to one position's class, in the units of the out-of-set limit. Infinite when the note
	// abstained before the model, the model is untrained, or it was not fitted on that position.
	inline float ClassDistance(const Model& model, const NoteFeatures& features, std::uint8_t position) noexcept {
		const std::size_t c = Detail::ClassOf(model, position);
		if (features.reason != Abstain::None || !model.trained || c == model.classes)
			return std::numeric_limits<float>::infinity();

		return Detail::DistanceTo(model, Detail::Standardized(features.values, model), c);
	}

	struct Vote {
		Abstain reason = Abstain::Untrained;
		std::uint8_t position = 0;
		// Indexed by pickup position; 0 for positions the model was not fitted on.
		std::array<float, kMaxPositions> posteriors{};
		float distance = 0.0f;
	};

	// Posteriors are filled whenever the features exist, so an out-of-set note still shows what it resembled.
	inline Vote Classify(const Model& model, const NoteFeatures& features) noexcept {
		Vote vote{};
		vote.reason = features.reason;
		if (features.reason != Abstain::None)
			return vote;

		vote.reason = Abstain::Untrained;
		if (!model.trained)
			return vote;

		const FeatureVector z = Detail::Standardized(features.values, model);
		std::array<double, kMaxPositions> scores{};
		double best = -std::numeric_limits<double>::infinity();
		std::size_t bestClass = 0;
		for (std::size_t c = 0; c < model.classes; ++c) {
			double score = model.biases[c];
			for (std::size_t f = 0; f < kFeatures; ++f)
				score += static_cast<double>(model.weights[c][f]) * z[f];
			scores[c] = score;
			if (score > best) {
				best = score;
				bestClass = c;
			}
		}

		double total = 0.0;
		for (std::size_t c = 0; c < model.classes; ++c)
			total += std::exp(scores[c] - best);
		for (std::size_t c = 0; c < model.classes; ++c)
			vote.posteriors[model.positions[c]] = static_cast<float>(std::exp(scores[c] - best) / total);

		vote.position = model.positions[bestClass];
		vote.distance = Detail::NearestDistance(model, z);
		const bool outOfSet = !(vote.distance <= model.outOfSetDistance);
		const bool confident = vote.posteriors[vote.position] >= kMinimumPosterior;
		vote.reason = outOfSet ? Abstain::OutOfSet : (confident ? Abstain::None : Abstain::LowConfidence);
		return vote;
	}

	// Leaky log-posterior evidence; changes position only on a clear margin backed by three agreeing votes.
	class EvidenceAccumulator {
	public:
		explicit EvidenceAccumulator(std::uint8_t current, float margin = kMinimumMargin) noexcept
			: current_(current), margin_((std::clamp)(margin, kMinimumMargin, kMaximumMargin)) {}

		// A manual change: the player's choice wins and the evidence starts over.
		void Reset(std::uint8_t current) noexcept {
			current_ = current;
			evidence_.fill(0.0f);
			recentCount_ = 0;
		}

		std::uint8_t Current() const noexcept { return current_; }
		float Margin() const noexcept { return margin_; }

		// True when this vote changed the position.
		bool Add(const Vote& vote) noexcept {
			if (vote.reason != Abstain::None)
				return false;

			std::size_t leader = 0;
			for (std::size_t p = 0; p < kMaxPositions; ++p) {
				const float posterior = (std::clamp)(vote.posteriors[p], 1e-3f, 1.0f);
				evidence_[p] = kEvidenceLeak * evidence_[p] + std::log(posterior);
				if (evidence_[p] > evidence_[leader])
					leader = p;
			}
			Remember(vote.position);

			const bool clearMargin = evidence_[leader] - evidence_[current_] >= margin_;
			const bool agreeing = recentCount_ == kAgreeingNotes
				&& std::all_of(recent_.begin(), recent_.end(), [&](std::uint8_t p) { return p == leader; });
			if (leader == current_ || !clearMargin || !agreeing)
				return false;

			current_ = static_cast<std::uint8_t>(leader);
			return true;
		}

	private:
		void Remember(std::uint8_t position) noexcept {
			std::rotate(recent_.begin(), recent_.begin() + 1, recent_.end());
			recent_.back() = position;
			recentCount_ = (std::min)(recentCount_ + 1, kAgreeingNotes);
		}

		std::uint8_t current_ = 0;
		float margin_ = kMinimumMargin;
		std::array<float, kMaxPositions> evidence_{};
		std::array<std::uint8_t, kAgreeingNotes> recent_{};
		std::size_t recentCount_ = 0;
	};
}
