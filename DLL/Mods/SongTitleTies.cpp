#include "../stdafx.h"
#include "SongTitleTies.hpp"

#include "../GameReads/SongRowReads.hpp"
#include "../MemUtil.hpp"
#include "SongDatesMod.hpp"

namespace {
	SongRowReads::Text LowerSongKey(uintptr_t row) {
		auto key = SongRowReads::ReadText(MemUtil::LiveMemory(), row + SongRowReads::kSongKey);
		for (size_t i = 0; i < key.length; ++i)
			key.chars[i] = static_cast<char>(SongRowReads::LowerAscii(key.chars[i]));

		return key;
	}
}

namespace SongTitleTies {
	bool IsNewerRow(uintptr_t a, uintptr_t b) {
		const auto keyA = LowerSongKey(a);
		const auto keyB = LowerSongKey(b);
		const Song songA{ SongDates::LoadedDate(keyA.View()), keyA.View() };
		const Song songB{ SongDates::LoadedDate(keyB.View()), keyB.View() };

		return IsNewer(songA, songB);
	}
}
