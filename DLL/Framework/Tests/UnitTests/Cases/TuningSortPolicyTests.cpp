#include "Mods/TuningSortPolicy.hpp"

#include <string>

namespace {
	using TuningSortPolicy::FromTuningFile;
	using TuningSortPolicy::GameOrderKey;
	using TuningSortPolicy::Offsets;

	std::string Definition(const char* name, const Offsets& offsets) {
		std::string strings;
		for (std::size_t i = 0; i < offsets.size(); ++i) {
			strings += (i ? ", " : "") + std::string("\"string") + std::to_string(i) + "\": "
				+ std::to_string(offsets[i]);
		}
		return std::string("\"") + name + "\": { \"UIName\": \"" + name + "\", \"Strings\": { " + strings + " } }";
	}

	std::string TuningFile(const std::string& definitions) {
		return "{ \"Static\": { \"Tuner\": { \"Entries\": [] }, \"TuningDefinitions\": { " + definitions + " } } }";
	}

	// The sum of the absolute offsets, as the game computes it.
	int GameSum(const Offsets& offsets) {
		int sum = 0;
		for (const int offset : offsets)
			sum += offset < 0 ? -offset : offset;
		return sum;
	}

	int Key(const Offsets& offsets) {
		return GameOrderKey(&offsets, GameSum(offsets));
	}

	constexpr Offsets kEStandard{ 0, 0, 0, 0, 0, 0 };
	constexpr Offsets kDropD{ -2, 0, 0, 0, 0, 0 };
	constexpr Offsets kEbStandard{ -1, -1, -1, -1, -1, -1 };
	constexpr Offsets kFStandard{ 1, 1, 1, 1, 1, 1 };
	constexpr Offsets kDadgad{ -2, 0, 0, 0, -2, -2 };
	constexpr Offsets kOpenG{ -2, -2, 0, 0, 0, -2 };
}

TEST(TuningSortPolicy, GameOrderKeepsTheSumFirst) {
	EXPECT_LT(Key(kEStandard), Key(kDropD));
	EXPECT_LT(Key(kDropD), Key(kEbStandard));
	EXPECT_LT(Key(kDadgad), Key(Offsets{ -4, -2, -2, -2, -2, -2 }));
}

TEST(TuningSortPolicy, GameOrderGivesEachTuningItsOwnGroup) {
	EXPECT_NE(Key(kEbStandard), Key(kFStandard));
	EXPECT_NE(Key(kEbStandard), Key(kDadgad));
	EXPECT_NE(Key(kFStandard), Key(kDadgad));
	EXPECT_LT(Key(kEbStandard), Key(kFStandard)) << "a flat string before its sharp twin";
	EXPECT_LT(Key(kFStandard), Key(kDadgad)) << "string by string, lower offset first, like the game's key";
	EXPECT_EQ(Key(kOpenG), Key(Offsets{ -2, -2, 0, 0, 0, -2 }));
}

TEST(TuningSortPolicy, GameOrderKeepsUncodedTuningsInTheirSum) {
	const Offsets extreme{ -12, 0, 0, 0, 0, 0 };
	const int sum = GameSum(extreme);

	EXPECT_EQ(GameOrderKey(&extreme, sum), GameOrderKey(nullptr, sum)) << "too large to code shares the unread place";
	EXPECT_GT(GameOrderKey(nullptr, sum), Key(Offsets{ -11, -1, 0, 0, 0, 0 })) << "last within its sum";
	EXPECT_LT(GameOrderKey(nullptr, sum), Key(Offsets{ -11, -2, 0, 0, 0, 0 })) << "before the next sum";
	EXPECT_EQ(GameOrderKey(nullptr, 1000), TuningSortPolicy::MovedKey(1000)) << "a huge sum can't overflow";
	EXPECT_EQ(GameOrderKey(nullptr, -5), GameOrderKey(nullptr, 0));
}

