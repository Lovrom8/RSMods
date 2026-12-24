#pragma once

#include "Framework/Framework.hpp"
#include "TestPaths.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

// The settings of one mod, for a test that a mod keeps its settings, and so the configurator its page.
namespace ManifestSettings {
	inline nlohmann::json Of(const nlohmann::json& manifest, std::string_view mod) {
		nlohmann::json settings = nlohmann::json::array();
		std::ranges::copy_if(manifest, std::back_inserter(settings), [&](const nlohmann::json& entry) {
			return entry["mod"].is_string() && entry["mod"].get<std::string>() == mod;
		});
		return settings;
	}

	// As the repository's mods.manifest.json has them.
	inline nlohmann::json Committed(std::string_view mod) {
		std::ifstream file(TestPaths::RepoRoot() / "mods.manifest.json");
		return Of(nlohmann::json::parse(file), mod);
	}

	// As the registered mods declare them.
	inline nlohmann::json Declared(std::string_view mod) {
		return Of(nlohmann::json::parse(Framework::SettingsSchema().DumpManifestJson()), mod);
	}
}
