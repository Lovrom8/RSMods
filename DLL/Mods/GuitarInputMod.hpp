#pragma once

#include "../Framework/Framework.hpp"

// Reads the guitar for the input chain, so a plugin that edits it needs no hook of its own. Without such a plugin the
// game isn't touched.
class GuitarInputMod final : public Framework::IMod {
public:
	MOD_ID(GuitarInputMod)

	std::vector<std::string_view> ClaimsExclusive() const override { return { Framework::kInputTapClaim }; }

	// The last to get the claim: a mod with a tap of its own knows its input better.
	int Priority() const override { return (std::numeric_limits<int>::min)(); }

	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
};
