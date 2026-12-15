#pragma once

#include "../Framework/Framework.hpp"

class BothPlayersDisconnected : public Framework::IMod {
public:
	MOD_ID(BothPlayersDisconnected)
	Framework::SettingDefs Settings() const override;
	void OnInitialize(Framework::ModContext& c) override;
};