TEST(TuningSortPolicy, FileOrderFollowsTheFileNotTheNames) {
	const auto order = FromTuningFile(TuningFile(Definition("ZStandard", kFStandard) + ", "
		+ Definition("AStandard", kEStandard)));

	ASSERT_TRUE(order.has_value());
	EXPECT_EQ(order->Size(), 2u);
	EXPECT_LT(order->Key(&kFStandard, 6), order->Key(&kEStandard, 0));
}

TEST(TuningSortPolicy, FileOrderPutsUnlistedTuningsAfterInTheGameOrder) {
	const auto order = FromTuningFile(TuningFile(Definition("DADGAD", kDadgad) + ", "
		+ Definition("EbStandard", kEbStandard)));

	ASSERT_TRUE(order.has_value());
	EXPECT_LT(order->Key(&kDadgad, 6), order->Key(&kEbStandard, 6));
	EXPECT_LT(order->Key(&kEbStandard, 6), order->Key(&kEStandard, 0)) << "listed before unlisted";
	EXPECT_EQ(order->Key(&kOpenG, 6), Key(kOpenG));
	EXPECT_EQ(order->Key(nullptr, 3), GameOrderKey(nullptr, 3));
}

TEST(TuningSortPolicy, FileOrderSkipsDefinitionsWithoutUsableStrings) {
	const std::string broken = "\"NoStrings\": { \"UIName\": \"x\" }, \"Short\": { \"Strings\": { \"string0\": 1 } }, "
		"\"Fraction\": { \"Strings\": { \"string0\": 0.5, \"string1\": 0, \"string2\": 0, \"string3\": 0, "
		"\"string4\": 0, \"string5\": 0 } }";
	const auto order = FromTuningFile(TuningFile(broken + ", " + Definition("EStandard", kEStandard)));

	ASSERT_TRUE(order.has_value());
	EXPECT_EQ(order->Size(), 1u);
}

TEST(TuningSortPolicy, FileOrderGivesNothingForAnUnusableFile) {
	EXPECT_FALSE(FromTuningFile("").has_value());
	EXPECT_FALSE(FromTuningFile("{ not json").has_value());
	EXPECT_FALSE(FromTuningFile("{ \"Static\": {} }").has_value());
	EXPECT_FALSE(FromTuningFile(TuningFile("")).has_value());
}

TEST(TuningSortPolicy, FileOrderStopsAtTheLimit) {
	TuningSortPolicy::Order order;
	for (std::size_t i = 0; i < TuningSortPolicy::kMaxTunings; ++i)
		EXPECT_TRUE(order.Add(Offsets{ static_cast<int>(i), 0, 0, 0, 0, 0 }));

	EXPECT_FALSE(order.Add(kEStandard));
	EXPECT_EQ(order.Size(), TuningSortPolicy::kMaxTunings);
}

TEST(TuningSortPolicy, SumsMovedByRsxrAreNotStock) {
	using TuningSortPolicy::IsStockSum;

	for (const Offsets& offsets : { kEStandard, kDropD, kEbStandard, kFStandard, kDadgad, kOpenG })
		EXPECT_TRUE(IsStockSum(GameSum(offsets)));

	EXPECT_TRUE(IsStockSum(GameSum(Offsets{ -24, -24, -24, -24, -24, -24 }))) << "two octaves down on every string";
	EXPECT_TRUE(IsStockSum(499));
	EXPECT_FALSE(IsStockSum(500));

	// RSXR adds 1000 to a 7-string chart's sum, 2000 to an 8-string one, 3000 and 4000 to 5 and 6-string basses,
	// and a 7th or 8th string offset of up to 100 either way.
	EXPECT_FALSE(IsStockSum(1000));
	EXPECT_FALSE(IsStockSum(1000 - 100));
	EXPECT_FALSE(IsStockSum(2000 + 12));
	EXPECT_FALSE(IsStockSum(3000));
	EXPECT_FALSE(IsStockSum(4000 + 5));
}

// The sums RSXR writes for each kind (kind * 1000 plus extra offsets of -100 to 100), in its order.
constexpr int kRsxrSums[]{ 900, 1000, 1100, 1900, 2000, 2100, 2900, 3000, 3100, 3900, 4000, 4100 };

