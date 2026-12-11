#pragma once

#include <string_view>

namespace AudioOutputPolicy {
	struct AudioModeWriteDecision {
		bool exclusiveMode;
		bool ultraLowLatencyMode;
	};

	constexpr AudioModeWriteDecision NeedsAudioModeWrite(int exclusiveMode, int ultraLowLatencyMode) noexcept {
		return { exclusiveMode != 1, ultraLowLatencyMode != 1 };
	}

	template <typename Ini>
	bool UsesAsioOutput(const Ini& ini) {
		const std::string_view driver = ini.GetValue("Asio.Output", "Driver", "");
		const bool hasDriver = driver.find_first_not_of(" \t\r\n") != std::string_view::npos;
		const bool asioEnabled = ini.GetLongValue("Config", "EnableAsio", 1) != 0;
		const bool wasapiOutputsEnabled = ini.GetLongValue("Config", "EnableWasapiOutputs", 0) == 1;
		return hasDriver && asioEnabled && !wasapiOutputsEnabled;
	}
}
