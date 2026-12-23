#pragma once

#include "../Framework/GameMemory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

// The game's objects, and the settings each kind of object has.
namespace ObjectReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	inline constexpr GameAddress kObjectId = 0x50;
	inline constexpr GameAddress kObjectKind = 0x5C;
	inline constexpr GameAddress kObjectFlags = 0xD8;
	inline constexpr GameAddress kKindName = 0x18;
	inline constexpr GameAddress kKindSettingsRoot = 0x40;
	inline constexpr GameAddress kSettingNamesRoot = 0xA8;

	// The game moves these itself, past their settings.
	inline constexpr std::uint32_t kMovedByGame = 0x1;

	// Drawn many at once, such as the notes in play. Copies follow the object, but share a material of their own.
	inline constexpr std::uint32_t kDrawnInBatch = 0x4;

	// The camera of the note highway. The game steers it between two places, so its own place can't be changed.
	inline constexpr std::string_view kHighwayCamera = "GRCameraBot";

	inline constexpr std::uint32_t kFloatType = 0xF000000B;
	inline constexpr std::uint32_t kColorType = 0xF000000D;
	inline constexpr std::uint32_t kColorWithAlphaType = 0xF000000E;
	inline constexpr std::uint32_t kPointType = 0xF000000F;

	// What the game knows about one setting of a kind.
	struct Setting {
		GameAddress description = 0;
		std::uint32_t id = 0;
		std::uint32_t type = 0;
	};

	// The game's text: short text sits inside it, longer text behind its first pointer.
	struct TextHeader {
		union {
			char inside[16];
			GameAddress start;
		};
		GameAddress end;
		GameAddress limit;
	};
	static_assert(sizeof(TextHeader) == 0x18);

	// Nullopt for text that can't be read or doesn't fit.
	template <std::size_t Size>
	std::optional<std::array<char, Size>> ReadText(const GameMemory& memory, GameAddress address) {
		const auto header = memory.Read<TextHeader>(address);
		if (!header)
			return std::nullopt;

		// Short text leaves the field after its end pointing at that end.
		const bool isInside = header->limit == address + offsetof(TextHeader, end);
		const GameAddress start = isInside ? address : header->start;
		std::array<char, Size> text{};
		const bool fits = header->end >= start && header->end - start < text.size();
		if (!fits || !memory.ReadBytes(start, text.data(), header->end - start))
			return std::nullopt;

		return text;
	}

	inline std::optional<std::array<char, 64>> KindName(const GameMemory& memory, GameAddress object) {
		const auto kind = memory.ReadPointer(object, kObjectKind);
		return kind ? ReadText<64>(memory, *kind + kKindName) : std::nullopt;
	}

	struct ObjectTraits {
		bool moving = false;
		bool inBatch = false;
	};

	inline std::optional<ObjectTraits> Traits(const GameMemory& memory, GameAddress object) {
		const auto flags = memory.Read<std::uint32_t>(object + kObjectFlags);
		if (!flags)
			return std::nullopt;

		return ObjectTraits{ (*flags & kMovedByGame) != 0, (*flags & kDrawnInBatch) != 0 };
	}

	// A node of the tree that holds a kind's settings by id.
	struct SettingNode {
		std::uint32_t color;
		GameAddress parent;
		GameAddress left;
		GameAddress right;
		std::uint32_t id;
		GameAddress description;
	};
	static_assert(sizeof(SettingNode) == 0x18);

	inline constexpr GameAddress kDescriptionType = 0x50;

	inline std::optional<GameAddress> SettingsOf(const GameMemory& memory, GameAddress object) {
		const auto kind = memory.ReadPointer(object, kObjectKind);
		return kind ? memory.ReadPointer(*kind, kKindSettingsRoot) : std::nullopt;
	}

	// A node of the tree that holds the id of every setting name in the game, sorted by name.
	struct SettingNameNode {
		std::uint32_t color;
		GameAddress parent;
		GameAddress left;
		GameAddress right;
		TextHeader name;
		std::uint32_t id;
	};
	static_assert(offsetof(SettingNameNode, name) == 0x10 && offsetof(SettingNameNode, id) == 0x28);

	// Where the shapes of a model keep how they look, and the color that shows.
	inline constexpr GameAddress kShapeProperties = 0xB8;
	inline constexpr GameAddress kMaterialGlow = 0x48;
	inline constexpr GameAddress kMaterialVersion = 0x5C;

	// The id of the setting called `name`, the same for every kind that has it. `names` is the game's list of names.
	// A setting's own description also holds a text, but that isn't its name.
	inline std::optional<std::uint32_t> FindSettingId(const GameMemory& memory, GameAddress names, std::string_view name) {
		constexpr int kDeepestTree = 64;

		GameAddress next = memory.ReadPointer(names, kSettingNamesRoot).value_or(0);
		for (int depth = 0; next != 0 && depth < kDeepestTree; ++depth) {
			const auto node = memory.Read<SettingNameNode>(next);
			const auto text = ReadText<256>(memory, next + offsetof(SettingNameNode, name));
			if (!node || !text)
				return std::nullopt;

			const int order = name.compare(text->data());
			if (order == 0)
				return node->id;
			next = order < 0 ? node->left : node->right;
		}

		return std::nullopt;
	}

	// Nullopt when the object's kind has no such setting.
	inline std::optional<Setting> FindSetting(const GameMemory& memory, GameAddress object, std::uint32_t id) {
		constexpr int kDeepestTree = 64;

		GameAddress next = SettingsOf(memory, object).value_or(0);
		for (int depth = 0; next != 0 && depth < kDeepestTree; ++depth) {
			const auto node = memory.Read<SettingNode>(next);
			if (!node)
				return std::nullopt;

			if (node->id == id) {
				const auto type = memory.Read<std::uint32_t>(node->description + kDescriptionType);
				return type ? std::optional(Setting{ node->description, id, *type }) : std::nullopt;
			}
			next = id < node->id ? node->left : node->right;
		}

		return std::nullopt;
	}
}
