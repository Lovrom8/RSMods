#include "../stdafx.h"
#include "GameFixesMod.hpp"

using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::SettingHeading;
namespace Setting = Settings::Setting;

SettingDefs GameFixesMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::FixOculusCrash, "FixOculusCrash", "Fix Oculus Crash")
			.Default("on")
			.Hint("Rocksmith usually crashes on startup with an Oculus / Meta headset connected.\n"
				"This skips the code that crashes, and may fix other audio-related crashes at startup.\n"
				"Takes effect the next time the game starts.")
			.Heading(SettingHeading::GameAndWindow),
		SettingDef::Toggle(Setting::FixBrokenTones, "FixBrokenTones", "Fix Broken Tones")
			.Default("on")
			.Hint("In some songs the tone system stops working until the game is restarted.\n"
				"This tries to keep it working.\n"
				"Takes effect the next time the game starts.")
			.Heading(SettingHeading::GameAndWindow),
		SettingDef::Toggle(Setting::PreventMidSongPause, "PreventMidSongPause", "Prevent Pause Mid Song")
			.Default("on")
			.Hint("Keeps a song playing when the game window loses focus, instead of pausing it.")
			.Heading(SettingHeading::GameAndWindow),
	};
}

static Framework::ModRegistrar<GameFixesMod> _gameFixesModReg;
