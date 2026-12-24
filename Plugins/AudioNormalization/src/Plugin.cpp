#include "AudioNormalizationMod.hpp"
#include "RSModsSdkMain.hpp"

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	// Never destroyed: the audio threads still run while the game exits.
	static auto& mod = *new AudioNorm::AudioNormalizationMod();
	return { &mod };
}
