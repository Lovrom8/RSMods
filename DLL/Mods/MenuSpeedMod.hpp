#pragma once

#include "../Framework/Framework.hpp"

// Read at startup to patch the menu movies as they load, so setting changes apply on the next launch.
class MenuSpeedMod : public Framework::IMod {
public:
	MOD_ID(MenuSpeedMod)
	bool IsEnabled(const Framework::ModContext&) const override { return false; }
	Framework::SettingDefs Settings() const override;
};

namespace MenuSpeed {
	// How many times faster menu animations run; 1 when off or on an unknown executable.
	int Factor();
}
