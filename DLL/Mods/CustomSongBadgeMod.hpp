#pragma once

#include "../Framework/Framework.hpp"

// Shows a "CDLC" badge on custom songs in the song lists, where RS1 songs show "RS1".
class CustomSongBadgeMod : public Framework::IMod {
public:
	MOD_ID(CustomSongBadgeMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;

private:
	bool installed = false;
};
