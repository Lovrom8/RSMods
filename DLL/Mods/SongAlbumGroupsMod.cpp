#include "../stdafx.h"
#include "SongAlbumGroupsMod.hpp"

#include "SongAlbumGroups.hpp"
#include "SongListSort.hpp"
#include "SongTitleTies.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "GroupArtistSortByAlbum";

	bool AlbumOrder(uintptr_t a, uintptr_t b) {
		return SongAlbumGroups::ComesBefore(MemUtil::LiveMemory(), a, b);
	}

	bool __cdecl ComesBefore(uintptr_t a, uintptr_t b) {
		return SongTitleTies::ComesBefore(a, b, &AlbumOrder, &SongTitleTies::IsNewerRow);
	}

	bool SameAlbum(uintptr_t a, uintptr_t b) {
		return SongAlbumGroups::SameAlbum(MemUtil::LiveMemory(), a, b);
	}

	const char* AlbumHeading(uintptr_t row, SongListSort::Heading& scratch) {
		SongAlbumGroups::WriteHeading(MemUtil::LiveMemory(), row, scratch);
		return scratch.data();
	}

	constexpr SongListSort::Grouping kAlbums{
		SongListSort::Sort::Artist, "ALBUM GROUPS", &ComesBefore, &SameAlbum, &AlbumHeading
	};

	SongListSort::Takeover artistSort;
}

SettingDefs SongAlbumGroupsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Group Songs by Album in ARTIST")
			.Hint("Groups each artist's songs by album inside Learn a Song's ARTIST sort, with a heading per album "
				"instead of per letter.\n"
				"Songs in an album are listed by title.\n"
				"Applies the next time Learn a Song opens.")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool SongAlbumGroupsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void SongAlbumGroupsMod::OnEnabled(ModContext&) {
	if (installed)
		return;

	installed = artistSort.Install(kAlbums);
	if (installed)
		LOG_INFO("(ALBUM GROUPS) Album groups enabled in the ARTIST sort" << std::endl);
	else
		LOG_WARNING("(ALBUM GROUPS) The ARTIST sort couldn't be patched; album groups are off" << std::endl);
}

void SongAlbumGroupsMod::OnDisabled(ModContext&) {
	if (!installed || !artistSort.Remove(kAlbums))
		return;

	installed = false;
	LOG_INFO("(ALBUM GROUPS) Album groups removed from the ARTIST sort" << std::endl);
}

static Framework::ModRegistrar<SongAlbumGroupsMod> _songAlbumGroupsModReg;
