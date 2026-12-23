#pragma once

#include "../Framework/Framework.hpp"

// Replaces the choices on Nonstop Play's PLAY TIME slider with a list from the settings, so a session can run for
// longer than 90 minutes, for an exact length, or with no limit. The choice is made in the game. The profile only
// ever holds a length the game itself understands (see NonStopPlayLengthPolicy::ToProfile), so turning the mod off or
// removing RSMods leaves a working profile; with no limit the session ends only when the player leaves it.
class NonStopPlayLengthMod : public Framework::IMod {
public:
	MOD_ID(NonStopPlayLengthMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
