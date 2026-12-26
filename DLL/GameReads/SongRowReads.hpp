#pragma once

#include "../Framework/GameMemory.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

// The text in a row of the Learn a Song list. The list sorts its rows and draws its headings on the game's threads, so
// nothing here allocates.
namespace SongRowReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// Where a row keeps its game strings.
	inline constexpr GameAddress kSongKey = 0x0;
	// What the current sort orders by; the game refills it whenever the sort changes.
	inline constexpr GameAddress kSortKey = 0x18;
	// The names the game orders by, such as "Beatles" for The Beatles.
	inline constexpr GameAddress kTitleSort = 0x30;
	inline constexpr GameAddress kArtistSort = 0x48;
	inline constexpr GameAddress kAlbumSort = 0x60;
	// The names the game shows.
	inline constexpr GameAddress kArtist = 0xB4;
	inline constexpr GameAddress kAlbum = 0xCC;

	inline constexpr size_t kMaxText = 256;

	// Null-terminated.
	struct Text {
		std::array<char, kMaxText> chars{};
		size_t length = 0;

		std::string_view View() const {
			return { chars.data(), length };
		}
	};

	// A game string as it lies in memory. Short text is stored in the string itself, starting at data; storage then
	// points at the string's own finish field.
	struct StringHeader {
		GameAddress data;
		std::array<GameAddress, 3> inlineRest;
		GameAddress finish;
		GameAddress storage;
	};
	static_assert(sizeof(StringHeader) == 0x18);

	// Empty when the string can't be read or doesn't fit.
	inline Text ReadText(const GameMemory& memory, GameAddress address) {
		const auto header = memory.Read<StringHeader>(address);
		if (!header)
			return {};

		const bool isInline = header->storage == address + offsetof(StringHeader, finish);
		const GameAddress start = isInline ? address : header->data;
		const bool hasText = start && header->finish > start;
		const bool fits = header->finish - start < kMaxText;
		if (!hasText || !fits)
			return {};

		Text text;
		text.length = header->finish - start;
		if (!memory.ReadBytes(start, text.chars.data(), text.length))
			return {};

		return text;
	}

	inline unsigned char LowerAscii(char c) {
		const bool upper = c >= 'A' && c <= 'Z';
		return static_cast<unsigned char>(upper ? c - 'A' + 'a' : c);
	}

	// Negative, zero or positive, like strcmp, ignoring ASCII case.
	inline int CompareText(std::string_view a, std::string_view b) {
		const size_t shared = (std::min)(a.size(), b.size());
		for (size_t i = 0; i < shared; ++i) {
			const int difference = LowerAscii(a[i]) - LowerAscii(b[i]);
			if (difference != 0)
				return difference;
		}

		return static_cast<int>(a.size()) - static_cast<int>(b.size());
	}

	inline int CompareField(const GameMemory& memory, GameAddress a, GameAddress b, GameAddress field) {
		const auto textA = ReadText(memory, a + field);
		const auto textB = ReadText(memory, b + field);
		return CompareText(textA.View(), textB.View());
	}
}
