// The version 1 contract between RSMods' tuning sort and RSXR: registering an adjuster, and what the sort does with the
// sums it hands back.
#include "Mods/TuningSortInterface.hpp"

#include <cstdint>

// Only MSVC knows __cdecl; the portable build compiles this file too.
#if defined(_MSC_VER)
#define TUNING_SORT_TEST_CDECL __cdecl
#else
#define TUNING_SORT_TEST_CDECL
#endif

namespace {
	using namespace TuningSortInterface;
	using TuningSortPolicy::Offsets;

	int g_classifyCalls = 0;
	int g_adjustCalls = 0;

	// RSXR's shape: a tuning flagged as seven-string is moved up by 1000 and 100 times its extra string.
	std::uint32_t TUNING_SORT_TEST_CDECL ClassifySevenString(const void* tuning) {
		++g_classifyCalls;
		return tuning ? *static_cast<const std::uint32_t*>(tuning) : 0;
	}

	std::int32_t TUNING_SORT_TEST_CDECL MoveByKind(std::uint32_t classification, std::int32_t gameSum) {
		++g_adjustCalls;
		return gameSum + 1000 * static_cast<std::int32_t>(classification);
	}

	std::int32_t TUNING_SORT_TEST_CDECL ReturnLow(std::uint32_t, std::int32_t) {
		++g_adjustCalls;
		return 400;
	}

	class SortInterface : public testing::Test {
	protected:
		void SetUp() override {
			g_classifyCalls = 0;
			g_adjustCalls = 0;
		}

		AdjusterRegistry registry;
	};

	// What the sort hook computes for one row, given the game's sum.
	int RowKey(const AdjusterRegistry& registry, const std::uint32_t* tuning, int gameSum, const Offsets& offsets) {
		const std::uint32_t classification = registry.Classify(tuning);
		const int adjustedSum = registry.Adjust(classification, gameSum);
		return TuningSortPolicy::GameOrderKey(&offsets, adjustedSum);
	}
}

TEST_F(SortInterface, RefusesARegistrationBeforeTheEntryIsOurs) {
	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 0);

	registry.SetOwnsEntry();

	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 1);
}

TEST_F(SortInterface, TakesOneAdjusterAndRefusesAnother) {
	registry.SetOwnsEntry();

	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 1);
	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 0);
}

TEST_F(SortInterface, RefusesAWrongVersionOrAMissingFunction) {
	registry.SetOwnsEntry();

	EXPECT_EQ(registry.Register(0, &ClassifySevenString, &MoveByKind), 0);
	EXPECT_EQ(registry.Register(kVersion + 1, &ClassifySevenString, &MoveByKind), 0);
	EXPECT_EQ(registry.Register(kVersion, nullptr, &MoveByKind), 0);
	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, nullptr), 0);

	std::uint32_t sevenString = 1;
	EXPECT_EQ(registry.Classify(&sevenString), 0u) << "a refused registration leaves nothing behind";
	EXPECT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 1) << "and the place is still free";
}

TEST_F(SortInterface, WithoutAnAdjusterARowKeepsTheGameSum) {
	registry.SetOwnsEntry();
	std::uint32_t sevenString = 1;

	EXPECT_EQ(registry.Classify(&sevenString), 0u);
	EXPECT_EQ(registry.Adjust(1, 12), 12);
	EXPECT_EQ(g_classifyCalls, 0);
	EXPECT_EQ(g_adjustCalls, 0);
}

TEST_F(SortInterface, CallsTheAdjusterOncePerRow) {
	registry.SetOwnsEntry();
	ASSERT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 1);
	std::uint32_t sevenString = 1;
	std::uint32_t stock = 0;

	const std::uint32_t moved = registry.Classify(&sevenString);
	EXPECT_EQ(registry.Adjust(moved, 6), 1006);
	EXPECT_EQ(g_classifyCalls, 1);
	EXPECT_EQ(g_adjustCalls, 1);

	const std::uint32_t untouched = registry.Classify(&stock);
	EXPECT_EQ(registry.Adjust(untouched, 6), 6);
	EXPECT_EQ(g_classifyCalls, 2);
	EXPECT_EQ(g_adjustCalls, 1) << "a row classified as 0 is not adjusted";
}

TEST_F(SortInterface, AnAnswerBelowTheStockLimitIsNotAMove) {
	registry.SetOwnsEntry();
	ASSERT_EQ(registry.Register(kVersion, &ClassifySevenString, &ReturnLow), 1);

	EXPECT_EQ(registry.Adjust(1, 12), 12);
	EXPECT_EQ(g_adjustCalls, 1);
}

TEST_F(SortInterface, MovedRowsFollowEveryStockRowInTheAdjustersOrder) {
	registry.SetOwnsEntry();
	ASSERT_EQ(registry.Register(kVersion, &ClassifySevenString, &MoveByKind), 1);

	const Offsets eStandard{ 0, 0, 0, 0, 0, 0 };
	const Offsets twoOctavesDown{ -24, -24, -24, -24, -24, -24 };
	std::uint32_t stock = 0;
	std::uint32_t sevenString = 1;
	std::uint32_t eightString = 2;

	const int stockLow = RowKey(registry, &stock, 0, eStandard);
	const int stockHigh = RowKey(registry, &stock, 144, twoOctavesDown);
	const int seven = RowKey(registry, &sevenString, 0, eStandard);
	const int sevenDropped = RowKey(registry, &sevenString, 144, twoOctavesDown);
	const int eight = RowKey(registry, &eightString, 0, eStandard);

	EXPECT_LT(stockLow, stockHigh);
	EXPECT_LT(stockHigh, seven) << "a stock sum at the top of its range still comes first";
	EXPECT_LT(seven, sevenDropped) << "the adjuster's order inside its kind";
	EXPECT_LT(sevenDropped, eight) << "and between kinds";
}

TEST_F(SortInterface, TheInfoStructHasTheAgreedLayout) {
	EXPECT_EQ(sizeof(RsmodsTuningSortInfo), 16u);
	EXPECT_EQ(kOwnsSortEntry, 1u);
	EXPECT_EQ(kVersion, 1u);
}
