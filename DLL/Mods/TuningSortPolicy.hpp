#pragma once

#include "../Lib/Json/json.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <optional>
#include <string_view>

// Sort keys for the song lists' "sort by tuning". The game keys a song on the sum of its absolute string offsets, so
// tunings with equal sums (Eb Standard, F Standard, DADGAD) share one group. These keys keep the game's order but give
// each tuning its own group, or follow RSMods' tuning file when the player asks for that.
namespace TuningSortPolicy {
	// A tuning's six string offsets in semitones from E standard, low string first.
	using Offsets = std::array<int, 6>;

	// The largest offset a tuning code holds: 23 values per string, so the code and a sum of up to 66 fit an int.
	inline constexpr int kMaxCodedOffset = 11;
	inline constexpr int kCodeBits = 24;
	inline constexpr int kUncodedTuning = (1 << kCodeBits) - 1;
	inline constexpr int kMaxSum = INT_MAX >> kCodeBits;

	// Orders tunings with the same sum string by string, lower offset first and a flat string before its sharp twin,
	// close to the game's own tie-break. Nothing for an offset past kMaxCodedOffset.
	constexpr std::optional<int> TuningCode(const Offsets& offsets) {
		const bool coded = std::all_of(offsets.begin(), offsets.end(),
			[](int offset) { return offset >= -kMaxCodedOffset && offset <= kMaxCodedOffset; });
		if (!coded)
			return std::nullopt;

		int code = 0;
		for (std::size_t i = 0; i + 1 < offsets.size(); ++i) {
			const int offset = offsets[i];
			const int magnitude = offset < 0 ? -offset : offset;
			code = code * (2 * kMaxCodedOffset + 1) + 2 * magnitude - (offset < 0 ? 1 : 0);
		}

		// The last string's size follows from the sum and the others; only its direction is left.
		return code * 2 + (offsets.back() < 0 ? 0 : 1);
	}

	// A tuning's sum from the game stays far below this. Another mod (RSXR) moves an extended chart's sum up by 1000 or
	// more so it groups apart; a sum at or above this is such a row and is placed after every stock row.
	inline constexpr int kLargestStockSum = 500;

	// Stock sums use the key bands below this one, so every moved row sorts after every stock row.
	inline constexpr int kMaxStockSum = kMaxSum - 1;
	inline constexpr int kMovedSumMask = (1 << kCodeBits) - 1;

	constexpr bool IsStockSum(int gameSum) {
		return gameSum < kLargestStockSum;
	}

	// A moved row keeps its sum as the order inside the top band, so the other mod's order and its equal and unequal
	// sums survive: the map is monotone and one to one up to kMovedSumMask.
	constexpr int MovedKey(int movedSum) {
		return (kMaxSum << kCodeBits) | std::min(movedSum, kMovedSumMask);
	}

	// The game's order with one group per tuning: its sum first, then the tuning's code. Unread offsets, or ones too
	// large to code, keep the game's sum and share the last place in it. A moved sum goes to MovedKey.
	constexpr int GameOrderKey(const Offsets* offsets, int gameSum) {
		if (!IsStockSum(gameSum))
			return MovedKey(gameSum);

		const int sum = std::clamp(gameSum, 0, kMaxStockSum);
		const std::optional<int> code = offsets ? TuningCode(*offsets) : std::nullopt;
		return (sum << kCodeBits) | code.value_or(kUncodedTuning);
	}

	// A tuning file lists a few dozen tunings; ones past this stay in the game's order.
	inline constexpr std::size_t kMaxTunings = 256;

	class Order {
	public:
		// False once the order is full.
		bool Add(const Offsets& offsets) noexcept {
			if (count_ == tunings_.size())
				return false;

			tunings_[count_] = offsets;
			++count_;
			return true;
		}

		std::size_t Size() const noexcept { return count_; }

		// The file's order: a listed tuning by its first place in the file, ahead of every key GameOrderKey gives.
		// Anything else comes after, in the game's order. A moved sum is never a file tuning, whatever its offsets.
		int Key(const Offsets* offsets, int gameSum) const noexcept {
			if (offsets && IsStockSum(gameSum)) {
				for (std::size_t i = 0; i < count_; ++i) {
					if (tunings_[i] == *offsets)
						return INT_MIN + static_cast<int>(i);
				}
			}

			return GameOrderKey(offsets, gameSum);
		}

	private:
		std::array<Offsets, kMaxTunings> tunings_{};
		std::size_t count_ = 0;
	};

	// A definition's "Strings" object; nothing when an offset is missing or not a whole number.
	inline std::optional<Offsets> ReadStrings(const nlohmann::ordered_json& strings) {
		static constexpr const char* keys[]{ "string0", "string1", "string2", "string3", "string4", "string5" };
		Offsets offsets{};
		for (std::size_t i = 0; i < offsets.size(); ++i) {
			const auto value = strings.find(keys[i]);
			if (value == strings.end() || !value->is_number_integer())
				return std::nullopt;

			offsets[i] = value->get<int>();
		}

		return offsets;
	}

	// Static.TuningDefinitions in a parsed tuning.database.json, or null when it isn't there.
	inline const nlohmann::ordered_json* FindDefinitions(const nlohmann::ordered_json& root) {
		if (!root.is_object())
			return nullptr;

		const auto statics = root.find("Static");
		if (statics == root.end() || !statics->is_object())
			return nullptr;

		const auto definitions = statics->find("TuningDefinitions");
		if (definitions == statics->end() || !definitions->is_object())
			return nullptr;

		return &*definitions;
	}

	// One definition's offsets; nothing without usable strings.
	inline std::optional<Offsets> ReadDefinition(const nlohmann::ordered_json& definition) {
		if (!definition.is_object())
			return std::nullopt;

		const auto strings = definition.find("Strings");
		if (strings == definition.end() || !strings->is_object())
			return std::nullopt;

		return ReadStrings(*strings);
	}

	// The order a tuning.database.json lists its tunings in, skipping definitions without usable strings.
	// Nothing when the text doesn't parse or lists no usable tuning.
	inline std::optional<Order> FromTuningFile(std::string_view text) {
		const auto root = nlohmann::ordered_json::parse(text.begin(), text.end(), nullptr, false);
		const auto* definitions = FindDefinitions(root);
		if (!definitions)
			return std::nullopt;

		Order order;
		for (const auto& definition : *definitions) {
			const auto offsets = ReadDefinition(definition);
			if (offsets && !order.Add(*offsets))
				break;
		}

		if (order.Size() == 0)
			return std::nullopt;

		return order;
	}
}
