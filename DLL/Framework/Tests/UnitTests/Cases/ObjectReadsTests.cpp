// An object's kind and settings, read from a fake game.
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "GameReads/ObjectReads.hpp"

using namespace ObjectReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kObject = 0x50000000;
	constexpr Address kKind = 0x51000000;
	constexpr Address kNodes = 0x52000000;
	constexpr Address kLongText = 0x53000000;

	void PutText(FakeGameMemory& game, Address at, const std::string& text, Address elsewhere = 0) {
		const Address start = elsewhere != 0 ? elsewhere : at;
		const auto end = static_cast<Address>(start + text.size());
		game.PutBytes(at, std::vector<char>(0x18).data(), 0x18);
		game.PutBytes(start, text.c_str(), text.size() + 1);
		if (elsewhere != 0)
			game.PutPointer(at, elsewhere);
		game.PutPointer(at + 0x10, end);
		game.PutPointer(at + 0x14, elsewhere != 0 ? end + 8 : at + 0x10);
	}

	Address NodeAt(int number) {
		return kNodes + static_cast<Address>(number) * 0x100;
	}

	void PutSetting(FakeGameMemory& game, int number, const SettingNode& node, const std::string& name, std::uint32_t type) {
		const Address description = NodeAt(number) + 0x40;
		SettingNode placed = node;
		placed.description = description;
		game.Put(NodeAt(number), placed);
		PutText(game, description + 0x20, name);
		game.Put(description + 0x50, type);
	}

	FakeGameMemory GameWithObject() {
		FakeGameMemory game;
		game.PutPointer(kObject + 0x5C, kKind);
		game.Put(kObject + 0xD8, std::uint32_t{ 8 });
		PutText(game, kKind + 0x18, "MeshGuitarNumber1", kLongText);
		game.PutPointer(kKind + 0x40, NodeAt(0));
		PutSetting(game, 0, { 0, 0, NodeAt(1), NodeAt(2), 50, 0 }, "Rotation", kPointType);
		PutSetting(game, 1, { 0, 0, 0, 0, 20, 0 }, "Scale", kFloatType);
		PutSetting(game, 2, { 0, 0, 0, 0, 0x90000000, 0 }, "Position", kPointType);
		return game;
	}
}

TEST(ObjectReads, ReadsTheKindsName) {
	const auto name = KindName(GameWithObject(), kObject);
	ASSERT_TRUE(name);
	EXPECT_STREQ(name->data(), "MeshGuitarNumber1");
}

TEST(ObjectReads, RefusesANameThatDoesNotFit) {
	auto game = GameWithObject();
	PutText(game, kKind + 0x18, std::string(64, 'x'), kLongText);
	EXPECT_FALSE(KindName(game, kObject));

	game.PutPointer(kKind + 0x18 + 0x10, kLongText - 1);
	EXPECT_FALSE(KindName(game, kObject));
}

TEST(ObjectReads, FindsASettingByNameAndThenById) {
	const auto game = GameWithObject();
	EXPECT_EQ(FindSettingId(game, kObject, "Position"), 0x90000000u);
	EXPECT_EQ(FindSettingId(game, kObject, "Scale"), 20u);
	EXPECT_FALSE(FindSettingId(game, kObject, "Pos"));

	const auto scale = FindSetting(game, kObject, 20);
	ASSERT_TRUE(scale);
	EXPECT_EQ(scale->type, kFloatType);
	EXPECT_EQ(scale->description, NodeAt(1) + 0x40);
	EXPECT_TRUE(FindSetting(game, kObject, 0x90000000));
	EXPECT_FALSE(FindSetting(game, kObject, 21));
}

TEST(ObjectReads, ABrokenTreeEnds) {
	auto game = GameWithObject();
	PutSetting(game, 1, { 0, 0, NodeAt(1), NodeAt(1), 20, 0 }, "Scale", kFloatType);
	EXPECT_FALSE(FindSettingId(game, kObject, "Missing"));
	EXPECT_FALSE(FindSetting(game, kObject, 5));
}

TEST(ObjectReads, KnowsWhatTheGameMovesAndDrawsItself) {
	auto game = GameWithObject();
	auto traits = Traits(game, kObject);
	EXPECT_TRUE(traits && !traits->moving && !traits->inBatch);

	game.Put(kObject + 0xD8, std::uint32_t{ 9 });
	traits = Traits(game, kObject);
	EXPECT_TRUE(traits && traits->moving && !traits->inBatch);

	game.Put(kObject + 0xD8, std::uint32_t{ 5 });
	traits = Traits(game, kObject);
	EXPECT_TRUE(traits && traits->moving && traits->inBatch);

	EXPECT_FALSE(Traits(FakeGameMemory{}, kObject));
}
