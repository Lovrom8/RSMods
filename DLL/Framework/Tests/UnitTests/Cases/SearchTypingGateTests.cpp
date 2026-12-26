#include "Framework/SearchTypingGate.hpp"

#include <chrono>

namespace {
	using namespace std::chrono_literals;

	Framework::KeyEvent Key(std::uint32_t virtualKey, bool control = false, bool shift = false, bool alt = false) {
		Framework::KeyEvent key;
		key.virtualKey = virtualKey;
		key.control = control;
		key.shift = shift;
		key.alt = alt;
		return key;
	}
}

TEST(SearchTypingGate, SwallowsTextKeysWhileTheSearchIsOpen) {
	for (std::uint32_t key : { 0x41u, 0x53u, 0x5Au, 0x30u, 0x39u, 0x60u, 0x69u, 0xBAu, 0xC0u, 0xDBu, 0xDFu, 0xE2u })
		EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key(key))) << key;

	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', false, true)));
}

TEST(SearchTypingGate, LetsOtherKeysAndCombinationsThrough) {
	// F1, F9, Insert, Home, Tab, the arrows and Escape are not typed into the search box.
	for (std::uint32_t key : { 0x70u, 0x78u, 0x2Du, 0x24u, 0x09u, 0x25u, 0x28u, 0x1Bu })
		EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key(key))) << key;

	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', true)));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', false, false, true)));
}

TEST(SearchTypingGate, OnlyWhileARecentReportSaysTheSearchIsOpen) {
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(false, 16ms, Key('S')));
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, SearchTypingGate::kReportLifetime, Key('S')));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, SearchTypingGate::kReportLifetime + 1ms, Key('S')));
	EXPECT_FALSE(SearchTypingGate::SwallowsKey(true, -1ms, Key('S')));
}
