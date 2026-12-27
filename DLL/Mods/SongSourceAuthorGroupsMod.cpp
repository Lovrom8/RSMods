#include "../stdafx.h"
#include "SongSourceAuthorGroupsMod.hpp"

#include "../MemUtil.hpp"
#include "SongListSort.hpp"
#include "SongSources.hpp"
#include "SongTitleTies.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using SongSources::Group;
using SongSources::GroupOf;

// Groups custom songs by package author inside the stock SOURCE sort, with a native section heading
// per author. SongListSort does the patching.
//
// The groups come from SongSources. Each heading carries the group's song count from its scan, not the
// filtered list.

namespace {
	constexpr char kEnabled[] = "AddAuthorSort";
	constexpr char kTag[] = "SOURCE AUTHORS";

	// The registry's comparators are plain cdecl "does a come before b" predicates. Groups order by rank
	// and then by name; one author's songs go by the row's sort key, the title, and equal titles newest first.
	bool __cdecl AuthorLess(uintptr_t a, uintptr_t b) {
		const Group* groupA = GroupOf(a);
		const Group* groupB = GroupOf(b);
		if (groupA->rank != groupB->rank)
			return groupA->rank < groupB->rank;

		const int byAuthor = _stricmp(groupA->label.c_str(), groupB->label.c_str());
		if (byAuthor != 0)
			return byAuthor < 0;

		const int byTitle = SongRowReads::CompareField(MemUtil::LiveMemory(), a, b, SongRowReads::kSortKey);
		if (byTitle != 0)
			return byTitle < 0;

		return SongTitleTies::IsNewerRow(a, b);
	}

	bool SameAuthor(uintptr_t a, uintptr_t b) {
		return GroupOf(a) == GroupOf(b);
	}

	const char* AuthorHeading(uintptr_t song, SongListSort::Heading&) {
		return GroupOf(song)->heading.c_str();
	}

	constexpr SongListSort::Grouping kAuthors{
		SongListSort::Sort::Source, kTag, &AuthorLess, &SameAuthor, &AuthorHeading
	};

	SongListSort::Takeover sourceSort;
}

SettingDefs SongSourceAuthorGroupsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Group Custom Songs by Author in SOURCE")
			.Default("on")
			.Hint("Groups custom songs by their package author inside the SOURCE sort, with a heading per author.\n"
				"The name comes from each custom package's toolkit.version; official songs are grouped by "
				"source (RS:R DLC, RS:R, RS1 DLC, RS1).\n"
				"Packages are read as the game starts, so turning this on takes effect after restarting the game.")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool SongSourceAuthorGroupsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void SongSourceAuthorGroupsMod::OnEnabled(ModContext&) {
	if (installed)
		return;

	if (!sourceSort.Install(kAuthors)) {
		LOG_WARNING("(" << kTag << ") SOURCE sort couldn't be patched; author groups are off" << std::endl);
		return;
	}

	installed = true;
	LOG_INFO("(" << kTag << ") Author groups enabled in the SOURCE sort" << std::endl);

	SongSources::StartScan();
}

void SongSourceAuthorGroupsMod::OnDisabled(ModContext&) {
	if (!installed || !sourceSort.Remove(kAuthors))
		return;

	installed = false;
	LOG_INFO("(" << kTag << ") Author groups removed from the SOURCE sort" << std::endl);
}

static Framework::ModRegistrar<SongSourceAuthorGroupsMod> _songSourceAuthorGroupsModReg;
