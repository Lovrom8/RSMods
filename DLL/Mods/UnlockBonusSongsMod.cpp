#include "../stdafx.h"
#include "UnlockBonusSongsMod.hpp"

#include "../LnpSiteCheck.hpp"
#include "../SeptSites.hpp"

#include <stdexcept>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	using namespace Framework::InstructionPatch;

	constexpr char kEnabled[] = "UnlockBonusSongs";

	SiteDescriptor<10> LockedRewardSongsSite() {
		const bool lnp = GameVersion::IsLearnAndPlay();
		const uintptr_t address = lnp
			? LnpSites::At(LnpSites::kLockedRewardSongsBranch)
			: SeptSites::kLockedRewardSongsBranch.va;
		const auto replacement = lnp
			? MakeBytes(0x80, 0x7F, 0x68, 0x00, 0xE9, 0x1F, 0x04, 0x00, 0x00, 0x90)
			: MakeBytes(0x80, 0x7F, 0x68, 0x00, 0xE9, 0x1B, 0x04, 0x00, 0x00, 0x90);
		return SitePatch::MakeSite("locked reward song list early exit", address,
			VersionedPattern<10>{
				ExactPattern(MakeBytes(0x80, 0x7F, 0x68, 0x00, 0x0F, 0x85, 0x1A, 0x04, 0x00, 0x00)),
				SitePatch::ExpandLnpPattern<10>(LnpSites::kLockedRewardSongsBranch.bytes)
			}, replacement);
	}
}

SettingDefs UnlockBonusSongsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "UnlockBonusSongs", "Unlock Bonus & Uplay Songs")
			.Default("on")
			.Hint("Unlocks the 9 mission-locked bonus songs and the Uplay reward song in all song lists without modifying your save profile.")
			.Heading(Framework::SettingHeading::SongsAndProfiles)
	};
}

bool UnlockBonusSongsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void UnlockBonusSongsMod::OnEnabled(ModContext&) {
	SetUnlocked(true);
}

void UnlockBonusSongsMod::OnDisabled(ModContext&) {
	SetUnlocked(false);
}

void UnlockBonusSongsMod::SetUnlocked(bool enable) {
	if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay())
		return;

	const auto result = enable
		? unlockPatch_.Install("Unlock bonus and Uplay songs", SitePatch::ReadSite, LockedRewardSongsSite())
		: unlockPatch_.Restore("Restore bonus and Uplay song lock");
	if ((enable && result == MemUtil::PatchResult::Installed)
		|| (!enable && result == MemUtil::PatchResult::Original))
		return;

	throw std::runtime_error(result == MemUtil::PatchResult::RollbackIncomplete
		? "bonus song unlock patch outcome is indeterminate"
		: "bonus song unlock patch could not be installed");
}

static Framework::ModRegistrar<UnlockBonusSongsMod> _unlockBonusSongsReg;
