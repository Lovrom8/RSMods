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

namespace {
	constexpr std::uintptr_t kEntry = 0x0056D0B0;
	constexpr std::uint32_t kTarget = 0x10002340;

	// The game's entry: its prologue, then the cookie load and the rest the jump leaves alone.
	EntryBytes StockEntry(std::uint32_t cookie = 0x0125B240) {
		return { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x68, 0xA1, static_cast<unsigned char>(cookie),
			static_cast<unsigned char>(cookie >> 8), static_cast<unsigned char>(cookie >> 16),
			static_cast<unsigned char>(cookie >> 24), 0x33, 0xC5, 0x89, 0x45, 0xF8, 0x8B, 0x4D, 0x08, 0x8B, 0x45, 0x0C };
	}

	// RSXR's six byte jump over the prologue.
	EntryBytes JumpEntry(std::uintptr_t entry, std::uint32_t target, unsigned char opcode = 0xE9) {
		EntryBytes bytes = StockEntry();
		const std::uint32_t relative = target - static_cast<std::uint32_t>(entry) - 5;
		bytes[0] = opcode;
		bytes[1] = static_cast<unsigned char>(relative);
		bytes[2] = static_cast<unsigned char>(relative >> 8);
		bytes[3] = static_cast<unsigned char>(relative >> 16);
		bytes[4] = static_cast<unsigned char>(relative >> 24);
		bytes[5] = 0x90;
		return bytes;
	}

	RsxrTuningSortInfo RsxrInfo() {
		return { sizeof(RsxrTuningSortInfo), kVersion, kTarget, 900 };
	}
}

TEST(SortEntry, TheGamesOwnEntryNeedsNoRsxr) {
	EXPECT_EQ(ClassifySortEntry(StockEntry(), kEntry, nullptr), SortEntry::Stock);
}

TEST(SortEntry, RsxrsJumpIsChainedWhenItsExportVouchesForIt) {
	const RsxrTuningSortInfo info = RsxrInfo();

	EXPECT_EQ(ClassifySortEntry(JumpEntry(kEntry, kTarget), kEntry, &info), SortEntry::Chained);
}

TEST(SortEntry, ALearnAndPlayEntryIsClassifiedByTheSameRule) {
	constexpr std::uintptr_t relocated = 0x02B3E860;
	const RsxrTuningSortInfo info = RsxrInfo();
	EntryBytes bytes = JumpEntry(relocated, kTarget);
	bytes[7] = 0x40;
	bytes[8] = 0xC2;
	bytes[9] = 0x02;
	bytes[10] = 0x01;

	EXPECT_EQ(ClassifySortEntry(bytes, relocated, &info), SortEntry::Chained) << "the cookie address is masked";
}

TEST(SortEntry, AJumpNobodyVouchesForStaysUnknown) {
	const EntryBytes jump = JumpEntry(kEntry, kTarget);
	RsxrTuningSortInfo info = RsxrInfo();

	EXPECT_EQ(ClassifySortEntry(jump, kEntry, nullptr), SortEntry::Unknown) << "no export";

	info.size = 12;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown) << "a struct too small for version 1";

	info = RsxrInfo();
	info.version = 2;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown) << "another version";

	info = RsxrInfo();
	info.version = 0;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown);

	info = RsxrInfo();
	info.entryJumpTarget = 0;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown) << "its hook is not installed";
}

TEST(SortEntry, AJumpThatMissesTheDeclaredTargetStaysUnknown) {
	RsxrTuningSortInfo info = RsxrInfo();
	const EntryBytes jump = JumpEntry(kEntry, kTarget);

	info.entryJumpTarget = kTarget + 1;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown) << "one byte past";

	info.entryJumpTarget = kTarget - 1;
	EXPECT_EQ(ClassifySortEntry(jump, kEntry, &info), SortEntry::Unknown) << "one byte before";

	info = RsxrInfo();
	EXPECT_EQ(ClassifySortEntry(jump, kEntry + 1, &info), SortEntry::Unknown) << "the jump is read from another entry";
}

TEST(SortEntry, ALowSumFloorStaysUnknown) {
	RsxrTuningSortInfo info = RsxrInfo();
	info.movedSumFloor = 400;

	EXPECT_EQ(ClassifySortEntry(JumpEntry(kEntry, kTarget), kEntry, &info), SortEntry::Unknown);

	info.movedSumFloor = TuningSortPolicy::kLargestStockSum;
	EXPECT_EQ(ClassifySortEntry(JumpEntry(kEntry, kTarget), kEntry, &info), SortEntry::Chained) << "at the limit is enough";
}

TEST(SortEntry, ACallInsteadOfAJumpStaysUnknown) {
	const RsxrTuningSortInfo info = RsxrInfo();

	EXPECT_EQ(ClassifySortEntry(JumpEntry(kEntry, kTarget, 0xE8), kEntry, &info), SortEntry::Unknown);
}

TEST(SortEntry, ATailThatIsNotTheGamesStaysUnknown) {
	const RsxrTuningSortInfo info = RsxrInfo();

	for (std::size_t i = 6; i < kEntryBytes; ++i) {
		EntryBytes bytes = JumpEntry(kEntry, kTarget);
		bytes[i] ^= 0x01;

		const bool cookieAddress = i >= 7 && i <= 10;
		EXPECT_EQ(ClassifySortEntry(bytes, kEntry, &info), cookieAddress ? SortEntry::Chained : SortEntry::Unknown)
			<< "tail byte " << i;
	}
}

TEST(SortEntry, ChangedPrologueBytesAreNotStock) {
	for (std::size_t i = 0; i < kStockPrologue.size(); ++i) {
		EntryBytes bytes = StockEntry();
		bytes[i] ^= 0x01;

		EXPECT_EQ(ClassifySortEntry(bytes, kEntry, nullptr), SortEntry::Unknown) << "prologue byte " << i;
	}
}

TEST(SortEntry, TheRsxrStructHasTheAgreedLayout) {
	EXPECT_EQ(sizeof(RsxrTuningSortInfo), 16u);
	EXPECT_EQ(offsetof(RsxrTuningSortInfo, entryJumpTarget), 8u);
	EXPECT_EQ(offsetof(RsxrTuningSortInfo, movedSumFloor), 12u);
}
