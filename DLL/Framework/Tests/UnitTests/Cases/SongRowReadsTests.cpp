// Reading and comparing a song row's strings, laid out in a fake game.

#include "GameReads/SongRowReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <string>

using namespace SongRowReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kStringA = 0x20000000;
	constexpr Address kStringB = 0x20001000;
	constexpr Address kStringC = 0x20002000;
	constexpr Address kBuffer = 0x30000000;
}

TEST(SongRowReads, ReadTextHandlesBothStringLayouts) {
	FakeGameMemory game;
	game.PutString(kStringA, "Short", kBuffer);
	game.PutString(kStringB, "Long enough to need its own buffer", kBuffer);

	EXPECT_EQ(ReadText(game, kStringA).View(), "Short");
	EXPECT_EQ(ReadText(game, kStringB).View(), "Long enough to need its own buffer");
}

TEST(SongRowReads, ReadTextIsEmptyWhenTheStringIsUnusable) {
	FakeGameMemory game;
	EXPECT_EQ(ReadText(game, kStringA).length, 0u) << "nothing there";

	game.PutString(kStringA, std::string(kMaxText, 'x'), kBuffer);
	EXPECT_EQ(ReadText(game, kStringA).length, 0u) << "one character too long";

	game.PutString(kStringB, std::string(kMaxText - 1, 'x'), kBuffer);
	EXPECT_EQ(ReadText(game, kStringB).length, kMaxText - 1) << "the longest that fits";

	game.Put(kStringC, EngineStringReads::Header{ kStringC + 0x100, {}, kStringC + 0x80, kStringC + 0x200 });
	EXPECT_EQ(ReadText(game, kStringC).length, 0u) << "finish before start";

	game.Put(kStringC, EngineStringReads::Header{ kStringC + 0x100, {}, kStringC + 0x120, kStringC + 0x200 });
	EXPECT_EQ(ReadText(game, kStringC).length, 0u) << "a freed buffer";
}

TEST(SongRowReads, CompareTextIgnoresAsciiCase) {
	EXPECT_EQ(CompareText("Greatest Hits", "GREATEST hits"), 0);
	EXPECT_LT(CompareText("Absolution", "showbiz"), 0);
	EXPECT_GT(CompareText("Showbiz", "absolution"), 0);
	EXPECT_LT(CompareText("Hits", "Hits II"), 0) << "a prefix comes first";
	EXPECT_LT(CompareText("", "a"), 0);
}
