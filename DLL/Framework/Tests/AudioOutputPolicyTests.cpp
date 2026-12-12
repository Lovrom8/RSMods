#include "../../AudioOutputPolicy.hpp"
#include "../../Lib/Ini/SimpleIni.h"

#include <iostream>
#include <string_view>

namespace {
	int failures = 0;

	bool UsesAsioOutput(std::string_view text) {
		CSimpleIniA ini;
		if (ini.LoadData(text.data(), text.size()) < 0)
			return false;

		return AudioOutputPolicy::UsesAsioOutput(ini);
	}

	void Check(const char* name, std::string_view text, bool expected) {
		const bool actual = UsesAsioOutput(text);
		if (actual == expected) {
			std::cout << "  PASS  " << name << '\n';
			return;
		}

		++failures;
		std::cout << "  FAIL  " << name << '\n';
	}
}

int main() {
	Check("enabled ASIO output owns the output", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
[Asio.Output]
Driver=Focusrite USB ASIO
)", true);
	Check("an ASIO output driver with no other keys owns the output", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
[Asio.Output]
Driver=Focusrite USB ASIO
)", true);
	Check("blank output driver leaves the fix enabled", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
[Asio.Output]
Driver=
)", false);
	Check("input-only ASIO with WASAPI output leaves the fix enabled", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
[Asio.Input.0]
Driver=Focusrite USB ASIO
[Asio.Output]
Driver=
)", false);
	Check("disabled ASIO leaves the fix enabled", R"([Config]
EnableAsio=0
EnableWasapiOutputs=0
[Asio.Output]
Driver=Focusrite USB ASIO
)", false);
	Check("RS_ASIO does not read EnableAsioOutput, so it is ignored", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
[Asio.Output]
Driver=Focusrite USB ASIO
EnableAsioOutput=0
)", true);
	Check("WASAPI output wins when enabled", R"([Config]
EnableAsio=1
EnableWasapiOutputs=1
[Asio.Output]
Driver=Focusrite USB ASIO
)", false);
	Check("WASAPI prompt value does not override the ASIO output", R"([Config]
EnableAsio=1
EnableWasapiOutputs=-1
[Asio.Output]
Driver=Focusrite USB ASIO
)", true);
	Check("an INI with no output section leaves the fix enabled", R"([Config]
EnableAsio=1
EnableWasapiOutputs=0
)", false);

	if (failures) {
		std::cout << failures << " audio output policy check(s) failed\n";
		return 1;
	}

	std::cout << "AudioOutputPolicy: all checks passed\n";
	return 0;
}
