#pragma once

#include "TuningLabelPolicy.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// The open strings of a physical instrument as measured, and how far a song's tuning is from them.
// Nothing here reads the game, so it runs in the portable unit tests and allocates nothing.
namespace MeasuredTuning {
	inline constexpr int kMinimumStrings = 4;
	inline constexpr int kMaximumStrings = 8;
	inline constexpr int kChartStrings = 6;
	// A string this close to its target counts as in tune.
	inline constexpr float kInTuneCents = 10.0f;
	// A sweep reading this far from the string's standard note is another string or an octave error.
	inline constexpr float kSearchSemitones = 7.0f;
	// A string must sound at least this far above the one captured before it.
	inline constexpr float kStringStepSemitones = 0.5f;

	// Each open string, low string first, as a MIDI note with a fraction against A440. strings is 0 until measured.
	// bass records the instrument type, so a measurement is not compared against the other type's strings.
	struct Measurement {
		int strings = 0;
		bool bass = false;
		std::array<float, kMaximumStrings> midi{};
		std::int64_t timestamp = 0;

		bool operator==(const Measurement&) const = default;
	};

	inline bool IsMeasured(const Measurement& measurement) noexcept {
		return measurement.strings >= kMinimumStrings && measurement.strings <= kMaximumStrings;
	}

	inline bool IsNote(float midi) noexcept {
		return std::isfinite(midi) && midi >= 0.0f && midi <= 127.0f;
	}

	// The instrument string the chart's low string (E on both) lands on: a 7- or 8-string guitar adds strings below
	// it, a 5- or 6-string bass one B below it (and a 6-string a high C above the G).
	inline constexpr int ChartStringOffset(bool bass, int strings) noexcept {
		if (bass)
			return strings >= 5 ? 1 : 0;
		return (std::clamp)(strings - kChartStrings, 0, 2);
	}

	inline constexpr int ChartStringCount(bool bass) noexcept {
		return bass ? 4 : kChartStrings;
	}

	// The standard open note of an instrument string, low string first. Extra strings sit a fourth apart.
	inline constexpr int StandardOpenNote(bool bass, int strings, int string) noexcept {
		const int chartString = string - ChartStringOffset(bass, strings);
		const int count = ChartStringCount(bass);
		const int lowest = bass ? TuningLabelPolicy::kBassOpenNotes[0] : TuningLabelPolicy::kGuitarOpenNotes[0];
		const int highest = bass ? TuningLabelPolicy::kBassOpenNotes[3] : TuningLabelPolicy::kGuitarOpenNotes[5];
		if (chartString < 0)
			return lowest + 5 * chartString;
		if (chartString >= count)
			return highest + 5 * (chartString - count + 1);

		return bass ? TuningLabelPolicy::kBassOpenNotes[chartString] : TuningLabelPolicy::kGuitarOpenNotes[chartString];
	}

	// "E2+3": the nearest note and its cents. Writes an empty string for anything that is not a note.
	inline bool FormatNote(float midi, std::span<char> out) noexcept {
		TuningLabelPolicy::Writer writer(out);
		if (!IsNote(midi))
			return false;

		const long note = std::lround(midi);
		const long cents = std::lround((static_cast<double>(midi) - static_cast<double>(note)) * 100.0);
		const auto name = TuningLabelPolicy::kNoteNames[static_cast<std::size_t>(note % 12)];
		return writer.Append(name) && writer.AppendNumber(static_cast<int>(note / 12 - 1))
			&& writer.Append(cents < 0 ? "-" : "+") && writer.AppendNumber(static_cast<int>(cents < 0 ? -cents : cents));
	}

	// Decides when a live pitch has held still long enough to be an open string: every reading in the last
	// kWindowMs is a pitch, with no gap over kMaxGapMs, at least kMinReadings of them, spread over at most
	// kMaxSpreadCents. Readings closer than kMinSpacingMs are skipped so the window cannot overflow.
	class StableReading {
	public:
		static constexpr std::uint32_t kWindowMs = 500;
		static constexpr std::uint32_t kMaxGapMs = 150;
		static constexpr std::uint32_t kMinSpacingMs = 8;
		static constexpr std::size_t kMinReadings = 10;
		static constexpr float kMaxSpreadCents = 12.0f;
		static constexpr std::size_t kCapacity = 128;

