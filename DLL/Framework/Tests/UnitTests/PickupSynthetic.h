#pragma once

// Synthetic plucked guitar notes for the pickup position tests: an ideal string seen through a velocity pickup.

#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace PickupSynthetic {
	using namespace PickupPositionModel;

	inline constexpr float kSampleRate = 48000.0f;
	inline constexpr float kScaleMm = 648.0f;
	inline constexpr std::size_t kOnsetSkip = 240;
	inline constexpr std::size_t kWindow = 4096;
	inline constexpr std::array<float, 6> kOpenStrings = { 82.41f, 110.0f, 146.83f, 196.0f, 246.94f, 329.63f };
	// Neck, middle and bridge pickups of a Strat-like guitar, in mm from the bridge.
	inline constexpr std::array<float, 3> kPickupMm = { 160.0f, 100.0f, 45.0f };

	// Deterministic on every standard library, unlike the std distributions.
	struct Random {
		std::uint32_t state = 12345u;

		float Uniform() {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			return static_cast<float>(state >> 8) / 16777216.0f;
		}

		int Below(int count) {
			return (std::min)(static_cast<int>(Uniform() * static_cast<float>(count)), count - 1);
		}
	};

	struct Pluck {
		float f0 = 110.0f;
		float lengthMm = kScaleMm;
		float pickupMm = 45.0f;
		float pluckMm = 120.0f;
		float gain = 0.5f;
		// The pickup and cable roll-off; a tone knob turned down lowers it.
		float toneHz = 5000.0f;
	};

	// Mode k carries sin(k pi pluck / L) sin(k pi pickup / L) / k, with a little inharmonicity, faster decay up the
	// series and a second-order roll-off at the tone frequency.
	inline std::vector<float> PluckedNote(const Pluck& pluck, Random& random) {
		constexpr double kTwoPi = 6.283185307179586;
		constexpr double kPi = 3.141592653589793;
		std::vector<double> signal(kOnsetSkip + kWindow, 0.0);
		for (int k = 1; k <= 60; ++k) {
			const double frequency = k * pluck.f0 * std::sqrt(1.0 + 5e-5 * k * k);
			if (frequency > 0.45 * kSampleRate)
				break;

			const double rolloff = frequency / pluck.toneHz;
			const double amplitude = std::sin(k * kPi * pluck.pluckMm / pluck.lengthMm)
				* std::sin(k * kPi * pluck.pickupMm / pluck.lengthMm) / k / (1.0 + rolloff * rolloff);
			const double decay = 1.5 + 0.4 * k;
			for (std::size_t i = 0; i < signal.size(); ++i) {
				const double t = static_cast<double>(i) / kSampleRate;
				signal[i] += amplitude * std::exp(-decay * t) * std::sin(kTwoPi * frequency * t);
			}
		}

		double peak = 1e-9;
		for (const double sample : signal)
			peak = (std::max)(peak, std::fabs(sample));

		std::vector<float> out(signal.size());
		for (std::size_t i = 0; i < signal.size(); ++i) {
			const double noise = (random.Uniform() - 0.5f) * 2e-4;
			out[i] = static_cast<float>(pluck.gain * signal[i] / peak + noise);
		}

		return out;
	}

	inline NoteInput Window(const std::vector<float>& note, float expectedF0, float lengthMm) {
		NoteInput input{};
		input.samples = std::span<const float>(note).subspan(kOnsetSkip, kWindow);
		input.sampleRate = kSampleRate;
		input.expectedF0 = expectedF0;
		input.vibratingLengthMm = lengthMm;
		return input;
	}

	inline float FrettedF0(int string, int fret) {
		return kOpenStrings[static_cast<std::size_t>(string)] * std::exp2(static_cast<float>(fret) / 12.0f);
	}

	// A charted single note on the given string and fret over a pickup comb, plucked at a random point between 70
	// and 140 mm.
	inline NoteFeatures FingeredNote(Extractor& extractor, Random& random, int string, int fret, float pickupMm,
		float toneHz = 5000.0f) {
		Pluck pluck{};
		pluck.f0 = FrettedF0(string, fret);
		pluck.lengthMm = VibratingLengthMm(kScaleMm, fret);
		pluck.pickupMm = pickupMm;
		pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
		pluck.toneHz = toneHz;
		const auto note = PluckedNote(pluck, random);
		return extractor.Extract(Window(note, pluck.f0, pluck.lengthMm));
	}

	// A charted single note on a random string and fret 0-12.
	inline NoteFeatures RandomNote(Extractor& extractor, Random& random, std::uint8_t position) {
		const int string = random.Below(6);
		const int fret = random.Below(13);
		return FingeredNote(extractor, random, string, fret, kPickupMm[position]);
	}

	inline std::vector<Row> TrainingRows(Extractor& extractor, Random& random, std::size_t perPosition) {
		std::vector<Row> rows;
		for (std::uint8_t position = 0; position < kPickupMm.size(); ++position) {
			for (std::size_t i = 0; i < perPosition; ++i) {
				const NoteFeatures features = RandomNote(extractor, random, position);
				if (features.reason == Abstain::None)
					rows.push_back({ features.values, position });
			}
		}

		return rows;
	}
}
