#pragma once

#include "../Framework/Framework.hpp"

class ScoreAttackReturnMod : public Framework::IMod {
public:
	MOD_ID(ScoreAttackReturnMod)
	bool IsEnabled(const Framework::ModContext&) const override;
	void OnEnabled(Framework::ModContext&) override;
	void OnDisabled(Framework::ModContext&) override;
#ifdef _DEBUG
	void OnTick(Framework::ModContext&) override;
#endif
};
