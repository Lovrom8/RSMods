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
	constexpr Address kNames = 0x54000000;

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

	void PutSetting(FakeGameMemory& game, int number, const SettingNode& node, std::uint32_t type) {
		const Address description = NodeAt(number) + 0x40;
		SettingNode placed = node;
		placed.description = description;
		game.Put(NodeAt(number), placed);
		game.Put(description + 0x50, type);
	}

	FakeGameMemory GameWithObject() {
		FakeGameMemory game;
		game.PutPointer(kObject + 0x5C, kKind);
		game.Put(kObject + 0xD8, std::uint32_t{ 8 });
		PutText(game, kKind + 0x18, "MeshGuitarNumber1", kLongText);
		game.PutPointer(kKind + 0x40, NodeAt(0));
		PutSetting(game, 0, { 0, 0, NodeAt(1), NodeAt(2), 50, 0 }, kPointType);
		PutSetting(game, 1, { 0, 0, 0, 0, 20, 0 }, kFloatType);
		PutSetting(game, 2, { 0, 0, 0, 0, 0x90000000, 0 }, kPointType);
		return game;
	}

	Address NameAt(int number) {
		return kNames + 0x1000 + static_cast<Address>(number) * 0x100;
	}

	void PutName(FakeGameMemory& game, int number, Address left, Address right, const std::string& name, std::uint32_t id) {
		SettingNameNode node{};
		node.left = left;
		node.right = right;
		node.id = id;
		game.Put(NameAt(number), node);
		PutText(game, NameAt(number) + 0x10, name, name.size() < 16 ? 0 : NameAt(number) + 0x80);
	}

	FakeGameMemory GameWithNames() {
		FakeGameMemory game;
		game.PutPointer(kNames + 0xA8, NameAt(0));
		PutName(game, 0, NameAt(1), NameAt(2), "Position", 0x90000000);
		PutName(game, 1, 0, 0, "InstancingExtraOffset", 7);
		PutName(game, 2, 0, 0, "Scale", 20);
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

TEST(ObjectReads, FindsTheIdOfASettingName) {
	const auto game = GameWithNames();
	EXPECT_EQ(FindSettingId(game, kNames, "Position"), 0x90000000u);
	EXPECT_EQ(FindSettingId(game, kNames, "InstancingExtraOffset"), 7u);
	EXPECT_EQ(FindSettingId(game, kNames, "Scale"), 20u);
	EXPECT_FALSE(FindSettingId(game, kNames, "Pos"));
	EXPECT_FALSE(FindSettingId(FakeGameMemory{}, kNames, "Scale"));
}

TEST(ObjectReads, FindsASettingById) {
	const auto game = GameWithObject();
	const auto scale = FindSetting(game, kObject, 20);
	ASSERT_TRUE(scale);
	EXPECT_EQ(scale->type, kFloatType);
	EXPECT_EQ(scale->description, NodeAt(1) + 0x40);
	EXPECT_TRUE(FindSetting(game, kObject, 0x90000000));
	EXPECT_FALSE(FindSetting(game, kObject, 21));
}

TEST(ObjectReads, ABrokenTreeEnds) {
	auto game = GameWithObject();
	PutSetting(game, 1, { 0, 0, NodeAt(1), NodeAt(1), 20, 0 }, kFloatType);
	EXPECT_FALSE(FindSetting(game, kObject, 5));

	auto names = GameWithNames();
	PutName(names, 2, NameAt(2), NameAt(2), "Scale", 20);
	EXPECT_FALSE(FindSettingId(names, kNames, "Zoom"));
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
