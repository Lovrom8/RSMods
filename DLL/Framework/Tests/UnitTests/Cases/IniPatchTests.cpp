#include "IniPatch.hpp"

#include <string>

using IniPatch::SetValue;
using IniPatch::RemoveValue;

namespace {
	testing::AssertionResult Is(const std::string& actual, const std::string& expected) {
		if (actual == expected)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "expected: [" << expected << "]\n    actual:   [" << actual << "]";
	}
}

TEST(IniPatch, SetValueReplacesExistingKeys) {
	EXPECT_TRUE(Is(SetValue("[Toggle Switches]\nA=on\nB=off\n[Mod Settings]\nB=3\n", "Toggle Switches", "B", "on"),
		"[Toggle Switches]\nA=on\nB=on\n[Mod Settings]\nB=3\n"))
		<< "replaces a value in place, other lines untouched";

	EXPECT_TRUE(Is(SetValue("; header\r\n[Toggle Switches]\r\n;B=old\r\nUnknown = 1\r\nB = off\r\n", "Toggle Switches", "B", "on"),
		"; header\r\n[Toggle Switches]\r\n;B=old\r\nUnknown = 1\r\nB = on\r\n"))
		<< "keeps CRLF, comments, unknown keys and spacing";

	EXPECT_TRUE(Is(SetValue("[toggle switches]\nToggleLoft=off\n", "Toggle Switches", "toggleloft", "on"),
		"[toggle switches]\nToggleLoft=on\n"))
		<< "matches section and key case-insensitively, keeps the file's spelling";

	EXPECT_TRUE(Is(SetValue("[S]\n;K=1\nK=2\n", "S", "K", "3"),
		"[S]\n;K=1\nK=3\n"))
		<< "leaves a commented copy alone";

	EXPECT_TRUE(Is(SetValue("[S]\nK=1\nK=2\n", "S", "K", "3"),
		"[S]\nK=3\nK=3\n"))
		<< "sets every active duplicate";

	EXPECT_TRUE(Is(SetValue("[A]\nK=1\n[B]\nK=1\n", "B", "K", "2"),
		"[A]\nK=1\n[B]\nK=2\n"))
		<< "same key in another section is untouched";
}

TEST(IniPatch, SetValueAddsMissingKeys) {
	EXPECT_TRUE(Is(SetValue("[A]\nX=1\n\n[B]\nY=2\n", "A", "K", "v"),
		"[A]\nX=1\nK=v\n\n[B]\nY=2\n"))
		<< "missing key goes after the section's last key, before the blank line";

	EXPECT_TRUE(Is(SetValue("[A]\nX=1\n; about B\n[B]\n", "A", "K", "v"),
		"[A]\nX=1\nK=v\n; about B\n[B]\n"))
		<< "missing key skips the next section's header comments";

	EXPECT_TRUE(Is(SetValue("[A]\r\nX=1", "A", "K", "v"),
		"[A]\r\nX=1\r\nK=v\r\n"))
		<< "missing key in the last section without a final line break";

	EXPECT_TRUE(Is(SetValue("[A]\n[B]\nY=2\n", "A", "K", "v"),
		"[A]\nK=v\n[B]\nY=2\n"))
		<< "missing key in an empty section goes under its header";

	EXPECT_TRUE(Is(SetValue("[A]\nX=1\n", "B", "K", "v"),
		"[A]\nX=1\n\n[B]\nK=v\n"))
		<< "missing section is appended";

	EXPECT_TRUE(Is(SetValue("", "B", "K", "v"),
		"[B]\nK=v\n"))
		<< "empty file gets the section";

	EXPECT_TRUE(Is(SetValue("[A]\nK=old\n", "A", "K", ""),
		"[A]\nK=\n"))
		<< "empty value is written";
}

TEST(IniPatch, RemoveValue) {
	EXPECT_TRUE(Is(RemoveValue("[S]\nA=1\nK=2\nB=3\n[T]\nK=4\n", "S", "K"),
		"[S]\nA=1\nB=3\n[T]\nK=4\n"))
		<< "removes the key's line, other lines untouched";

	EXPECT_TRUE(Is(RemoveValue("[s]\r\n;K=old\r\nk = 1\r\n[S]\r\nK=2\r\n", "S", "K"),
		"[s]\r\n;K=old\r\n[S]\r\n"))
		<< "removes every active copy in every copy of the section, keeps CRLF and comments";

	EXPECT_TRUE(Is(RemoveValue("[S]\nA=1\nK=2", "S", "K"),
		"[S]\nA=1\n"))
		<< "removes a last line without a line break";

	EXPECT_TRUE(Is(RemoveValue("[S]\nA=1\n", "T", "A"),
		"[S]\nA=1\n"))
		<< "missing key or section leaves the text alone";
}
