#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace InSongTuner {
	// The same note spelling as Show Current Note.
	inline constexpr std::array<const char*, 12> kNoteNames = {
		"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
	};

	// A MIDI note with a fraction, as the game's tuning pitch holds it, as the nearest note and its cents:
	// 52.12 is "E3 +12", 39.9 is "E2 -10". Empty for no pitch (the game's -1.0) or anything outside MIDI 0..127.
	inline std::string Format(float midi) {
		if (!std::isfinite(midi) || midi < -1.0f || midi > 128.0f)
			return {};

		const long note = std::lround(midi);
		if (note < 0 || note > 127)
			return {};
		const long cents = std::lround((static_cast<double>(midi) - static_cast<double>(note)) * 100.0);

		std::string text = kNoteNames[static_cast<std::size_t>(note % 12)];
		text += std::to_string(note / 12 - 1);
		text += cents < 0 ? " -" : " +";
		text += std::to_string(cents < 0 ? -cents : cents);
		return text;
	}

	// Keeps the shown text readable: a new reading at most every kRefreshMs, and the last reading for kHoldMs
	// after the pitch goes, so a note that flickers out for one tick does not blink.
	class Display {
	public:
		static constexpr std::uint32_t kRefreshMs = 100;
		static constexpr std::uint32_t kHoldMs = 300;

		// nowMs is a wrapping millisecond clock such as GetTickCount.
		const std::string& Update(std::uint32_t nowMs, float midi) {
			std::string text = Format(midi);
			if (!text.empty()) {
				lastPitchMs_ = nowMs;
				if (shown_.empty() || nowMs - shownMs_ >= kRefreshMs) {
					shown_ = std::move(text);
					shownMs_ = nowMs;
				}
			}
			else if (!shown_.empty() && nowMs - lastPitchMs_ >= kHoldMs) {
				shown_.clear();
			}
			return shown_;
		}

		void Reset() {
			shown_.clear();
			shownMs_ = 0;
			lastPitchMs_ = 0;
		}

	private:
		std::string shown_;
		std::uint32_t shownMs_ = 0;
		std::uint32_t lastPitchMs_ = 0;
	};
}
