#pragma once

#include "../Framework/Framework.hpp"

// Boot selection priority: configured name, then remembered id.
// Unreadable or absent profiles fall back to the native selector.
class ProfileAutoLoadMod : public Framework::IMod {
public:
	MOD_ID(ProfileAutoLoadMod)

	bool IsEnabled(const Framework::ModContext&) const override { return false; }
	Framework::SettingDefs Settings() const override;

	// Install selector hooks at DLL attach.
	static void Install();

	// Dispatch queued selection from EndScene on the game thread.
	static void OnFrame();

	// True after a player 1 profile selection call completes this session.
	static bool HasSelectedProfile();

	// Read on the game thread; an unavailable signed-in name is empty.
	static std::string SignedInProfileName(unsigned int player);
};
