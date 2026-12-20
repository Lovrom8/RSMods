#include "NonStopPlayLengthPolicy.hpp"

#include <climits>
#include <cstdint>

using NonStopPlayLengthPolicy::Mode;
using NonStopPlayLengthPolicy::ParseMode;
using NonStopPlayLengthPolicy::SessionSeconds;

TEST(NonStopPlayLengthPolicy, ParseMode) {
	EXPECT_EQ(ParseMode("off"), Mode::Game) << "off keeps the game's own length";
	EXPECT_EQ(ParseMode("custom"), Mode::Custom);
	EXPECT_EQ(ParseMode("no limit"), Mode::NoLimit);
	EXPECT_EQ(ParseMode(""), Mode::Game) << "a missing value keeps the game's own length";
	EXPECT_EQ(ParseMode("unlimited"), Mode::Game) << "an unknown value keeps the game's own length";
}

TEST(NonStopPlayLengthPolicy, HoursAndMinutesBecomeSeconds) {
	EXPECT_EQ(SessionSeconds(Mode::Custom, 0, 15), 15u * 60u) << "minutes only";
	EXPECT_EQ(SessionSeconds(Mode::Custom, 2, 0), 2u * 60u * 60u) << "two hours, past the game's 90 minute limit";
	EXPECT_EQ(SessionSeconds(Mode::Custom, 1, 30), 90u * 60u) << "hours and minutes add up";
	EXPECT_EQ(SessionSeconds(Mode::Custom, 6, 0), 6u * 60u * 60u);
	EXPECT_EQ(SessionSeconds(Mode::Custom, 0, 150), 150u * 60u) << "minutes past an hour still count";
}

TEST(NonStopPlayLengthPolicy, CustomLengthIsClamped) {
	EXPECT_EQ(SessionSeconds(Mode::Custom, 0, 0), 60u) << "zero would end every session at once";
	EXPECT_EQ(SessionSeconds(Mode::Custom, -1, -5), 60u);
	EXPECT_EQ(SessionSeconds(Mode::Custom, 30, 0), 24u * 60u * 60u) << "capped at 24 hours";
	EXPECT_EQ(SessionSeconds(Mode::Custom, INT_MAX, INT_MAX), 24u * 60u * 60u) << "no overflow on huge values";
}

TEST(NonStopPlayLengthPolicy, NoLimitNeverRunsOut) {
	const std::uint32_t seconds = SessionSeconds(Mode::NoLimit, 0, 15);
	EXPECT_EQ(seconds, NonStopPlayLengthPolicy::kNoLimitSeconds) << "the custom length is ignored";

	// The game loads the length as a signed int and only corrects negative values, so it must stay positive.
	EXPECT_GT(static_cast<std::int32_t>(seconds), 0);
	constexpr double kFiftyYears = 50.0 * 365.0 * 24.0 * 60.0 * 60.0;
	EXPECT_GT(static_cast<double>(static_cast<std::int32_t>(seconds)), kFiftyYears)
		<< "decades of play before the time check could pass";
}
