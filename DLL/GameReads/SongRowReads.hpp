#pragma once

#include "EngineStringReads.hpp"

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

	// Empty when the string can't be read or doesn't fit.
	inline Text ReadText(const GameMemory& memory, GameAddress address) {
		Text text;
		const auto read = EngineStringReads::Read(memory, address, text.chars);
		if (!read)
			return {};

		text.length = read->size();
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
