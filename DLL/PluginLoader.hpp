#pragma once

#include <filesystem>
#include <string>
#include <string_view>

// Loads the plugins the player switched on: <pluginsFolder>\<Id>\<Id>.dll, enabled by "<Id> = on" under [Plugins]
// in RSMods.ini. See Framework/docs/plugin-loader-plan.md, step 3.
namespace PluginLoader {
	// MainThread, after Registry().InstantiatePending() and before the settings are first read; never in DllMain.
	// A plugin that can't load is skipped and logged. A loaded plugin stays pinned until the process exits.
	// Returns how many plugins accepted the host.
	int LoadEnabled(const std::filesystem::path& pluginsFolder, const std::filesystem::path& iniPath,
		std::string_view hostVersion);

	// Loads one plugin DLL, pins it and runs its RSModsPluginMain, without the consent check; LoadEnabled and
	// DumpPluginManifest use it. Returns whether the plugin accepted the host.
	bool LoadPluginFile(const std::filesystem::path& dll, const std::string& id, std::string_view hostVersion);
}
