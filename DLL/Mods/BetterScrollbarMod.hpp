#pragma once

#include "../Framework/Framework.hpp"

class BetterScrollbarMod : public Framework::IMod {
public:
	MOD_ID(BetterScrollbarMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnInitialize(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;

private:
	void DrawMenu();

	bool prevLeftDown = false;
	int nudgeStage = 0;
};