		// nowMs is a wrapping millisecond clock; midi is the game's pitch, -1.0 for none. Returns the window's mean
		// once it is stable.
		std::optional<float> Update(std::uint32_t nowMs, float midi) noexcept {
			if (!IsNote(midi)) {
				Reset();
				return std::nullopt;
			}

			if (count_ && nowMs - times_[Newest()] > kMaxGapMs)
				Reset();
			if (count_ && nowMs - times_[Newest()] < kMinSpacingMs)
				return Settled(nowMs);

			Push(nowMs, midi);
			return Settled(nowMs);
		}

		void Reset() noexcept {
			count_ = 0;
			first_ = 0;
		}

	private:
		std::size_t Newest() const noexcept {
			return (first_ + count_ - 1) % kCapacity;
		}

		void Push(std::uint32_t nowMs, float midi) noexcept {
			if (!count_)
				runStartMs_ = nowMs;
			while (count_ && (count_ == kCapacity || nowMs - times_[first_] > kWindowMs)) {
				first_ = (first_ + 1) % kCapacity;
				--count_;
			}

			const std::size_t slot = (first_ + count_) % kCapacity;
			times_[slot] = nowMs;
			notes_[slot] = midi;
			++count_;
		}

		std::optional<float> Settled(std::uint32_t nowMs) const noexcept {
			if (count_ < kMinReadings || nowMs - runStartMs_ < kWindowMs)
				return std::nullopt;

			float lowest = notes_[first_];
			float highest = lowest;
			double sum = 0.0;
			for (std::size_t i = 0; i < count_; ++i) {
				const float note = notes_[(first_ + i) % kCapacity];
				lowest = (std::min)(lowest, note);
				highest = (std::max)(highest, note);
				sum += note;
			}

			if ((highest - lowest) * 100.0f > kMaxSpreadCents)
				return std::nullopt;

			return static_cast<float>(sum / static_cast<double>(count_));
		}

		std::array<std::uint32_t, kCapacity> times_{};
		std::array<float, kCapacity> notes_{};
		std::size_t first_ = 0;
		std::size_t count_ = 0;
		std::uint32_t runStartMs_ = 0;
	};

	// The open-string sweep: low string first, each captured when its reading is stable, near the string's
	// standard note and above the string before it.
	class Sweep {
	public:
		enum class Event { None, Captured, Finished };

		void Start(bool bass, int strings) noexcept {
			bass_ = bass;
			strings_ = (std::clamp)(strings, kMinimumStrings, kMaximumStrings);
			current_ = 0;
			captured_ = {};
			reading_.Reset();
			active_ = true;
		}

		void Cancel() noexcept {
			active_ = false;
		}

		bool Active() const noexcept { return active_; }
		bool Bass() const noexcept { return bass_; }
		int Strings() const noexcept { return strings_; }
		int CurrentString() const noexcept { return current_; }
		float Captured(int string) const noexcept { return captured_[static_cast<std::size_t>(string)]; }

		int ExpectedNote() const noexcept {
			return StandardOpenNote(bass_, strings_, current_);
		}

		Event Update(std::uint32_t nowMs, float midi) noexcept {
			if (!active_)
				return Event::None;

			const auto settled = reading_.Update(nowMs, midi);
			if (!settled || !Accepts(*settled))
				return Event::None;

			captured_[static_cast<std::size_t>(current_)] = *settled;
			reading_.Reset();
			++current_;
			if (current_ < strings_)
				return Event::Captured;

			active_ = false;
			return Event::Finished;
		}

