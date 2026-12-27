#pragma once

#include "../Framework/IMod.hpp"
#include "../Framework/ModContext.hpp"

class DetectionTweakerMod : public Framework::IMod {
public:
	MOD_ID(DetectionTweakerMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& ctx) const override;
	void OnEnabled(Framework::ModContext& ctx) override;
	void OnDisabled(Framework::ModContext& ctx) override;
	void OnSettingsChanged(Framework::ModContext& ctx) override;
};
