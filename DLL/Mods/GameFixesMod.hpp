#pragma once

#include "../Framework/Framework.hpp"

// Declares the switches for fixes the host applies itself (ModManager, dllmain), so the GUI lists them.
class GameFixesMod : public Framework::IMod {
public:
	MOD_ID(GameFixesMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext&) const override { return false; }
};
