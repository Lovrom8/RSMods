#pragma once

#include "../Framework/Framework.hpp"

// The game's pitch detector reads one entry too high from its note table when the strongest autocorrelation lag is
// refined upwards, so the tuner and the in-song pitch read sharp by up to one lag step (about 4 cents on the low
// strings and up to about 12 on the high ones). Changing one byte in each build makes it read the right entry. The
// game's own note scoring does not use this value.
class TunerPitchFixMod : public Framework::IMod {
public:
	MOD_ID(TunerPitchFixMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
