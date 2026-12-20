#include "../stdafx.h"
#include "GameFixesMod.hpp"

using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::SettingHeading;
namespace Setting = Settings::Setting;

SettingDefs GameFixesMod::Settings() const {
	// Lives in [Mod Settings]: 1.x wrote "off" for it under [Toggle Switches] in every install,
	// and the fix is meant to be on for upgraded installs too.
	return {
		SettingDef::Toggle(Setting::PreventMidSongPause, "PreventMidSongPause", "Prevent Pause Mid Song")
			.Ini("Mod Settings", "PreventMidSongPause")
			.Default("on")
			.Hint("Keeps a song playing when the game window loses focus, instead of pausing it.")
			.Heading(SettingHeading::GameAndWindow),
	};
}

static Framework::ModRegistrar<GameFixesMod> _gameFixesModReg;
