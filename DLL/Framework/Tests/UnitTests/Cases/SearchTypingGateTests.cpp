#include "Framework/SearchTypingGate.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>
#include <vector>

namespace {
	using namespace std::chrono_literals;

	// Key positions on a US layout.
	constexpr std::uint32_t kScanS = 0x1F;
	constexpr std::uint32_t kScanT = 0x14;
	constexpr std::uint32_t kScanN = 0x31;

	Framework::KeyEvent Key(std::uint32_t virtualKey, std::uint32_t scanCode, bool control = false, bool shift = false,
		bool alt = false) {
		Framework::KeyEvent key;
		key.virtualKey = virtualKey;
		key.scanCode = scanCode;
		key.control = control;
		key.shift = shift;
		key.alt = alt;
		return key;
	}

	Framework::KeyEvent Press(std::uint32_t virtualKey, std::uint32_t scanCode, bool repeat = false) {
		Framework::KeyEvent key = Key(virtualKey, scanCode);
		key.edge = Framework::KeyEdge::Down;
		key.repeat = repeat;
		return key;
	}
}

TEST(SearchTypingGate, TypedPositionsAreTheGamesDirectInputKeys) {
	std::vector<std::uint32_t> typed;
	for (std::uint32_t scanCode = 0; scanCode < 0x100; ++scanCode) {
		if (SearchTypingGate::IsSearchScanCode(scanCode))
			typed.push_back(scanCode);
	}

	// Digits row 1-0, Backspace, Q-P, A-L, Z-M row and Space; Minus, Equals, Tab, brackets, punctuation and
	// Enter are not typed.
	std::vector<std::uint32_t> expected;
	for (std::uint32_t scanCode : { 0x0Eu, 0x39u })
		expected.push_back(scanCode);
	for (std::uint32_t scanCode = 0x02; scanCode <= 0x0B; ++scanCode)
		expected.push_back(scanCode);
	for (std::uint32_t scanCode = 0x10; scanCode <= 0x19; ++scanCode)
		expected.push_back(scanCode);
	for (std::uint32_t scanCode = 0x1E; scanCode <= 0x26; ++scanCode)
		expected.push_back(scanCode);
	for (std::uint32_t scanCode = 0x2C; scanCode <= 0x32; ++scanCode)
		expected.push_back(scanCode);
	std::sort(expected.begin(), expected.end());

	EXPECT_EQ(typed, expected);
}

TEST(SearchTypingGate, SwallowsTypedPositionsWhileTheSearchIsOpen) {
	for (std::uint32_t scanCode : { 0x02u, 0x0Bu, 0x0Eu, 0x10u, 0x19u, 0x1Eu, 0x26u, 0x2Cu, 0x32u, 0x39u })
		EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('X', scanCode))) << scanCode;

	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', kScanS, false, true))) << "Shift still types";
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', kScanS, true, false, true))) << "AltGr types a letter";
}

TEST(SearchTypingGate, FollowsThePositionNotTheKeyLabel) {
	// AZERTY: the key at the M position is labelled comma, and the key labelled A sits where Q is.
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key(0xBC, 0x32))) << "comma on the M position";
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('A', 0x10)));

	// US layout: the semicolon and comma positions are beside L and M, and the game does not type them.
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key(0xBA, 0x27))) << "semicolon is not typed";
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key(0xBC, 0x33))) << "US comma is not typed";
}

TEST(SearchTypingGate, LetsOtherKeysAndChordsThrough) {
	// F1, F9, Insert, Home, Tab, the arrows, Escape, Enter and the keypad are not typed into the search box.
	for (std::uint32_t scanCode : { 0x3Bu, 0x43u, 0x0Fu, 0x01u, 0x1Cu, 0x4Bu, 0x52u, 0x47u, 0x37u, 0x0Cu, 0x1Au })
		EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('X', scanCode))) << scanCode;

	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', kScanS, true)));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', kScanS, false, false, true)));
}

TEST(SearchTypingGate, NeverSwallowsSyntheticOrExtendedKeys) {
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', 0))) << "GuitarSpeak posts scan code 0";

	Framework::KeyEvent extended = Key(0x25, 0x4B);
	extended.extended = true;
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, extended)) << "an extended key at a typed position";

	extended = Key('S', kScanS);
	extended.extended = true;
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, extended));
}

TEST(SearchTypingGate, OpenNeedsTheSearchByteAndTheActiveScreenState) {
	EXPECT_TRUE(SearchTypingGate::IsSearchOpen(1, 0x12));
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(0, 0x12)) << "search closed";
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(1, 0x11)) << "a stale byte on a screen that is not active";
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(1, 0)) << "a screen being torn down";
}

TEST(SearchTypingGate, ReadsBothFieldsFromAScreen) {
	std::array<unsigned char, 0x200> screen{};
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(screen.data()));

	screen[SearchTypingGate::kSearchModeOffset] = 1;
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(screen.data())) << "byte set, state still 0";

	screen[SearchTypingGate::kScreenStateOffset] = 0x12;
	EXPECT_TRUE(SearchTypingGate::IsSearchOpen(screen.data()));

	screen[SearchTypingGate::kScreenStateOffset] = 0x13;
	EXPECT_FALSE(SearchTypingGate::IsSearchOpen(screen.data())) << "state changed under a set byte";
}

TEST(SearchTypingGate, OnlyWhileARecentReportSaysTheSearchIsOpen) {
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(false, 16ms, Key('S', kScanS)));
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, SearchTypingGate::kReportLifetime, Key('S', kScanS)));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, SearchTypingGate::kReportLifetime + 1ms, Key('S', kScanS)));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, -1ms, Key('S', kScanS)));
}

TEST(SearchTypingGate, ReportStaysFreshThroughASlowTick) {
	const auto longerThanAReport = SearchTypingGate::kReportLifetime + 50ms;

	SearchTypingGate::BeginTick(true);
	std::this_thread::sleep_for(longerThanAReport);
	EXPECT_TRUE(SearchTypingGate::SwallowsKeyNow(Key('S', kScanS))) << "while the Tick runs";

	SearchTypingGate::EndTick();
	EXPECT_TRUE(SearchTypingGate::SwallowsKeyNow(Key('S', kScanS))) << "right after the slow Tick";

	std::this_thread::sleep_for(longerThanAReport);
	EXPECT_FALSE(SearchTypingGate::SwallowsKeyNow(Key('S', kScanS))) << "once the Ticks stop";

	SearchTypingGate::Report(false);
}

TEST(TypedKeyFilter, RepeatsAndReleaseFollowATypedPress) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T', kScanT), true));
	EXPECT_TRUE(filter.Swallows(Press('T', kScanT, true), false)) << "auto-repeat after the search closed";
	EXPECT_TRUE(filter.Swallows(Key('T', kScanT), false)) << "release after the search closed";

	EXPECT_FALSE(filter.Swallows(Press('T', kScanT), false)) << "the next press is a hotkey again";
	EXPECT_FALSE(filter.Swallows(Key('T', kScanT), false));
}

TEST(TypedKeyFilter, AMissedReleaseDoesNotBlockTheNextPress) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T', kScanT), true));
	EXPECT_FALSE(filter.Swallows(Press('T', kScanT), false));
	EXPECT_FALSE(filter.Swallows(Key('T', kScanT), false));
}

TEST(TypedKeyFilter, KeysAreTrackedSeparately) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T', kScanT), true));
	EXPECT_FALSE(filter.Swallows(Key('N', kScanN), false));
	EXPECT_TRUE(filter.Swallows(Key('T', kScanT), false));
}
