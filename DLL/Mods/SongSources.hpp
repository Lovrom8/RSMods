#pragma once

#include <cstdint>
#include <string>

// Where each song in the lists comes from: an official source, or a custom package and its author.
//
// A worker thread reads every song package off the song list's threads and publishes a finished song
// key -> group map, which the mods only read. Custom songs group by the author in their toolkit.version;
// official songs by the package they came from (RS:R DLC, RS:R, RS1 DLC, RS1).
namespace SongSources {
	// Groups are listed in this order: every author alphabetically, then the Toolkit's default author,
	// custom songs without one, and the official sources from newest to oldest.
	enum class Rank : uint8_t {
		Author,
		DefaultAuthor,
		NoAuthor,
		RemasteredDlc,
		Remastered,
		Rs1Dlc,
		Rs1,
		Other,
	};

	struct Group {
		std::string label;
		Rank rank = Rank::Other;
		size_t songs = 0;
		// "label (songs)", built once the scan has counted everything.
		std::string heading;
	};

	inline bool HasAuthor(const Group& group) {
		return group.rank == Rank::Author || group.rank == Rank::DefaultAuthor;
	}

	inline bool IsCustom(const Group& group) {
		return HasAuthor(group) || group.rank == Rank::NoAuthor;
	}

	// Reads the packages in the background. Only the first call does anything, so every mod that needs the
	// groups can ask for them.
	void StartScan();

	// The group of a song list entry, never null. Every song is in "Other" until the scan has finished.
	const Group* GroupOf(uintptr_t entry);

	// Copies one of an entry's strings. False when it is empty, unreadable or longer than the buffer.
	bool ReadEntryString(uintptr_t field, char* out, size_t capacity);
}
