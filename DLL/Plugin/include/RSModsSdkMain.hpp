#pragma once

// The plugin's one export, written for it: include this in exactly one source file, and define PluginMods. A second
// include fails to link with a duplicate RSModsPluginMain.

#include "RSModsSdk.hpp"

namespace RSModsSdk {
	// Defined by the plugin: the mods it registers, which must live as long as the game. Runs once, on MainThread,
	// and also outside the game when the manifest is dumped, so it touches no game memory.
	std::vector<Mod*> PluginMods();
}

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	try {
		return RSModsSdk::Start(host, RSModsSdk::PluginMods()) ? 1 : 0;
	}
	catch (...) {
		// A mod whose constructor throws: refuse to load rather than let the exception reach the host.
		return 0;
	}
}
