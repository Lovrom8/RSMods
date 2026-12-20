#pragma once

#include "../Framework/Framework.hpp"

// Replaces Nonstop Play's session length with a custom length in hours and minutes, or with no limit at all, and
// leaves the game's own play time slider out of the Nonstop Play menu. With no limit the session only ends when the
// player leaves it, so the end-of-session results screen is never offered.
class NonStopPlayLengthMod : public Framework::IMod {
public:
	MOD_ID(NonStopPlayLengthMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
