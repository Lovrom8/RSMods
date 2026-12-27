#pragma once

#include "../Framework/Framework.hpp"

#include <cstdint>

// Lists songs that share a title (or an artist and title) newest first in the TITLE and ARTIST sorts.
class SongTitleTiesMod : public Framework::IMod {
public:
	MOD_ID(SongTitleTiesMod)
	void OnInitialize(Framework::ModContext& c) override;
};

namespace SongTitleTies {
	// What a sort's slot holds instead of the game's comparator: ours when it was replaced, otherwise the same one.
	uintptr_t InstalledComparator(uintptr_t stock);
}
