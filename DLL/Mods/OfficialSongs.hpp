#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

// The official DLC songs and their US release dates.
namespace OfficialSongs {
	struct Song {
		uint32_t keyHash;
		uint16_t year;
		uint8_t month;
		uint8_t day;
	};

	inline constexpr Song kSongs[] = {
#include "SongDatesOfficial.inc"
	};

	// Standard CRC32 (as zlib), matching the hashes in SongDatesOfficial.inc.
	constexpr uint32_t Crc32(std::string_view text) {
		uint32_t hash = 0xFFFFFFFF;
		for (const char c : text) {
			hash ^= static_cast<unsigned char>(c);
			for (int bit = 0; bit < 8; ++bit)
				hash = (hash >> 1) ^ (0xEDB88320 & (0 - (hash & 1)));
		}

		return ~hash;
	}

	// The song with this lowercase key, or null when it isn't official DLC.
	inline const Song* Find(std::string_view key) {
		const uint32_t hash = Crc32(key);
		const Song* const end = std::end(kSongs);
		const Song* const song = std::lower_bound(std::begin(kSongs), end, hash,
			[](const Song& entry, uint32_t wanted) { return entry.keyHash < wanted; });

		const bool found = song != end && song->keyHash == hash;
		return found ? song : nullptr;
	}
}
