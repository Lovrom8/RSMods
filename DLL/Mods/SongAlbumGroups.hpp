#pragma once

#include "../GameReads/SongRowReads.hpp"

#include <cstddef>
#include <cstdio>
#include <span>
#include <string_view>

// The order and the headings of the ARTIST sort when it groups songs by album.
namespace SongAlbumGroups {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// The game sizes a heading's banner to its text but cuts the text off at a fixed width, about this many characters.
	inline constexpr size_t kMaxHeadingCharacters = 28;

	inline int CompareAlbums(const GameMemory& memory, GameAddress a, GameAddress b) {
		const int byArtist = SongRowReads::CompareField(memory, a, b, SongRowReads::kArtistSort);
		if (byArtist != 0)
			return byArtist;

		return SongRowReads::CompareField(memory, a, b, SongRowReads::kAlbumSort);
	}

	inline bool SameAlbum(const GameMemory& memory, GameAddress a, GameAddress b) {
		return CompareAlbums(memory, a, b) == 0;
	}

	// Artist, then album, then title.
	inline bool ComesBefore(const GameMemory& memory, GameAddress a, GameAddress b) {
		const int byAlbum = CompareAlbums(memory, a, b);
		if (byAlbum != 0)
			return byAlbum < 0;

		return SongRowReads::CompareField(memory, a, b, SongRowReads::kTitleSort) < 0;
	}

	// Where the character at index starts in UTF-8 text, or the text's size when it is shorter than that.
	inline size_t CharacterStart(std::string_view text, size_t index) {
		size_t characters = 0;
		for (size_t i = 0; i < text.size(); ++i) {
			const bool startsCharacter = (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80;
			if (startsCharacter && characters++ == index)
				return i;
		}

		return text.size();
	}

	// Copies text, ending it with "..." when it is too long for a heading.
	inline void WriteShortened(std::string_view text, std::span<char> out) {
		constexpr std::string_view kCut = "...";
		const bool fits = CharacterStart(text, kMaxHeadingCharacters) == text.size();
		const size_t kept = fits ? text.size() : CharacterStart(text, kMaxHeadingCharacters - kCut.size());
		std::snprintf(out.data(), out.size(), "%.*s%s", static_cast<int>(kept), text.data(), fits ? "" : kCut.data());
	}

	// The album's name, or the artist's when the song has no album. The rows below it already show the artist.
	inline void WriteHeading(const GameMemory& memory, GameAddress row, std::span<char> out) {
		auto name = SongRowReads::ReadText(memory, row + SongRowReads::kAlbum);
		if (name.length == 0)
			name = SongRowReads::ReadText(memory, row + SongRowReads::kArtist);

		WriteShortened(name.View(), out);
	}
}
