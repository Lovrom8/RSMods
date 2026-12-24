#pragma once

#include "HeardNoteReads.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <span>
#include <vector>

// Whether a player just played a chord, by the rule the game's own scripts go by. Each of the detector's readings lists the
// pitches it made out and how strong each was.
namespace HeardChordReads {
	using Framework::GameAddress;
	using Framework::GameMemory;
	using HeardNoteReads::Ears;

	inline constexpr std::size_t kFewestNotes = 2;
	inline constexpr std::size_t kMostNotes = 6;

	// In a reading.
	inline constexpr GameAddress kPitches = 0x1C;
	inline constexpr GameAddress kReadingVolume = 0x700;
	inline constexpr GameAddress kReadingCertainty = 0x750;

	// How long after a pick its chord still counts, in seconds.
	inline constexpr double kPickLasts = 0.2;

	struct Pitch {
		std::int32_t note = 0;
		float strength = 0.0f;
	};

	// In the detector's order, which starts with the strongest.
	struct Pitches {
		std::array<Pitch, 20> heard{};
		std::int32_t count = 0;

		std::span<const Pitch> All() const {
			const auto filled = std::clamp<std::int32_t>(count, 0, static_cast<std::int32_t>(heard.size()));
			return std::span(heard).first(static_cast<std::size_t>(filled));
		}
	};
	static_assert(sizeof(Pitches) == 0xA4);

	// The detector may take a note for a lower one whose third, fifth, seventh, ninth or fifteenth harmonic it is.
	inline bool IsHarmonicOf(int note, int lower) {
		constexpr int kLowestHeard = 24;
		constexpr std::array<int, 5> kHarmonics{ 19, 28, 34, 38, 47 };
		return lower >= kLowestHeard && std::ranges::find(kHarmonics, note - lower) != kHarmonics.end();
	}

	// How many notes sound, leaving out the weak ones and what the strongest may be mistaken for.
	inline std::size_t CountNotes(std::span<const Pitch> pitches) {
		constexpr float kLeastShare = 0.3f;
		if (pitches.empty())
			return 0;

		const Pitch strongest = pitches.front();
		const auto others = std::ranges::count_if(pitches.subspan(1), [&](const Pitch& pitch) {
			const bool sameNote = pitch.note == strongest.note || IsHarmonicOf(strongest.note, pitch.note);
			return pitch.strength > strongest.strength * kLeastShare && !sameNote;
		});
		return 1 + static_cast<std::size_t>(others);
	}

	// Strongest first, with a note that is listed twice as one.
	inline std::vector<Pitch> Merged(std::span<const Pitch> pitches) {
		std::vector<Pitch> merged;
		for (const Pitch& pitch : pitches) {
			const bool usable = pitch.note >= 0 && pitch.note < 128 && std::isfinite(pitch.strength) && pitch.strength > 0.0f;
			if (!usable)
				continue;

			const auto same = std::ranges::find(merged, pitch.note, &Pitch::note);
			if (same == merged.end())
				merged.push_back(pitch);
			else
				same->strength += pitch.strength;
		}

		std::ranges::stable_sort(merged, std::greater{}, &Pitch::strength);
		return merged;
	}

	// How strong a pitch has to be to count towards a chord of up to three notes, more so the higher it is.
	inline float LeastStrength(int note, float strongest) {
		constexpr float kLeast = 5.0f;
		constexpr float kShare = 0.1f;
		constexpr int kLowE = 40;
		constexpr float kRange = 22.0f;

		const float height = note > kLowE ? static_cast<float>(note - kLowE) / kRange : 1.0f;
		return (std::max)(kLeast, strongest * kShare * height);
	}

	// How the pitches of one reading fit a chord.
	struct Fit {
		std::array<bool, kMostNotes> found{};
		// How many of them were heard as themselves, not as a lower note.
		int namedExactly = 0;
		float fitting = 0.0f;
		float other = 0.0f;

		std::size_t Found() const { return static_cast<std::size_t>(std::ranges::count(found, true)); }
	};

