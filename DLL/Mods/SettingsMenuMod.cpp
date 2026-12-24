#include "../stdafx.h"
#include "SettingsMenuMod.hpp"
#include "../Menu.hpp"

using Framework::ModContext;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::SettingDefs;
using Framework::SettingDef;
namespace Setting = Settings::Setting;

SettingDefs SettingsMenuMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::SettingsMenuEnabled, Setting::SettingsMenuEnabled, "In-Game Settings Window",
			"Toggle Switches", "Toggle Switches", "on",
			"Press the key below in game to change mod settings without leaving Rocksmith.\n"
			"Changes made there apply right away and are saved like changes made here.")
			.HoldableAs(Framework::Holdable::Never)
			.Heading(Framework::SettingHeading::GameAndWindow),
		Framework::String(Setting::DetectedHost, "Detected Host")
			.Ini("Platform", "DetectedHost")
			.Hint("Detected by RSMods at startup; for support only.")
			.Heading(Framework::SettingHeading::GameAndWindow),
		Framework::Enum(Setting::HostOverride, "Host Override")
			.Ini("Platform", "HostOverride").Choices({ "auto", "windows", "wine" }, "auto")
			.Hint("Leave on auto. Set to wine if RSMods misdetects Wine, Proton or CrossOver.")
			.Heading(Framework::SettingHeading::GameAndWindow),
		Framework::KeyBind(Setting::Key::ToggleSettingsMenu, "Show In-Game Settings", "VK_F9"),
		Framework::KeyBind(Setting::Key::ReloadSettings, "Reload Settings (Ctrl + key)", ""),
	};
}

bool SettingsMenuMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::SettingsMenuEnabled);
}

void SettingsMenuMod::OnInitialize(ModContext& c) {
	c.Commands().BindSetting(
		Setting::Key::ToggleSettingsMenu,
		KeyEdge::Up,
		Availability::Initialized,
		[](ModContext&, const KeyEvent&) { Menu::menuEnabled = !Menu::menuEnabled; },
		// Switching it off from the open window must still let the key close it.
		[](const ModContext& context, const KeyEvent&) {
			return context.IsOn(Setting::SettingsMenuEnabled) || Menu::menuEnabled;
		},
		"Toggle in-game settings");
}

static Framework::ModRegistrar<SettingsMenuMod> _settingsMenuReg;
