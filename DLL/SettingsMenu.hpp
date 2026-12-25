#pragma once

#include <functional>
#include <string>

// In-game editor for every schema-declared mod setting. SettingEdits applies and saves what it changes.
namespace SettingsMenu {
	// MainThread, after every mod has registered: snapshots the schema and registers the menu entry.
	void Register();

	// Registers an action button or notice rendered next to the given setting key in Mod Settings.
	void RegisterSettingButton(std::string settingKey, std::string buttonLabel, std::function<void()> onClick, bool requireEnabled = true);
	void RegisterSettingNotice(std::string settingKey, std::string text, std::function<bool()> visibleWhen = nullptr);
}
