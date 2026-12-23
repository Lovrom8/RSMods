#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Framework/PatchGroups.hpp"

// How rsmods.patch writes: each group of a plugin's sites is one MemUtil::PreparedPatchSet.
namespace PluginPatchWriter {
	// MainThread. Nothing is written until the transaction's Commit. `description` names the group in the log.
	std::unique_ptr<Framework::PatchTransaction> Open(std::string description,
		std::vector<Framework::InstructionPatch::CapturedSite> sites);
}
