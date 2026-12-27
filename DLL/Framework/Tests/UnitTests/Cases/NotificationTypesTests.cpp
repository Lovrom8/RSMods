#include "Framework/NotificationTypes.hpp"

#include <set>
#include <string_view>
#include <vector>

using namespace Framework::Notification;

namespace {
	using Types = std::vector<Type>;

	template <typename Predicate>
	Types TypesWhere(Predicate matches) {
		Types found;
		for (const TypeInfo& row : kTypes) {
			if (matches(row))
				found.push_back(row.type);
		}

		return found;
	}

	Types WithStyle(uint8_t style) {
		return TypesWhere([style](const TypeInfo& row) { return row.style == style; });
	}

	Types WithAvailability(Availability availability) {
		return TypesWhere([availability](const TypeInfo& row) { return row.availability == availability; });
	}
}

// Row index is the type value minus one, so a lookup is a plain index.
TEST(NotificationTypes, RowsAreInTypeOrder) {
	ASSERT_EQ(kTypes.size(), 24u);

	for (size_t index = 0; index < kTypes.size(); ++index) {
		EXPECT_EQ(static_cast<size_t>(kTypes[index].type), index + 1) << "row " << index << " holds type " << index + 1;
	}
}

// Find answers every row and refuses a value the game has no type for.
TEST(NotificationTypes, FindMatchesTheTable) {
	for (const TypeInfo& row : kTypes) {
		EXPECT_EQ(Find(row.type), &row) << "type " << static_cast<int>(row.type);
	}

	EXPECT_EQ(Find(static_cast<Type>(0)), nullptr) << "type 0 does not exist";
	EXPECT_EQ(Find(static_cast<Type>(0x19)), nullptr) << "the first value past the table does not exist";
	EXPECT_EQ(Find(static_cast<Type>(0xFF)), nullptr) << "a far value does not exist";
}

TEST(NotificationTypes, EveryRowIsNamedAndInRange) {
	std::set<std::string_view> names;
	for (const TypeInfo& row : kTypes) {
		EXPECT_NE(std::string_view(row.className), "") << "type " << static_cast<int>(row.type) << " has a class name";
		EXPECT_LT(row.style, kStyleCount) << "type " << static_cast<int>(row.type) << " style is a valid queue";
		names.insert(row.className);
	}

	// 0x0B and 0x0C are the game's one TunerNotification class.
	EXPECT_EQ(names.size(), kTypes.size() - 1) << "class names are unique except the shared tuner class";
}

// Queue sharing decides what waits behind what, so the groups are pinned.
TEST(NotificationTypes, StyleGroups) {
	EXPECT_EQ(WithStyle(0), (Types{ Type::Basic, Type::SubTitle, Type::SystemSide, Type::Difficulty, Type::LasGuitarSwitch }))
		<< "style 0";
	EXPECT_EQ(WithStyle(5), (Types{ Type::LasSongTitle, Type::LasButtonMessage, Type::LasToneChange })) << "style 5";
	EXPECT_EQ(WithStyle(6), (Types{ Type::Mission, Type::News })) << "style 6";
	EXPECT_EQ(WithStyle(8), (Types{ Type::Help, Type::Tuner, Type::TunerSharpOrFlat })) << "style 8";
	EXPECT_EQ(WithStyle(0x10), (Types{ Type::System })) << "type 0x0A is the only owner of style 0x10";
	EXPECT_TRUE(WithStyle(7).empty()) << "style 7 is unused";
	EXPECT_TRUE(WithStyle(0xB).empty()) << "style 0xB is unused";
}