TEST(TuningSortPolicy, MovedKeysSortAfterEveryStockKey) {
	using TuningSortPolicy::MovedKey;

	const int largestStock = GameOrderKey(nullptr, TuningSortPolicy::kMaxStockSum);
	const int doubleOctaveDown = Key(Offsets{ -24, -24, -24, -24, -24, -24 });

	EXPECT_GT(MovedKey(TuningSortPolicy::kLargestStockSum), largestStock);
	EXPECT_GT(MovedKey(900), doubleOctaveDown) << "two octaves down on every string, sum 144";
	EXPECT_GT(MovedKey(900), Key(kEStandard));
	EXPECT_GT(MovedKey(900), GameOrderKey(nullptr, 499));
}

TEST(TuningSortPolicy, MovedKeysSortAfterTheLargestStockKeyAndEveryFileKey) {
	using TuningSortPolicy::MovedKey;

	const int largestStock = GameOrderKey(nullptr, TuningSortPolicy::kMaxStockSum);
	auto order = FromTuningFile(TuningFile(Definition("EStandard", kEStandard)));
	ASSERT_TRUE(order.has_value());

	EXPECT_GT(MovedKey(900), largestStock);
	EXPECT_GT(MovedKey(900), order->Key(&kEStandard, 0));
	EXPECT_GT(MovedKey(900), order->Key(&kDropD, GameSum(kDropD)));
}

TEST(TuningSortPolicy, StockSumsAbove126ShareTheLastStockPlace) {
	const int largestStock = GameOrderKey(nullptr, TuningSortPolicy::kMaxStockSum);

	EXPECT_EQ(GameOrderKey(nullptr, 127), largestStock);
	EXPECT_EQ(GameOrderKey(nullptr, 499), largestStock);
	EXPECT_LT(largestStock, TuningSortPolicy::MovedKey(TuningSortPolicy::kLargestStockSum));
}

TEST(TuningSortPolicy, MovedKeysKeepRsxrsOrderAndGroups) {
	using TuningSortPolicy::MovedKey;

	for (std::size_t i = 0; i + 1 < std::size(kRsxrSums); ++i)
		EXPECT_LT(MovedKey(kRsxrSums[i]), MovedKey(kRsxrSums[i + 1])) << "different in, different out, in order";

	EXPECT_EQ(MovedKey(2000), MovedKey(2000)) << "equal in, equal out";
	EXPECT_NE(MovedKey(1000), MovedKey(1001));
}

TEST(TuningSortPolicy, MovedKeysClampAtTheTopOfTheBand) {
	using TuningSortPolicy::MovedKey;

	EXPECT_EQ(MovedKey(0x00FFFFFE) + 1, MovedKey(0x00FFFFFF));
	EXPECT_EQ(MovedKey(0x01000000), MovedKey(0x00FFFFFF));
	EXPECT_EQ(MovedKey(INT_MAX), INT_MAX);
	EXPECT_EQ(MovedKey(0x00FFFFFF), INT_MAX);
}

TEST(TuningSortPolicy, MovedRowsNeverJoinAFileOrderGroup) {
	const auto order = FromTuningFile(TuningFile(Definition("EStandard", kEStandard) + ", "
		+ Definition("DropD", kDropD)));
	ASSERT_TRUE(order.has_value());

	// A 7-string row whose six offsets are in the file keeps its moved sum's key, not the file tuning's.
	EXPECT_EQ(order->Key(&kEStandard, 1000), TuningSortPolicy::MovedKey(1000));
	EXPECT_EQ(order->Key(&kDropD, 4042), TuningSortPolicy::MovedKey(4042));
	EXPECT_EQ(order->Key(nullptr, 2000), TuningSortPolicy::MovedKey(2000));

	// A stock row with the same offsets still follows the file.
	EXPECT_LT(order->Key(&kEStandard, 0), 0);
}
