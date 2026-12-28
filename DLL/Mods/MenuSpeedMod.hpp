#pragma once

#include "../Framework/Framework.hpp"

class MenuSpeedMod : public Framework::IMod {
public:
	MOD_ID(MenuSpeedMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;

private:
	void UpdateSpeed(bool songPlaying) const;

	int multiplier_ = 1;
	float lastSongTime_ = 0.f;
	ULONGLONG lastSongMove_ = 0;
};
