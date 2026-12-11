#include "../../AudioOutputPolicy.hpp"

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace {
	int failures = 0;

	// Stands in for CSimpleIniA: section|name -> value.
	struct FakeIni {
		std::map<std::string, std::string> values;

		const char* GetValue(const char* section, const char* name, const char* fallback) const {
			const auto found = values.find(std::string(section) + "|" + name);
			return found == values.end() ? fallback : found->second.c_str();
		}

		long GetLongValue(const char* section, const char* name, long fallback) const {
			const auto found = values.find(std::string(section) + "|" + name);
			return found == values.end() ? fallback : std::strtol(found->second.c_str(), nullptr, 10);
		}
	};

	void Check(const char* name, const FakeIni& ini, bool expected) {
		if (AudioOutputPolicy::UsesAsioOutput(ini) == expected) {
			std::cout << "  PASS  " << name << '\n';
			return;
		}

		++failures;
		std::cout << "  FAIL  " << name << '\n';
	}
}

int main() {
	Check("enabled ASIO output owns the output",
		{ { { "Config|EnableAsio", "1" }, { "Config|EnableWasapiOutputs", "0" },
			{ "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true);
	Check("an output driver alone owns the output",
		{ { { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true);
	Check("a blank output driver leaves the fix on",
		{ { { "Config|EnableAsio", "1" }, { "Asio.Output|Driver", " \t" } } }, false);
	Check("input-only ASIO leaves the fix on",
		{ { { "Config|EnableAsio", "1" }, { "Asio.Input.0|Driver", "Focusrite USB ASIO" },
			{ "Asio.Output|Driver", "" } } }, false);
	Check("disabled ASIO leaves the fix on",
		{ { { "Config|EnableAsio", "0" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, false);
	Check("RS_ASIO does not read EnableAsioOutput, so it is ignored",
		{ { { "Asio.Output|Driver", "Focusrite USB ASIO" }, { "Asio.Output|EnableAsioOutput", "0" } } }, true);
	Check("WASAPI output wins when enabled",
		{ { { "Config|EnableWasapiOutputs", "1" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, false);
	Check("the WASAPI prompt value does not override the ASIO output",
		{ { { "Config|EnableWasapiOutputs", "-1" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true);
	Check("no output section leaves the fix on",
		{ { { "Config|EnableAsio", "1" }, { "Config|EnableWasapiOutputs", "0" } } }, false);

	const auto modes = [](const char* name, int exclusive, int ultraLow, bool expectedExclusive, bool expectedUltraLow) {
		const auto decision = AudioOutputPolicy::NeedsAudioModeWrite(exclusive, ultraLow);
		const bool pass = decision.exclusiveMode == expectedExclusive && decision.ultraLowLatencyMode == expectedUltraLow;
		std::cout << (pass ? "  PASS  " : "  FAIL  ") << name << '\n';
		if (!pass)
			++failures;
	};
	modes("missing audio mode keys need writing", -1, -1, true, true);
	modes("audio mode keys already one need no writing", 1, 1, false, false);
	modes("only the non-one audio mode key needs writing", 1, 0, false, true);

	if (failures) {
		std::cout << failures << " audio output policy check(s) failed\n";
		return 1;
	}

	std::cout << "AudioOutputPolicy: all checks passed\n";
	return 0;
}
