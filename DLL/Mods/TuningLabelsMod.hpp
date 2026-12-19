#pragma once

#include "../Framework/Framework.hpp"

// Names a tuning the game calls "CUSTOM TUNING" by its open-string notes, and shows the capo fret where the game says
// "Requires Capo". Both are swapped at the few calls that ask the game for that text.
class TuningLabelsMod : public Framework::IMod {
public:
	MOD_ID(TuningLabelsMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
};