	// Gives each pitch, strongest first, to the first note of the chord it can be, until every note has one.
	inline Fit FitTo(std::span<const std::int32_t> chord, std::span<const Pitch> strongestFirst) {
		const bool isSmall = chord.size() <= 3;
		const std::int32_t lowest = std::ranges::min(chord);

		Fit fit;
		for (const Pitch& pitch : strongestFirst) {
			const bool strongEnough = !isSmall || pitch.strength > LeastStrength(pitch.note, strongestFirst.front().strength);
			const auto note = std::ranges::find_if(chord, [&](std::int32_t wanted) {
				const bool mayBeMistaken = !(isSmall && wanted == lowest);
				return wanted == pitch.note || (mayBeMistaken && IsHarmonicOf(wanted, pitch.note));
			});
			if (!strongEnough || note == chord.end()) {
				fit.other += pitch.strength;
				continue;
			}

			fit.found[static_cast<std::size_t>(note - chord.begin())] = true;
			fit.fitting += pitch.strength;
			fit.namedExactly += *note == pitch.note ? 1 : 0;
			if (fit.Found() == chord.size())
				break;
		}

		return fit;
	}

	// Whether the pitches make up the chord. One note may be missing from a chord of five or six when little else sounds.
	inline bool MakeUp(std::span<const Pitch> strongestFirst, std::span<const std::int32_t> chord) {
		constexpr int kNamedExactly = 2;
		constexpr float kLittle = 0.2f;

		const Fit fit = FitTo(chord, strongestFirst);
		if (chord.size() != 3 && fit.namedExactly < kNamedExactly)
			return false;

		const bool oneMissing = chord.size() >= 5 && fit.Found() + 1 == chord.size();
		return fit.Found() == chord.size() || (oneMissing && fit.fitting * kLittle > fit.other);
	}

	inline bool ReadingHolds(const GameMemory& memory, GameAddress reading, bool loudNow, std::span<const std::int32_t> chord) {
		const auto pitches = memory.Read<Pitches>(reading + kPitches);
		const auto volume = memory.Read<float>(reading + kReadingVolume);
		const auto certainty = memory.Read<float>(reading + kReadingCertainty);
		if (!pitches || !volume || !certainty || !(*volume > HeardNoteReads::kQuietestVolume))
			return false;

		// Two notes when three are wanted is another chord, but a single one may be all the detector is sure of so far.
		const bool isSure = loudNow && *certainty >= HeardNoteReads::kLeastCertainty;
		const std::size_t sounding = isSure ? CountNotes(pitches->All()) : 0;
		if (sounding > 1 && sounding < chord.size())
			return false;

		return MakeUp(Merged(pitches->All()), chord);
	}

	inline bool WasPicked(const GameMemory& memory, const Ears& ears) {
		for (std::int32_t back = 0; back < ears.history.count; ++back) {
			const GameAddress reading = ears.history.Reading(back);
			const auto seconds = memory.Read<double>(reading + HeardNoteReads::kReadingSeconds);
			if (!seconds || !(*seconds > ears.now - kPickLasts))
				return false;

			const auto picked = memory.Read<std::uint8_t>(reading + HeardNoteReads::kReadingPicked);
			if (picked && *picked != 0)
				return true;
		}

		return false;
	}

	// Whether `player`, 0 or 1, picked a string within the last fifth of a second and the chord sounded in that time.
	// `chord` is 2 to 6 different MIDI notes. Nullopt while the game isn't listening to them.
	inline std::optional<bool> WasPlayed(const GameMemory& memory, GameAddress manager, unsigned player,
		std::span<const std::int32_t> chord) {
		const auto ears = HeardNoteReads::EarsOf(memory, manager, player);
		if (!ears)
			return std::nullopt;
		if (ears->history.count == 0 || !WasPicked(memory, *ears))
			return false;

		const auto volume = memory.Read<float>(ears->detector + HeardNoteReads::kVolume);
		const bool loudNow = volume && *volume >= HeardNoteReads::kQuietestVolume;
		const auto newest = memory.Read<double>(ears->history.Reading(0) + HeardNoteReads::kReadingSeconds);
		for (std::int32_t back = 0; newest && back < ears->history.count; ++back) {
			const GameAddress reading = ears->history.Reading(back);
			const auto seconds = memory.Read<double>(reading + HeardNoteReads::kReadingSeconds);
			if (!seconds || !(*seconds > *newest - kPickLasts))
				return false;
			if (ReadingHolds(memory, reading, loudNow, chord))
				return true;
		}

		return false;
	}
}
