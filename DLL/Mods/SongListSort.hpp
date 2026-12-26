#pragma once

#include "../GameReads/SongRowReads.hpp"
#include "../MemUtil.hpp"

#include <array>
#include <cstdint>

// Replaces the order and the headings of one of the Learn a Song list's own sorts. It redirects that sort's comparator
// and its entries in the heading and row text jump tables: three checked pointer writes, so an unpatched game shows its
// own sort. A sort of our own would need the sort table and its jump tables moved, which collides with SongDatesMod.
namespace SongListSort {
	// The game's sort ids. They index its sort table and both jump tables.
	enum class Sort { Artist = 1, Source = 10 };

	// Room for any of a row's strings.
	using Heading = std::array<char, SongRowReads::kMaxText>;

	// Every function runs on the song list's threads and takes the addresses of the game's song rows.
	struct Grouping {
		Sort sort;
		const char* logTag;
		// The game's sort calls this directly. It must be a strict weak order that keeps each group together.
		bool(__cdecl* comesBefore)(uintptr_t a, uintptr_t b);
		bool (*sameGroup)(uintptr_t a, uintptr_t b);
		// Returns text the mod owns, or writes the text into scratch and returns that.
		const char* (*heading)(uintptr_t row, Heading& scratch);
	};

	// One per mod, with static lifetime.
	class Takeover {
	public:
		// True once the game uses the grouping, which must have static lifetime. Logs what didn't match.
		bool Install(const Grouping& grouping);
		// False when the game's pointers couldn't be put back; the grouping then stays in use.
		bool Remove(const Grouping& grouping);

	private:
		// Keeps its own copy of the stock pointers to roll back to.
		MemUtil::PreparedPatchSet patches_;
	};
}