		// The finished sweep as a measurement; strings is 0 while the sweep has not captured every string.
		Measurement Result(std::int64_t timestamp) const noexcept {
			Measurement result;
			if (active_ || current_ != strings_)
				return result;

			result.strings = strings_;
			result.bass = bass_;
			result.midi = captured_;
			result.timestamp = timestamp;
			return result;
		}

	private:
		bool Accepts(float midi) const noexcept {
			const bool nearStandard = std::fabs(midi - static_cast<float>(ExpectedNote())) <= kSearchSemitones;
			const bool abovePrevious = current_ == 0
				|| midi >= captured_[static_cast<std::size_t>(current_ - 1)] + kStringStepSemitones;
			return nearStandard && abovePrevious;
		}

		StableReading reading_;
		std::array<float, kMaximumStrings> captured_{};
		bool bass_ = false;
		bool active_ = false;
		int strings_ = 0;
		int current_ = 0;
	};

	// A song's tuning as the chart holds it: semitones from E standard per string, low first, and the reference
	// pitch in hertz. A bass path uses the first four strings.
	struct Target {
		bool bass = false;
		std::array<int, kChartStrings> offsets{};
		int referenceHz = 440;

		bool operator==(const Target&) const = default;
	};

	inline float ReferenceCents(int referenceHz) noexcept {
		return 1200.0f * std::log2(static_cast<float>(referenceHz) / 440.0f);
	}

	// The reference's distance from A440 or, for an octave-down reference (below 260 Hz, as MIDI decides), from
	// A220: the part a semitone pedal does not cover. A432 is -31.8 cents, A220 is 0.
	inline float ReferenceRemainderCents(int referenceHz) noexcept {
		return ReferenceCents(referenceHz) + (referenceHz < 260 ? 1200.0f : 0.0f);
	}

	// What a pedal asked for `semitones` changes the pitch by. One that follows the song's reference also moves by
	// the reference's remainder.
	inline float AppliedCents(int semitones, bool followsReference, int referenceHz) noexcept {
		return static_cast<float>(semitones) * 100.0f
			+ (followsReference ? ReferenceRemainderCents(referenceHz) : 0.0f);
	}

	// "D A D G B E A440": the open notes and the reference pitch. On false, out is empty.
	inline bool FormatTarget(const Target& target, std::span<char> out) noexcept {
		if (!out.empty())
			out[0] = '\0';
		if (!TuningLabelPolicy::FormatNotes(target.offsets, target.bass, out))
			return false;

		std::size_t length = 0;
		while (length < out.size() && out[length])
			++length;
		TuningLabelPolicy::Writer writer(out.subspan(length));
		const bool written = writer.Append(" A") && writer.AppendNumber(target.referenceHz);
		if (!written && !out.empty())
			out[0] = '\0';

		return written;
	}

	inline float TargetNote(const Target& target, int chartString) noexcept {
		const int open = target.bass
			? TuningLabelPolicy::kBassOpenNotes[static_cast<std::size_t>(chartString)]
			: TuningLabelPolicy::kGuitarOpenNotes[static_cast<std::size_t>(chartString)];
		return static_cast<float>(open + target.offsets[static_cast<std::size_t>(chartString)])
			+ ReferenceCents(target.referenceHz) / 100.0f;
	}

	struct StringResult {
		// False for an extra string the chart does not cover.
		bool solved = false;
		// Target minus measured, and what remains after the applied shift, in cents.
		float differenceCents = 0.0f;
		float residualCents = 0.0f;
		// In the group the best uniform shift tunes; a string outside it needs retuning by hand.
		bool shifted = false;
		float byHandCents = 0.0f;
	};

	struct Solution {
		enum class Status { NotMeasured, Stale, PathMismatch, Solved };

		Status status = Status::NotMeasured;
		int strings = 0;
		std::array<StringResult, kMaximumStrings> perString{};
		// The uniform shift that tunes the most strings, and whether it tunes them all.
		float shiftCents = 0.0f;
		bool reaches = false;
		// The nearest whole-semitone step of that shift and what it leaves on every shifted string.
		int shiftSemitones = 0;
		float leftoverCents = 0.0f;
	};

