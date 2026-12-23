#pragma once

#include "../Framework/Framework.hpp"

class UltrawideMod : public Framework::IMod {
public:
	MOD_ID(UltrawideMod)
	std::vector<std::string_view> ClaimsExclusive() const override {
		return { "loft-post-effects-state" };
	}

	void OnInitialize(Framework::ModContext& c) override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;

private:
	// Installs the byte-checked camera and composite changes as one prepared patch set.
	void EnsurePatched();

	bool patched = false;
	bool patchTerminal = false;
};
