#pragma once

#include "../Framework/Framework.hpp"

// Skips the pre-song Guitarcade tuner and transitions directly to Guitarcade_Game,
// while preserving Gone Wailin's baked-in volume calibration stage.
class GuitarcadeTunerSkipMod : public Framework::IMod {
public:
	MOD_ID(GuitarcadeTunerSkipMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