TEST(NotificationTypes, SharesStyleFollowsTheTable) {
	EXPECT_TRUE(SharesStyle(Type::SubTitle, Type::Difficulty)) << "two style 0 types queue together";
	EXPECT_TRUE(SharesStyle(Type::Mission, Type::News)) << "mission and news share style 6";
	EXPECT_FALSE(SharesStyle(Type::LasSongTitle, Type::Mission)) << "song title and mission queue apart";
	EXPECT_TRUE(SharesStyle(Type::System, Type::System)) << "a type shares a style with itself";
	EXPECT_FALSE(SharesStyle(static_cast<Type>(0), Type::Mission)) << "an unknown type shares with nothing";
	EXPECT_FALSE(SharesStyle(static_cast<Type>(0), static_cast<Type>(0))) << "two unknown types share nothing";
}

TEST(NotificationTypes, ElementKeyTypes) {
	const Types expected{ Type::Tuner, Type::TunerSharpOrFlat, Type::TunerPlayer1, Type::TunerPlayer2, Type::TunerNewbie };

	EXPECT_EQ(WithAvailability(Availability::ElementKey), expected) << "the element-key availability set";
	EXPECT_EQ(TypesWhere([](const TypeInfo& row) { return row.titleUse == TextUse::ElementKey; }), expected)
		<< "exactly the types whose header is an element key";
}

// The public set is the types whose body is free and whose header the sender can take as it is.
TEST(NotificationTypes, SupportedSet) {
	const Types expected{
		Type::LasSongTitle, Type::LasButtonMessage, Type::RrSpeed, Type::RrMastery, Type::RrMissedNotes, Type::RrMessage,
		Type::Mission, Type::Help, Type::System, Type::Basic, Type::SubTitle, Type::News,
		Type::Difficulty, Type::LasGuitarSwitch,
	};

	EXPECT_EQ(WithAvailability(Availability::Supported), expected) << "the supported set";
	EXPECT_EQ(TypesWhere([](const TypeInfo& row) { return IsSupported(row.type); }), expected) << "IsSupported agrees";
}

TEST(NotificationTypes, SupportedTypesTakeAFreeBody) {
	for (const TypeInfo& row : kTypes) {
		if (row.availability != Availability::Supported)
			continue;

		EXPECT_EQ(row.bodyUse, TextUse::Free) << "type " << static_cast<int>(row.type) << " body";
		EXPECT_NE(row.titleUse, TextUse::ElementKey) << "type " << static_cast<int>(row.type) << " header";
	}
}

TEST(NotificationTypes, WithheldTypes) {
	EXPECT_EQ(WithAvailability(Availability::Guarded), (Types{ Type::LasToneChange })) << "0x07 is the guarded type";
	EXPECT_EQ(WithAvailability(Availability::Rejected), (Types{ Type::SystemSide })) << "0x16 is the rejected type";
	EXPECT_EQ(WithAvailability(Availability::SideEffect), (Types{ Type::Autosave })) << "0x0F plays the save sound";
	EXPECT_EQ(WithAvailability(Availability::PayloadIgnored), (Types{ Type::Uplay, Type::PrizePoint }))
		<< "the types that draw their own content";

	EXPECT_FALSE(IsSupported(Type::LasToneChange)) << "0x07 is refused";
	EXPECT_FALSE(IsSupported(Type::SystemSide)) << "0x16 is refused";
	EXPECT_FALSE(IsSupported(Type::Uplay)) << "0x0D is refused";
	EXPECT_FALSE(IsSupported(static_cast<Type>(0))) << "type 0 is refused";
	EXPECT_FALSE(IsSupported(static_cast<Type>(0x19))) << "a value past the table is refused";
}

// 0x17 keeps its own header; the caller supplies the body.
TEST(NotificationTypes, DifficultyKeepsItsFixedHeader) {
	const TypeInfo* info = Find(Type::Difficulty);

	ASSERT_NE(info, nullptr);
	EXPECT_EQ(info->titleUse, TextUse::Hardcoded) << "header";
	EXPECT_EQ(info->bodyUse, TextUse::Free) << "body";
	EXPECT_TRUE(IsSupported(Type::Difficulty)) << "0x17 is in the public set";
}
