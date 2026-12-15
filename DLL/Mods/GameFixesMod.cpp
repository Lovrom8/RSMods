#include "../stdafx.h"
#include "GameFixesMod.hpp"

using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::SettingHeading;
namespace Setting = Settings::Setting;

SettingDefs GameFixesMod::Settings() const {
	// Both live in [Mod Settings]: 1.x wrote "off" for them under [Toggle Switches] in every install,
	// and the fixes are meant to be on for upgraded installs too.
	return {
		SettingDef::Toggle(Setting::FixBrokenTones, "FixBrokenTones", "Fix Broken Tones")
			.Ini("Mod Settings", "FixBrokenTones")
			.Default("on")
			.Hint("In some songs the tone system stops working until the game is restarted.\n"
				"This tries to keep it working.\n"
				"Takes effect the next time the game starts.")
			.Heading(SettingHeading::GameAndWindow),
		SettingDef::Toggle(Setting::PreventMidSongPause, "PreventMidSongPause", "Prevent Pause Mid Song")
			.Ini("Mod Settings", "PreventMidSongPause")
			.Default("on")
			.Hint("Keeps a song playing when the game window loses focus, instead of pausing it.")
			.Heading(SettingHeading::GameAndWindow),
	};
}

static Framework::ModRegistrar<GameFixesMod> _gameFixesModReg;
