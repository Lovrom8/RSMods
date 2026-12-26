#pragma once

#include "../Framework/Framework.hpp"

// The tuner and the calibration meter call a note a bass when it is below A1 (MIDI 33). A bass chart written an octave
// up, such as an A220 chart, plays notes above that and is not recognised. This raises the limit. In-song note scoring
// does not use it.
class BassDetectionThresholdMod : public Framework::IMod {
public:
	MOD_ID(BassDetectionThresholdMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
