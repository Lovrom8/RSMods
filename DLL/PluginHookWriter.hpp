#pragma once

#include <span>
#include <string>

#include "Framework/HookGroups.hpp"

// How rsmods.hooks writes: a group's jumps are one MemUtil::PreparedPatchSet, each to a thunk that names its point.
namespace PluginHookWriter {
	// MainThread. A Framework::WriteHooks.
	Framework::HookWrite Write(const std::string& description, std::span<const Framework::NewHook> hooks);
}
