#pragma once

#include "../Framework/Framework.hpp"

class BothPlayersDisconnected : public Framework::IMod {
public:
	// The September hook replaces the native branch used by MultiplayerInputModeMod.
	static bool OwnsPlayerTwoReset();
	static void SuppressPlayerTwoReset(bool suppress);

	MOD_ID(BothPlayersDisconnected)
	Framework::SettingDefs Settings() const override;
	void OnInitialize(Framework::ModContext& c) override;
};
