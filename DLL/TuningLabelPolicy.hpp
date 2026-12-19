#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string_view>

// Text for tunings the game has no name for, and for songs that need a capo.
// Everything writes into a caller-owned buffer, so it is safe on a game thread inside a hook.
namespace TuningLabelPolicy {
	inline constexpr std::size_t kLabelCapacity = 96;
	inline constexpr int kMaxStringOffset = 24;
	inline constexpr int kMaxCapoFret = 24;
	inline constexpr int kMaxCentOffset = 1200;

	// Index is the pitch class. Spelled the way the game names its own tunings.
	inline constexpr std::array<std::string_view, 12> kNoteNames{
		"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
	};

	// Open strings in standard tuning as MIDI notes, low string first.
	inline constexpr std::array<int, 6> kGuitarOpenNotes{ 40, 45, 50, 55, 59, 64 };
	inline constexpr std::array<int, 4> kBassOpenNotes{ 28, 33, 38, 43 };

	class Writer {
	public:
		explicit Writer(std::span<char> out) noexcept : out_(out) {
			if (!out_.empty())
				out_[0] = '\0';
		}

		bool Append(std::string_view text) noexcept {
			if (out_.empty() || length_ + text.size() >= out_.size())
				return false;

			for (const char c : text)
				out_[length_++] = c;
			out_[length_] = '\0';
			return true;
		}

		bool AppendNumber(int value) noexcept {
			char digits[12]{};
			std::size_t count = 0;
			const bool negative = value < 0;
			unsigned magnitude = negative ? 0u - static_cast<unsigned>(value) : static_cast<unsigned>(value);
			do {
				digits[count++] = static_cast<char>('0' + magnitude % 10);
				magnitude /= 10;
			} while (magnitude && count < sizeof(digits));

			if (negative && !Append("-"))
				return false;
			while (count) {
				if (!Append(std::string_view(&digits[--count], 1)))
					return false;
			}
			return true;
		}

		std::size_t Length() const noexcept { return length_; }

	private:
		std::span<char> out_;
		std::size_t length_ = 0;
	};

	// Pitch class of a MIDI note, for any note at or above C-1.
	inline constexpr int PitchClass(int midiNote) noexcept {
		return midiNote % 12;
	}

	// "E A D G B E": the open note of each string, low string first. offsets are semitones from
	// standard tuning; a bass uses only the first four. On false, out is empty or untouched.
	inline bool FormatNotes(std::span<const int> offsets, bool bass, std::span<char> out) noexcept {
		const std::span<const int> openNotes = bass
			? std::span<const int>(kBassOpenNotes)
			: std::span<const int>(kGuitarOpenNotes);
		if (offsets.size() < openNotes.size())
			return false;
		for (std::size_t i = 0; i < openNotes.size(); ++i) {
			if (offsets[i] < -kMaxStringOffset || offsets[i] > kMaxStringOffset)
				return false;
		}

		Writer writer(out);
		for (std::size_t i = 0; i < openNotes.size(); ++i) {
			const bool separated = i == 0 || writer.Append(" ");
			if (!separated || !writer.Append(kNoteNames[PitchClass(openNotes[i] + offsets[i])])) {
				out[0] = '\0';
				return false;
			}
		}
		return true;
	}

	// The reference pitch for a cent offset, truncated like the game's own ": A432" suffix.
	inline int ReferencePitch(int centOffset) noexcept {
		const float ratio = std::pow(2.0f, static_cast<float>(centOffset) / 1200.0f);
		return static_cast<int>(ratio * 440.0f);
	}

	// Appends the game's reference-pitch suffix, ": A432", for a nonzero cent offset.
	inline bool AppendReference(int centOffset, std::span<char> out) noexcept {
		if (centOffset == 0)
			return true;
		if (centOffset < -kMaxCentOffset || centOffset > kMaxCentOffset)
			return false;

		std::size_t length = 0;
		while (length < out.size() && out[length])
			++length;
		Writer writer(out.subspan(length));
		return writer.Append(": A") && writer.AppendNumber(ReferencePitch(centOffset));
	}

	inline constexpr std::string_view OrdinalSuffix(int number) noexcept {
		const int lastTwo = number % 100;
		if (lastTwo >= 11 && lastTwo <= 13)
			return "th";

		switch (number % 10) {
		case 1: return "st";
		case 2: return "nd";
		case 3: return "rd";
		default: return "th";
		}
	}

	inline constexpr std::string_view kCapoSeparator = " | ";

	inline bool AppendCapo(Writer& writer, int fret) noexcept {
		return writer.Append("Capo ") && writer.AppendNumber(fret)
			&& writer.Append(OrdinalSuffix(fret)) && writer.Append(" Fret");
	}

	// "Capo 2nd Fret". False for no capo or a fret no guitar has.
	inline bool FormatCapo(int fret, std::span<char> out) noexcept {
		Writer writer(out);
		if (fret < 1 || fret > kMaxCapoFret)
			return false;

		return AppendCapo(writer, fret);
	}

	// The game's tuning box shows one line of about this many characters and hides whatever wraps past it.
	inline constexpr std::size_t kMaxTuningWithCapoLength = 21;

	// "Eb Standard | Capo 2". tuning is the text the game is about to replace with its capo notice; a capo part
	// this function added before is dropped first. With no tuning text, or when the result wouldn't fit the
	// tuning box, this is the capo label alone ("Capo 2nd Fret").
	inline bool FormatTuningWithCapo(std::string_view tuning, int fret, std::span<char> out) noexcept {
		if (fret < 1 || fret > kMaxCapoFret) {
			if (!out.empty())
				out[0] = '\0';
			return false;
		}

		const std::size_t earlier = tuning.find(" | Capo ");
		if (earlier != std::string_view::npos)
			tuning = tuning.substr(0, earlier);

		Writer writer(out);
		if (!tuning.empty() && writer.Append(tuning) && writer.Append(kCapoSeparator) && writer.Append("Capo ")
			&& writer.AppendNumber(fret) && writer.Length() <= kMaxTuningWithCapoLength)
			return true;
		return FormatCapo(fret, out);
	}
}
