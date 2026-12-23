#pragma once

#include "Framework/HookPoint.hpp"

// Where every rsmods.hooks jump enters the DLL.
namespace PluginHookStub {
	// Jumped to, not called, with the hook's Framework::HookPoint* on top of the game's stack.
	void Entry();

	// The game's thread, on the game's stack. Returns the frame the stub leaves by.
	Framework::HookFrame* __cdecl Dispatch(Framework::HookFrame* frame);
}
