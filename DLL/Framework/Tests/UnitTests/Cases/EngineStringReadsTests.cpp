// Finding and copying the game's strings, laid out in a fake game.

#include "GameReads/EngineStringReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <array>
#include <string>

using namespace EngineStringReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kString = 0x20000000;
	constexpr Address kBuffer = 0x30000000;

	std::optional<std::string> ReadCopy(const FakeGameMemory& game, size_t capacity = 64) {
		std::string buffer(capacity, '#');
		const auto text = Read(game, kString, buffer);
		return text ? std::optional<std::string>(*text) : std::nullopt;
	}
}

TEST(EngineStringReads, ReadsShortTextFromTheStringItself) {
	FakeGameMemory game;
	game.PutString(kString, "123456789012345", kBuffer);

	const auto text = Locate(game, kString);
	ASSERT_TRUE(text);
	EXPECT_EQ(text->start, kString);
	EXPECT_EQ(text->length, 15u);
	EXPECT_EQ(ReadCopy(game), "123456789012345");
}

TEST(EngineStringReads, ReadsLongTextFromItsBuffer) {
	FakeGameMemory game;
	game.PutString(kString, "1234567890123456", kBuffer);

	const auto text = Locate(game, kString);
	ASSERT_TRUE(text);
	EXPECT_EQ(text->start, kBuffer);
	EXPECT_EQ(ReadCopy(game), "1234567890123456");
}

TEST(EngineStringReads, EmptyTextIsReadable) {
	FakeGameMemory game;
	game.PutString(kString, "", kBuffer);

	EXPECT_EQ(ReadCopy(game), "");
}

TEST(EngineStringReads, TextMustFitWithItsTerminator) {
	FakeGameMemory game;
	game.PutString(kString, "Drop D", kBuffer);

	std::array<char, 7> exact;
	exact.fill('#');
	EXPECT_EQ(Read(game, kString, exact), "Drop D");
	EXPECT_EQ(exact.back(), '\0');

	EXPECT_FALSE(ReadCopy(game, 6));
	EXPECT_FALSE(ReadCopy(game, 0));
}

TEST(EngineStringReads, RefusesStringsItCannotTrust) {
	FakeGameMemory game;
	EXPECT_FALSE(Locate(game, 0)) << "no string";
	EXPECT_FALSE(Locate(game, kString)) << "nothing there";

	game.Put(kString, Header{});
	EXPECT_FALSE(Locate(game, kString)) << "no text pointer";

	game.Put(kString, Header{ kBuffer, {}, kBuffer - 1, kBuffer + 0x20 });
	EXPECT_FALSE(Locate(game, kString)) << "finish before start";

	game.Put(kString, Header{ kBuffer, {}, kBuffer + 0x20, kBuffer + 0x10 });
	EXPECT_FALSE(Locate(game, kString)) << "finish past the buffer";

	game.Put(kString, Header{ 0, {}, kString + 0x11, kString + 0x10 });
	EXPECT_FALSE(Locate(game, kString)) << "finish past the string itself";
}

TEST(EngineStringReads, AFreedBufferIsNotText) {
	FakeGameMemory game;
	game.PutString(kString, "Long enough to need its own buffer", kBuffer);
	game.Erase(kBuffer, 0x40);

	EXPECT_TRUE(Locate(game, kString));
	EXPECT_FALSE(ReadCopy(game));
}
