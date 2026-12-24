#pragma once

#include <cstdint>
#include <memory>

#include "../Plugin/include/RSModsSdk.hpp"
#include "ModRegistry.hpp"
#include "PluginHost.hpp"

namespace Framework {
	// ModRegistrar for a mod of RSMods' own that derives from RSModsSdk::Mod, and so uses only what plugins have.
	// rsmods.imgui isn't offered yet when it registers.
	template <typename T>
	struct SdkModRegistrar {
		static std::int32_t RSCALL Main(const RSHost* host) {
			static T mod;
			return RSModsSdk::Start(host, { &mod }) ? 1 : 0;
		}

		// The host registers the mod itself, which leaves none to hand over.
		static std::unique_ptr<IMod> Create() {
			PluginHost::RunBuiltInMain(&Main);
			return nullptr;
		}

		PendingRegistration node{ &Create };
	};
}
