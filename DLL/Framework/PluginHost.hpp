#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../Plugin/include/RSModsPlugin.h"

// The host side of the plugin ABI (DLL/Plugin/include): a plugin's mods become ordinary IMods in the registry, and
// every interface table is a thin wrapper over ModContext's binders. See Framework/docs/plugin-loader-plan.md.
namespace Framework::PluginHost {
	// ImGui's side of rsmods.imgui. Only the DLL links ImGui, so it provides these; until it does, the interface is
	// NULL and plugins skip their windows.
	struct ImGuiAccess {
		int versionNum = 0;
		void* (*context)() = nullptr;
		void (*allocators)(void** allocFn, void** freeFn, void** user) = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideImGui(const ImGuiAccess& access);

	// An interface and the major a plugin was given.
	struct InterfaceVersion {
		std::string name;
		std::uint32_t version = 0;

		bool operator==(const InterfaceVersion&) const = default;
	};

	// Whether this host has the interface at that major. rsmods.imgui counts only once it is provided.
	bool Offers(std::string_view name, std::uint32_t version);

	// Calls a plugin's RSModsPluginMain, the only time its mods may register. MainThread, after
	// Registry().InstantiatePending() and before the settings are first read, so a plugin's settings load with every
	// other mod's. Returns whether RSModsPluginMain accepted the host.
	bool RunPluginMain(RSPluginMainFn main, std::string_view pluginName, std::string_view hostVersion);

	// MainThread. What the last RunPluginMain handed its plugin, each once, in the order first asked for. Only calls
	// on the thread running RSModsPluginMain count, so a thread the plugin started doesn't add to it.
	const std::vector<InterfaceVersion>& LastGranted();
}
