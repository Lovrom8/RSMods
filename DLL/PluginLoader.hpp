#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/PluginHost.hpp"
#include "Framework/PluginRun.hpp"

// Loads the plugins the player switched on: <pluginsFolder>\<Id>\<Id>.dll, enabled by "<Id> = on" under [Plugins]
// in RSMods.ini. See Framework/docs/plugin-loader-plan.md, step 3.
namespace PluginLoader {
	// MainThread, after Registry().InstantiatePending() and before the settings are first read; never in DllMain.
	// A plugin that can't load is skipped and logged, and so is one the game stopped under last time: it stays out
	// until the player tries it again in the configurator or installs another build. A loaded plugin stays pinned until
	// the process exits. Returns how many plugins accepted the host.
	int LoadEnabled(const std::filesystem::path& pluginsFolder, const std::filesystem::path& iniPath,
		std::string_view hostVersion);

	// Loads one plugin DLL, pins it and runs its RSModsPluginMain, without the consent check; LoadEnabled and
	// DumpPluginManifest use it. `dll` is absolute, since the plugin is told its folder. `run` records when its code
	// runs and must outlive it. Returns whether the plugin accepted the host.
	bool LoadPluginFile(const std::filesystem::path& dll, const std::string& id, std::string_view hostVersion,
		Framework::PluginRun* run = nullptr);

	// MainThread, once the game is closing: if it stops under a plugin from here on, that isn't held against the plugin.
	void EndRuns();

	// Any thread. The file name of the module `address` is in, such as DropPedal.dll; empty when it is in none.
	std::string ModuleNameAt(const void* address);

	// <Id>.requires.json, which DumpPluginManifest writes beside the fragment: the interfaces the plugin was given,
	// as [{ "interface": "rsmods.mods", "version": 1 }, ...]. LoadEnabled skips a plugin that needs one this host
	// lacks, and so does the configurator.
	std::string RequiresJson(const std::vector<Framework::PluginHost::InterfaceVersion>& granted);
}
