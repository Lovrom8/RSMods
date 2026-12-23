// The plugin's entry point: one mod per script.
#include "RSModsSdkMain.hpp"
#include "LuaMod.hpp"

#include <deque>

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	// Never destroyed: the host calls the mods until the game exits.
	static auto& mods = *new std::deque<LuaMod>();
	std::vector<Mod*> registered;
	for (const auto& file : ScriptsIn(ScriptsFolder()))
		registered.push_back(&mods.emplace_back(file));

	return registered;
}
