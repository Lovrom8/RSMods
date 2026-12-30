#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>

// How far a Digitech Whammy has to bend to reach a song's tuning: which of its whammy settings to use, and how far to
// press the treadle.
namespace WhammyPitch {
	// How far each whammy setting bends with the treadle all the way down, in semitones. In the pedal's own order: up
	// from the furthest to the nearest, then down from the nearest to the furthest.
	inline constexpr std::array kWhammyDT{ 24.f, 12.f, 7.f, 5.f, -2.f, -5.f, -7.f, -12.f, -24.f, -36.f };
	inline constexpr std::array kBassWhammy{ 24.f, 12.f, 7.f, 5.f, 2.f, -2.f, -5.f, -7.f, -12.f, -36.f };
	inline constexpr std::array kWhammyFour{ 24.f, 12.f, -12.f, -24.f, -36.f };
	inline constexpr std::array kWhammyFive{ 24.f, 12.f, 7.f, 5.f, -2.f, -5.f, -7.f, -12.f, -24.f, -36.f };

	struct Bend {
		// Index into the pedal's settings.
		int setting = 0;
		// Treadle position; 127 is all the way down.
		int treadle = 0;

		bool operator==(const Bend&) const = default;
	};

	// Semitones from A440 to the song's A, with its tuning included. A reference below 260 Hz is an octave down.
	inline float TargetSemitones(int tuning, float reference) {
		const float octave = reference < 260.f ? 2.f : 1.f;
		const float target = reference * octave * std::pow(2.f, tuning / 12.f);
		return 12.f * std::log2(target / 440.f);
	}

	// The setting with the shortest bend that still reaches the target, because a shorter bend has finer steps. The
	// furthest one in that direction when none does.
	inline std::size_t SettingFor(std::span<const float> settings, float semitones) {
		const float target = std::round(semitones * 100.f) / 100.f;

		if (target < 0.f) {
			for (std::size_t i = 0; i < settings.size(); ++i) {
				if (settings[i] < 0.f && settings[i] <= target)
					return i;
			}

			return settings.size() - 1;
		}

		for (std::size_t i = settings.size(); i-- > 0;) {
			if (settings[i] > target)
				return i;
		}

		return 0;
	}

	// nullopt when the song is already in tune.
	inline std::optional<Bend> BendTo(std::span<const float> settings, float semitones) {
		const std::size_t setting = SettingFor(settings, semitones);
		const int treadle = static_cast<int>(std::round(semitones * (127.f / settings[setting])));
		if (treadle == 0)
			return std::nullopt;

		return Bend{ static_cast<int>(setting), treadle };
	}
}