	// Picks the uniform shift that puts the most strings within kInTuneCents: each string's own difference is a
	// candidate, ties go to the tighter group. The shift is the middle of the winning group.
	inline void ChooseShift(Solution& solution) noexcept {
		int bestMembers = 0;
		float bestSpread = 0.0f;
		float bestShift = 0.0f;
		for (int candidate = 0; candidate < solution.strings; ++candidate) {
			const auto& anchor = solution.perString[static_cast<std::size_t>(candidate)];
			if (!anchor.solved)
				continue;

			int members = 0;
			float lowest = anchor.differenceCents;
			float highest = anchor.differenceCents;
			for (int i = 0; i < solution.strings; ++i) {
				const auto& string = solution.perString[static_cast<std::size_t>(i)];
				if (!string.solved || std::fabs(string.differenceCents - anchor.differenceCents) > kInTuneCents)
					continue;

				++members;
				lowest = (std::min)(lowest, string.differenceCents);
				highest = (std::max)(highest, string.differenceCents);
			}

			const float spread = highest - lowest;
			const bool better = members > bestMembers || (members == bestMembers && spread < bestSpread);
			if (better) {
				bestMembers = members;
				bestSpread = spread;
				bestShift = (lowest + highest) * 0.5f;
			}
		}

		solution.shiftCents = bestShift;
	}

	// Compares a measurement with a song's target. appliedCents is the shift the pedal was asked for, or nullopt
	// when no pedal holds a shift; the residuals are then the raw differences.
	inline Solution Solve(const Measurement& measurement, bool profileBass, int profileStrings, const Target& target,
		std::optional<float> appliedCents) noexcept {
		Solution solution;
		if (!IsMeasured(measurement))
			return solution;

		solution.strings = measurement.strings;
		const bool sameShape = measurement.strings == profileStrings && measurement.bass == profileBass;
		if (!sameShape) {
			solution.status = Solution::Status::Stale;
			return solution;
		}
		if (profileBass != target.bass) {
			solution.status = Solution::Status::PathMismatch;
			return solution;
		}

		const int offset = ChartStringOffset(profileBass, profileStrings);
		const int chartStrings = ChartStringCount(profileBass);
		const float applied = appliedCents.value_or(0.0f);
		for (int chartString = 0; chartString < chartStrings; ++chartString) {
			auto& string = solution.perString[static_cast<std::size_t>(chartString + offset)];
			const float measured = measurement.midi[static_cast<std::size_t>(chartString + offset)];
			string.solved = true;
			string.differenceCents = (TargetNote(target, chartString) - measured) * 100.0f;
			string.residualCents = string.differenceCents - applied;
		}

		ChooseShift(solution);

		solution.reaches = true;
		for (auto& string : solution.perString) {
			if (!string.solved)
				continue;

			string.byHandCents = string.differenceCents - solution.shiftCents;
			string.shifted = std::fabs(string.byHandCents) <= kInTuneCents;
			solution.reaches = solution.reaches && string.shifted;
		}

		solution.shiftSemitones = static_cast<int>(std::lround(solution.shiftCents / 100.0f));
		solution.leftoverCents = solution.shiftCents - static_cast<float>(solution.shiftSemitones) * 100.0f;
		solution.status = Solution::Status::Solved;
		return solution;
	}

	inline int RoundCents(float cents) noexcept {
		return static_cast<int>(std::lround(cents));
	}

	// "+3", "-3" or "+0".
	inline bool AppendSigned(TuningLabelPolicy::Writer& writer, int value) noexcept {
		return writer.Append(value < 0 ? "-" : "+") && writer.AppendNumber(value < 0 ? -value : value);
	}

