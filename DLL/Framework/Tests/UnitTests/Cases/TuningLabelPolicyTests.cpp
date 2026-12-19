#include "TuningLabelPolicy.hpp"

#include <array>
#include <string>
#include <string_view>

namespace {
	struct Label {
		bool ok = false;
		std::string text;
	};

	testing::AssertionResult Is(const Label& actual, const std::string& expected) {
		if (actual.ok && actual.text == expected)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "expected: [" << expected << "]\n    actual: [" << actual.text << "] ("
			<< (actual.ok ? "true" : "false") << ")";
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

TEST(TuningLabelPolicy, FormatNotes) {
	EXPECT_TRUE(Is(Notes({ 0, 0, 0, 0, 0, 0 }, false), "E A D G B E")) << "E standard";
	EXPECT_TRUE(Is(Notes({ -1, -1, -1, -1, -1, -1 }, false), "Eb Ab C# F# Bb Eb")) << "Eb standard uses the game's spelling";
	EXPECT_TRUE(Is(Notes({ -2, -2, 0, 0, 0, -2 }, false), "D G D G B D")) << "open G";
	EXPECT_TRUE(Is(Notes({ -3, -1, -1, -1, -1, -1 }, false), "C# Ab C# F# Bb Eb")) << "drop C#";
	EXPECT_TRUE(Is(Notes({ -12, -12, -12, -12, -12, -12 }, false), "E A D G B E")) << "an octave down wraps the names";
	EXPECT_TRUE(Is(Notes({ 2, 2, 2, 1, 0, 0 }, false), "F# B E Ab B E")) << "raised strings";
	EXPECT_TRUE(Is(Notes({ -2, 0, 0, 0, 5, 5 }, true), "D A D G")) << "bass uses four strings";
	EXPECT_TRUE(Is(Notes({ -3, -3, -1, -1, 0, 0 }, true), "C# F# C# F#")) << "custom bass";
	EXPECT_TRUE(Is(Notes({ -24, 0, 0, 0, 0, 0 }, false), "E A D G B E")) << "lowest allowed offset";
}

TEST(TuningLabelPolicy, RejectsOffsetsOutOfRange) {
	EXPECT_FALSE(Notes({ -25, 0, 0, 0, 0, 0 }, false).ok) << "offset past two octaves";
	EXPECT_FALSE(Notes({ 0, 0, 0x45, 0, 0, 0 }, false).ok) << "garbage offset";
}

TEST(TuningLabelPolicy, AppendReference) {
	EXPECT_TRUE(Is(NotesWithReference({ 0, 0, 0, 0, 0, 0 }, -32), "E A D G B E: A431")) << "reference A432";
	EXPECT_TRUE(Is(NotesWithReference({ 0, 0, 0, 0, 0, 0 }, 0), "E A D G B E")) << "no reference at 440";
	EXPECT_TRUE(Is(NotesWithReference({ -1, -1, -1, -1, -1, -1 }, 20), "Eb Ab C# F# Bb Eb: A445")) << "reference above 440";
}

TEST(TuningLabelPolicy, TooSmallBuffer) {
	std::array<char, 8> small{};
	const bool fitted = TuningLabelPolicy::FormatNotes(std::array<int, 6>{}, false, small);

	EXPECT_FALSE(fitted) << "too small a buffer";
	EXPECT_STREQ(small.data(), "") << "too small a buffer stays empty";
}

TEST(TuningLabelPolicy, FormatCapo) {
	EXPECT_TRUE(Is(Capo(1), "Capo 1st Fret")) << "capo 1";
	EXPECT_TRUE(Is(Capo(2), "Capo 2nd Fret")) << "capo 2";
	EXPECT_TRUE(Is(Capo(3), "Capo 3rd Fret")) << "capo 3";
	EXPECT_TRUE(Is(Capo(4), "Capo 4th Fret")) << "capo 4";
	EXPECT_TRUE(Is(Capo(11), "Capo 11th Fret")) << "capo 11";
	EXPECT_TRUE(Is(Capo(12), "Capo 12th Fret")) << "capo 12";
	EXPECT_TRUE(Is(Capo(21), "Capo 21st Fret")) << "capo 21";
	EXPECT_FALSE(Capo(0).ok) << "no capo";
	EXPECT_FALSE(Capo(25).ok) << "capo past the neck";
}

TEST(TuningLabelPolicy, FormatTuningWithCapo) {
	EXPECT_TRUE(Is(TuningWithCapo("E STANDARD", 2), "E STANDARD | Capo 2")) << "named tuning with capo";
	EXPECT_TRUE(Is(TuningWithCapo("Eb STANDARD", 12), "Eb STANDARD | Capo 12")) << "a two-digit capo still fits";
	EXPECT_TRUE(Is(TuningWithCapo("DROP C# STAN", 2), "DROP C# STAN | Capo 2")) << "exactly the box width";
	EXPECT_TRUE(Is(TuningWithCapo("DROP C# STAND", 2), "Capo 2nd Fret")) << "one past the box width gives the capo alone";
	EXPECT_TRUE(Is(TuningWithCapo("Eb Bb Eb Ab Bb Eb", 3), "Capo 3rd Fret")) << "note names are too long for the box";
	EXPECT_TRUE(Is(TuningWithCapo("", 2), "Capo 2nd Fret")) << "no tuning text gives the capo alone";
	EXPECT_TRUE(Is(TuningWithCapo("E STANDARD | Capo 2", 4), "E STANDARD | Capo 4")) << "an earlier capo label is not repeated";
	EXPECT_TRUE(Is(TuningWithCapo(std::string(TuningLabelPolicy::kLabelCapacity, 'x'), 5), "Capo 5th Fret"))
		<< "a tuning too long to fit gives the capo alone";
	EXPECT_FALSE(TuningWithCapo("E Standard", 0).ok) << "no capo with a tuning";
}
