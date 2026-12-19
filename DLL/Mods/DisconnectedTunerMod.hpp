#pragma once

#include "../Framework/Framework.hpp"

// Lets players with no instrument input (Disconnected mode) choose to visit the pre-song tuner. The game normally
// skips it for them. When every player is disconnected, starting a song in a tuning they haven't handled yet asks
// "do you want to tune?". "Not now" plays the song and counts the tuning as handled. "Yes" opens the tuner (at the
// capo step for capo songs), and leaving it counts the tuning as handled. Calibration can't be opened from the tuner
// while disconnected. Handled tunings are kept for this session only.
class DisconnectedTunerMod : public Framework::IMod {
public:
	MOD_ID(DisconnectedTunerMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
