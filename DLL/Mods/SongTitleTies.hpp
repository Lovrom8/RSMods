#pragma once

#include <cstdint>
#include <string_view>

// The order of songs the game's own sorts treat as equal. Its sort isn't stable, so without this the order depends on
// how the packages happened to load.
namespace SongTitleTies {
	struct Song {
		// UTC FILETIME, or 0 when unknown.
		uint64_t date = 0;
		std::string_view key;
	};

	// Newest first, then by key, so two different songs never tie.
	inline bool IsNewer(const Song& a, const Song& b) {
		if (a.date != b.date)
			return a.date > b.date;

		return a.key < b.key;
	}

	// IsNewer for two of the game's song rows, given their addresses.
	bool IsNewerRow(uintptr_t a, uintptr_t b);

	// Keeps the order of comesBefore and asks isNewer only about songs it treats as equal.
	template <typename Row, typename Order, typename TieBreak>
	bool ComesBefore(Row a, Row b, Order comesBefore, TieBreak isNewer) {
		if (comesBefore(a, b))
			return true;
		if (comesBefore(b, a))
			return false;

		return isNewer(a, b);
	}
}
