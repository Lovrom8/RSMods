#pragma once

// Which charted note a detected onset is: the chart's notes merged across difficulty levels into targets with
// string and fret, and the one target an onset's song time can belong to. Portable.

#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace PickupSongNotes {
	// One note record of one difficulty level; string and fret are -1 on a chord.
	struct ChartNote {
		float time = 0.0f;
		std::int8_t string = -1;
		std::int8_t fret = -1;
		std::uint32_t mask = 0;
	};

	// SNG note mask bits after which the attack or the spectrum is not a plain picked note.
	inline constexpr std::uint32_t kChord = 0x2;
	inline constexpr std::uint32_t kNotPlainPick = kChord | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400
		| 0x800 | 0x1000 | 0x4000 | 0x8000 | 0x20000 | 0x400000 | 0x1000000 | 0x2000000;

	// Notes of different levels at the same time are the same note when they are this close.
	inline constexpr float kSameTimeSeconds = 0.001f;
	// An onset belongs to a note charted from this long before it to this long after it: the capture runs late by
	// the input latency, and the player is early or late by a little.
	inline constexpr float kEarliestChartBeforeOnset = 0.25f;
	inline constexpr float kLatestChartAfterOnset = 0.10f;

	struct Target {
		float time = 0.0f;
		int string = -1;
		int fret = -1;
		// A chord, a technique, or levels that disagree: the model abstains on it.
		bool abstain = true;
	};

	// The levels the game may rate differ per phrase and are not read, so the targets are the union of all levels: a
	// time where levels chart different notes, or more than one, is not a single plain note.
	inline std::vector<Target> MergeLevels(std::vector<ChartNote> notes) {
		std::sort(notes.begin(), notes.end(), [](const ChartNote& a, const ChartNote& b) { return a.time < b.time; });
		std::vector<Target> targets;
		for (std::size_t i = 0; i < notes.size();) {
			const ChartNote& first = notes[i];
			bool same = true;
			std::size_t end = i + 1;
			while (end < notes.size() && notes[end].time - first.time < kSameTimeSeconds) {
				same = same && notes[end].string == first.string && notes[end].fret == first.fret;
				++end;
			}

			bool plain = same;
			for (std::size_t n = i; n < end; ++n)
				plain = plain && notes[n].string >= 0 && notes[n].fret >= 0 && !(notes[n].mask & kNotPlainPick);
			targets.push_back({ first.time, first.string, first.fret, !plain });
			i = end;
		}

		return targets;
	}

	// The target the onset belongs to, or nullptr when no note or more than one is in reach.
	inline const Target* TargetFor(std::span<const Target> targets, double onsetSongTime) noexcept {
		if (!std::isfinite(onsetSongTime))
			return nullptr;

		const auto onset = static_cast<float>(onsetSongTime);
		const auto from = std::lower_bound(targets.begin(), targets.end(), onset - kEarliestChartBeforeOnset,
			[](const Target& target, float time) { return target.time < time; });
		const Target* found = nullptr;
		for (auto target = from; target != targets.end() && target->time <= onset + kLatestChartAfterOnset; ++target) {
			if (found)
				return nullptr;
			found = &*target;
		}

		return found;
	}

	// The open strings' MIDI notes, lowest string first, from the chart's tuning offsets in semitones from E standard.
	inline std::array<int, 6> OpenStrings(std::span<const int, 6> offsets) noexcept {
		constexpr std::array<int, 6> kStandard{ 40, 45, 50, 55, 59, 64 };
		std::array<int, 6> open{};
		for (std::size_t s = 0; s < open.size(); ++s)
			open[s] = kStandard[s] + offsets[s];
		return open;
	}

	inline float MidiHz(float midi) noexcept {
		return 440.0f * std::exp2((midi - 69.0f) / 12.0f);
	}
}
