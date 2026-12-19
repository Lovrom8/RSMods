#include "../../TuningLabelPolicy.hpp"

#include <array>
#include <iostream>
#include <string>
#include <string_view>

namespace {
	int g_failures = 0;

	struct Label {
		bool ok = false;
		std::string text;
	};

	void Check(const std::string& name, const Label& actual, const std::string& expected) {
		if (actual.ok && actual.text == expected) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << "\n    expected: [" << expected << "]\n    actual:   [" << actual.text
			<< "] (" << (actual.ok ? "true" : "false") << ")\n";
	}

	void CheckFails(const std::string& name, const Label& actual) {
		if (!actual.ok) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << ": expected false\n";
	}

	Label Notes(std::array<int, 6> offsets, bool bass) {
		std::array<char, TuningLabelPolicy::kLabelCapacity> text{};
		const bool ok = TuningLabelPolicy::FormatNotes(offsets, bass, text);
		return { ok, text.data() };
	}

	Label NotesWithReference(std::array<int, 6> offsets, int cents) {
		std::array<char, TuningLabelPolicy::kLabelCapacity> text{};
		const bool ok = TuningLabelPolicy::FormatNotes(offsets, false, text)
			&& TuningLabelPolicy::AppendReference(cents, text);
		return { ok, text.data() };
	}

	Label Capo(int fret) {
		std::array<char, TuningLabelPolicy::kLabelCapacity> text{};
		const bool ok = TuningLabelPolicy::FormatCapo(fret, text);
		return { ok, text.data() };
	}

	Label TuningWithCapo(std::string_view tuning, int fret) {
		std::array<char, TuningLabelPolicy::kLabelCapacity> text{};
		const bool ok = TuningLabelPolicy::FormatTuningWithCapo(tuning, fret, text);
		return { ok, text.data() };
	}
}

int main() {
	std::cout << "TuningLabel policy tests\n";
	Check("E standard", Notes({ 0, 0, 0, 0, 0, 0 }, false), "E A D G B E");
	Check("Eb standard uses the game's spelling", Notes({ -1, -1, -1, -1, -1, -1 }, false), "Eb Ab C# F# Bb Eb");
	Check("open G", Notes({ -2, -2, 0, 0, 0, -2 }, false), "D G D G B D");
	Check("drop C#", Notes({ -3, -1, -1, -1, -1, -1 }, false), "C# Ab C# F# Bb Eb");
	Check("an octave down wraps the names", Notes({ -12, -12, -12, -12, -12, -12 }, false), "E A D G B E");
	Check("raised strings", Notes({ 2, 2, 2, 1, 0, 0 }, false), "F# B E Ab B E");
	Check("bass uses four strings", Notes({ -2, 0, 0, 0, 5, 5 }, true), "D A D G");
	Check("custom bass", Notes({ -3, -3, -1, -1, 0, 0 }, true), "C# F# C# F#");
	Check("lowest allowed offset", Notes({ -24, 0, 0, 0, 0, 0 }, false), "E A D G B E");
	CheckFails("offset past two octaves", Notes({ -25, 0, 0, 0, 0, 0 }, false));
	CheckFails("garbage offset", Notes({ 0, 0, 0x45, 0, 0, 0 }, false));

	Check("reference A432", NotesWithReference({ 0, 0, 0, 0, 0, 0 }, -32), "E A D G B E: A431");
	Check("no reference at 440", NotesWithReference({ 0, 0, 0, 0, 0, 0 }, 0), "E A D G B E");
	Check("reference above 440", NotesWithReference({ -1, -1, -1, -1, -1, -1 }, 20), "Eb Ab C# F# Bb Eb: A445");

	std::array<char, 8> small{};
	const bool fitted = TuningLabelPolicy::FormatNotes(std::array<int, 6>{}, false, small);
	CheckFails("too small a buffer", { fitted, small.data() });
	Check("too small a buffer stays empty", { true, small.data() }, "");

	Check("capo 1", Capo(1), "Capo 1st Fret");
	Check("capo 2", Capo(2), "Capo 2nd Fret");
	Check("capo 3", Capo(3), "Capo 3rd Fret");
	Check("capo 4", Capo(4), "Capo 4th Fret");
	Check("capo 11", Capo(11), "Capo 11th Fret");
	Check("capo 12", Capo(12), "Capo 12th Fret");
	Check("capo 21", Capo(21), "Capo 21st Fret");
	CheckFails("no capo", Capo(0));
	CheckFails("capo past the neck", Capo(25));

	Check("named tuning with capo", TuningWithCapo("E STANDARD", 2), "E STANDARD | Capo 2");
	Check("a two-digit capo still fits", TuningWithCapo("Eb STANDARD", 12), "Eb STANDARD | Capo 12");
	Check("exactly the box width", TuningWithCapo("DROP C# STAN", 2), "DROP C# STAN | Capo 2");
	Check("one past the box width gives the capo alone", TuningWithCapo("DROP C# STAND", 2), "Capo 2nd Fret");
	Check("note names are too long for the box", TuningWithCapo("Eb Bb Eb Ab Bb Eb", 3), "Capo 3rd Fret");
	Check("no tuning text gives the capo alone", TuningWithCapo("", 2), "Capo 2nd Fret");
	Check("an earlier capo label is not repeated", TuningWithCapo("E STANDARD | Capo 2", 4), "E STANDARD | Capo 4");
	Check("a tuning too long to fit gives the capo alone",
		TuningWithCapo(std::string(TuningLabelPolicy::kLabelCapacity, 'x'), 5), "Capo 5th Fret");
	CheckFails("no capo with a tuning", TuningWithCapo("E Standard", 0));

	if (g_failures) {
		std::cout << g_failures << " FAILED\n";
		return 1;
	}
	std::cout << "TuningLabel policy ALL PASS\n";
	return 0;
}