	// "E2+3 A2-1 D3+0 G3+2 B3-4 E4-2": every measured string, low string first.
	inline bool FormatMeasurement(const Measurement& measurement, std::span<char> out) noexcept {
		TuningLabelPolicy::Writer writer(out);
		if (!IsMeasured(measurement))
			return false;

		for (int string = 0; string < measurement.strings; ++string) {
			std::array<char, 16> note{};
			const bool separated = string == 0 || writer.Append(" ");
			if (!separated || !FormatNote(measurement.midi[static_cast<std::size_t>(string)], note)
				|| !writer.Append(note.data()))
				return false;
		}

		return true;
	}

	// "+2 +1 -1 -3 +4 +2": the residual of each string in cents, "--" for one the chart does not cover.
	inline bool FormatResiduals(const Solution& solution, std::span<char> out) noexcept {
		TuningLabelPolicy::Writer writer(out);
		if (solution.status != Solution::Status::Solved)
			return false;

		for (int string = 0; string < solution.strings; ++string) {
			const auto& result = solution.perString[static_cast<std::size_t>(string)];
			const bool separated = string == 0 || writer.Append(" ");
			const bool written = result.solved ? AppendSigned(writer, RoundCents(result.residualCents)) : writer.Append("--");
			if (!separated || !written)
				return false;
		}

		return true;
	}

	// The string's measured note without cents, "E2", to name it unambiguously.
	inline bool AppendStringName(TuningLabelPolicy::Writer& writer, float midi) noexcept {
		if (!IsNote(midi))
			return writer.Append("?");

		const long note = std::lround(midi);
		return writer.Append(TuningLabelPolicy::kNoteNames[static_cast<std::size_t>(note % 12)])
			&& writer.AppendNumber(static_cast<int>(note / 12 - 1));
	}

	inline bool AppendShift(TuningLabelPolicy::Writer& writer, const Solution& solution) noexcept {
		if (std::fabs(solution.leftoverCents) <= kInTuneCents)
			return AppendSigned(writer, solution.shiftSemitones) && writer.Append(" st");

		return AppendSigned(writer, RoundCents(solution.shiftCents)) && writer.Append(" c (pedal step ")
			&& AppendSigned(writer, solution.shiftSemitones) && writer.Append(" st leaves ")
			&& AppendSigned(writer, RoundCents(solution.leftoverCents)) && writer.Append(" c)");
	}

	// Whether one uniform shift reaches the target and, when it does not, what each other string needs by hand:
	// "No uniform shift: +0 st, then E2 -200 c by hand".
	inline bool FormatVerdict(const Solution& solution, const Measurement& measurement, bool profileBass,
		int profileStrings, std::span<char> out) noexcept {
		TuningLabelPolicy::Writer writer(out);
		switch (solution.status) {
		case Solution::Status::NotMeasured:
			return false;
		case Solution::Status::Stale:
			if (measurement.bass != profileBass)
				return writer.Append(measurement.bass ? "Measured on a bass, profile is a guitar: measure again"
					: "Measured on a guitar, profile is a bass: measure again");

			return writer.Append("Measured with ") && writer.AppendNumber(measurement.strings)
				&& writer.Append(" strings, profile has ") && writer.AppendNumber(profileStrings)
				&& writer.Append(": measure again");
		case Solution::Status::PathMismatch:
			return writer.Append(profileBass ? "Profile is a bass, the song is a guitar path"
				: "Profile is a guitar, the song is a bass path");
		case Solution::Status::Solved:
			break;
		}

		if (solution.reaches)
			return writer.Append("A uniform shift reaches it: ") && AppendShift(writer, solution);

		if (!writer.Append("No uniform shift: ") || !AppendShift(writer, solution) || !writer.Append(", then"))
			return false;

		for (int string = 0; string < solution.strings; ++string) {
			const auto& result = solution.perString[static_cast<std::size_t>(string)];
			if (!result.solved || result.shifted)
				continue;

			const bool written = writer.Append(" ")
				&& AppendStringName(writer, measurement.midi[static_cast<std::size_t>(string)])
				&& writer.Append(" ") && AppendSigned(writer, RoundCents(result.byHandCents));
			if (!written)
				return false;
		}

		return writer.Append(" c by hand");
	}
}
