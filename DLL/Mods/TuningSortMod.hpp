#pragma once

#include "../Framework/Framework.hpp"

// "Sort by tuning" in the song lists: one group per tuning in the game's order, or the order of RSMods' tuning file.
class TuningSortMod : public Framework::IMod {
public:
	MOD_ID(TuningSortMod)
	Framework::SettingDefs Settings() const override;
	void OnInitialize(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
};
