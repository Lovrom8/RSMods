#include "../stdafx.h"
#include "MenuSpeedMod.hpp"
#include "../GameFolderPath.hpp"

#include <algorithm>

using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kEnabled[] = "MenuSpeedEnabled";
	constexpr char kMultiplier[] = "MenuSpeedMultiplier";

	constexpr int kMinMultiplier = 1;
	constexpr int kMaxMultiplier = 10;
	constexpr int kDefaultMultiplier = 3;

	int ReadFactor() {
		if (GameVersion::Current() == Framework::GameVersion::Build::Unknown)
			return 1;

		CSimpleIniA reader;
		if (reader.LoadFile(RSModsIniPath().c_str()) < 0)
			return 1;

		if (std::string_view(reader.GetValue("Toggle Switches", kEnabled, "off")) != "on")
			return 1;

		// The ini can be edited by hand, past the configurator's range.
		const long multiplier = reader.GetLongValue("Mod Settings", kMultiplier, kDefaultMultiplier);
		return static_cast<int>(std::clamp<long>(multiplier, kMinMultiplier, kMaxMultiplier));
	}
}

SettingDefs MenuSpeedMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Menu Speed")
			.Hint("Speeds up menu animations and fades. Songs and games are not affected.\n"
				"Takes effect the next time you start the game.")
			.Default("off")
			.Heading(Framework::SettingHeading::GameAndWindow),
		SettingDef::Numeric(kMultiplier, "Menu Speed Multiplier")
			.Hint("How many times faster menu animations run.\n"
				"Takes effect the next time you start the game.")
			.Range(kMinMultiplier, kMaxMultiplier)
			.Default("3")
			.WithVisibleWhen(kEnabled),
	};
}

int MenuSpeed::Factor() {
	static const int factor = ReadFactor();
	return factor;
}

static Framework::ModRegistrar<MenuSpeedMod> _menuSpeedModReg;
