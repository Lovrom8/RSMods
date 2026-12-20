#include "NonStopPlayLengthPolicy.hpp"

#include <cstdint>
#include <string>
#include <vector>

using namespace NonStopPlayLengthPolicy;

namespace {
	std::vector<std::uint32_t> Minutes(const std::vector<Option>& options) {
		std::vector<std::uint32_t> out;
		for (const Option& option : options)
			out.push_back(option.IsNoLimit() ? 0 : option.Minutes());
		return out;
	}
}

TEST(NonStopPlayLengthPolicy, GameOptionsMatchTheGame) {
	const auto options = ParseOptions(kGameOptions);
	ASSERT_EQ(options.size(), 18u) << "the game's slider has 18 notches";
	for (std::size_t i = 0; i < options.size(); ++i) {
		EXPECT_EQ(options[i].seconds, NotchStandIn(i)) << "notch " << i << " keeps the game's own length";
		EXPECT_EQ(LabelFor(options[i]), LabelKind::Minutes);
	}
}

TEST(NonStopPlayLengthPolicy, ParsesMinutesAndZeroAsNoLimit) {
	const auto options = ParseOptions(" 0, 360 ,15, 120, 90");
	EXPECT_EQ(Minutes(options), (std::vector<std::uint32_t>{ 15, 90, 120, 360, 0 })) << "sorted, no limit last";
	EXPECT_TRUE(options.back().IsNoLimit());
	EXPECT_EQ(options.back().seconds, kNoLimitSeconds);
}

TEST(NonStopPlayLengthPolicy, DropsInvalidEntries) {
	EXPECT_EQ(Minutes(ParseOptions("abc, -5, 30, 99999, 1441, 2h, 1 5, no limit, , 45, 30")),
		(std::vector<std::uint32_t>{ 30, 45 })) << "only whole minutes from 1 to 24 hours, or 0";
	EXPECT_TRUE(ParseOptions("").empty()) << "empty means the game's own choices";
	EXPECT_TRUE(ParseOptions("nonsense").empty());
	EXPECT_EQ(Minutes(ParseOptions("1440")), (std::vector<std::uint32_t>{ 1440 })) << "24 hours is the longest length";
	EXPECT_EQ(Minutes(ParseOptions("0, 0")), (std::vector<std::uint32_t>{ 0 })) << "no limit is listed once";
}

TEST(NonStopPlayLengthPolicy, CapsTheNumberOfOptions) {
	std::string many;
	for (int minutes = 1; minutes <= 40; ++minutes)
		many += std::to_string(minutes) + ",";
	many += "0";

	const auto options = ParseOptions(many);
	EXPECT_EQ(options.size(), kMaxOptions);
	EXPECT_EQ(options.back().Minutes(), 31u) << "the shortest lengths are kept";
}

TEST(NonStopPlayLengthPolicy, Labels) {
	EXPECT_EQ(LabelFor({ 90 * 60 }), LabelKind::Minutes) << "90 keeps the game's '90 MINUTES'";
	EXPECT_EQ(LabelFor({ 60 * 60 }), LabelKind::Minutes) << "one hour stays as the game shows it";
	EXPECT_EQ(LabelFor({ 150 * 60 }), LabelKind::Minutes) << "uneven lengths stay in minutes";
	EXPECT_EQ(LabelFor({ 120 * 60 }), LabelKind::Hours);
	EXPECT_EQ(LiteralLabel({ 120 * 60 }), "2 HOURS");
	EXPECT_EQ(LiteralLabel({ 360 * 60 }), "6 HOURS");
	EXPECT_EQ(LabelFor({ kNoLimitSeconds }), LabelKind::NoLimit);
	EXPECT_EQ(LiteralLabel({ kNoLimitSeconds }), "NO LIMIT");
}

TEST(NonStopPlayLengthPolicy, ClosestOption) {
	const auto options = ParseOptions("15, 60, 120, 0");
	EXPECT_EQ(ClosestOption(options, 60 * 60), 1u) << "an exact match";
	EXPECT_EQ(ClosestOption(options, kNoLimitSeconds), 3u) << "no limit finds itself";
	EXPECT_EQ(ClosestOption(options, 50 * 60), 1u) << "a length no longer listed lands on the nearest";
	EXPECT_EQ(ClosestOption(options, 5 * 60), 0u);
	EXPECT_EQ(ClosestOption(options, 3 * 60 * 60), 2u) << "three hours is nearer two hours than no limit";
}

TEST(NonStopPlayLengthPolicy, NotchStandInsRoundTripThroughTheGame) {
	for (std::size_t index = 0; index < kMaxOptions; ++index) {
		const std::uint32_t standIn = NotchStandIn(index);
		EXPECT_EQ(NotchFromStandIn(standIn), index);
		// The game's own conversion from a saved length to a notch.
		EXPECT_EQ((standIn / 60 - 5) / 5, index) << "the menu build lands on notch " << index;
	}
	EXPECT_EQ(NotchFromStandIn(0), 0u) << "a zero stand-in can't underflow";
}

TEST(NonStopPlayLengthPolicy, NoLimitNeverRunsOut) {
	// The game loads the length as a signed int and only corrects negative values, so it must stay positive.
	EXPECT_GT(static_cast<std::int32_t>(kNoLimitSeconds), 0);
	constexpr double kFiftyYears = 50.0 * 365.0 * 24.0 * 60.0 * 60.0;
	EXPECT_GT(static_cast<double>(static_cast<std::int32_t>(kNoLimitSeconds)), kFiftyYears);
}
