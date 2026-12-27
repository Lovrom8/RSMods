#include "Framework/SearchTypingGate.hpp"

#include <chrono>
#include <thread>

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

	Framework::KeyEvent Press(std::uint32_t virtualKey, bool repeat = false) {
		Framework::KeyEvent key = Key(virtualKey);
		key.edge = Framework::KeyEdge::Down;
		key.repeat = repeat;
		return key;
	}
}

TEST(SearchTypingGate, SwallowsTextKeysWhileTheSearchIsOpen) {
	for (std::uint32_t key : { 0x41u, 0x53u, 0x5Au, 0x30u, 0x39u, 0x60u, 0x69u, 0xBAu, 0xC0u, 0xDBu, 0xDFu, 0xE2u })
		EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key(key))) << key;

	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', false, true)));
	EXPECT_TRUE(SearchTypingGate::SwallowsKey(true, 16ms, Key('S', true, false, true))) << "AltGr types a letter";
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

TEST(SearchTypingGate, ReportStaysFreshThroughASlowTick) {
	const auto longerThanAReport = SearchTypingGate::kReportLifetime + 50ms;

	SearchTypingGate::BeginTick(true);
	std::this_thread::sleep_for(longerThanAReport);
	EXPECT_TRUE(SearchTypingGate::SwallowsKeyNow(Key('S'))) << "while the Tick runs";

	SearchTypingGate::EndTick();
	EXPECT_TRUE(SearchTypingGate::SwallowsKeyNow(Key('S'))) << "right after the slow Tick";

	std::this_thread::sleep_for(longerThanAReport);
	EXPECT_FALSE(SearchTypingGate::SwallowsKeyNow(Key('S'))) << "once the Ticks stop";

	SearchTypingGate::Report(false);
}

TEST(TypedKeyFilter, RepeatsAndReleaseFollowATypedPress) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T'), true));
	EXPECT_TRUE(filter.Swallows(Press('T', true), false)) << "auto-repeat after the search closed";
	EXPECT_TRUE(filter.Swallows(Key('T'), false)) << "release after the search closed";

	EXPECT_FALSE(filter.Swallows(Press('T'), false)) << "the next press is a hotkey again";
	EXPECT_FALSE(filter.Swallows(Key('T'), false));
}

TEST(TypedKeyFilter, AMissedReleaseDoesNotBlockTheNextPress) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T'), true));
	EXPECT_FALSE(filter.Swallows(Press('T'), false));
	EXPECT_FALSE(filter.Swallows(Key('T'), false));
}

TEST(TypedKeyFilter, KeysAreTrackedSeparately) {
	SearchTypingGate::TypedKeyFilter filter;

	EXPECT_TRUE(filter.Swallows(Press('T'), true));
	EXPECT_FALSE(filter.Swallows(Key('N'), false));
	EXPECT_TRUE(filter.Swallows(Key('T'), false));
}
