#include "stdafx.h"
#include "PluginPatchWriter.hpp"

#include "Plugin/include/RSModsPatch.h"
#include "SitePatchGroup.hpp"

#include <utility>

static_assert(RS_PATCH_MAX_SITES <= MemUtil::PreparedPatchSet::MaxSites);

namespace {
	using Framework::PatchState;
	using Framework::InstructionPatch::CapturedSite;
	using Framework::InstructionPatch::CaptureResult;

	PatchState StateAfter(MemUtil::PatchResult result) {
		switch (result) {
		case MemUtil::PatchResult::Installed:
			return PatchState::Replaced;
		case MemUtil::PatchResult::Original:
			return PatchState::Original;
		default:
			return PatchState::Unresolved;
		}
	}

	// The game's other threads aren't stopped: pausing them is reserved for the allocator groups, and rsmods.patch
	// tells plugins to patch only code that isn't executing.
	class SiteGroupTransaction final : public Framework::PatchTransaction {
	public:
		SiteGroupTransaction(std::string description, std::vector<CapturedSite> sites)
			: description_(std::move(description)), sites_(std::move(sites)) {
			for (CapturedSite& site : sites_)
				site.name = description_.c_str();
		}

		PatchState Commit() override {
			CaptureResult captured;
			captured.sites = sites_;
			return StateAfter(group_.InstallCaptured(description_.c_str(), std::move(captured)));
		}

		PatchState Restore() override {
			const std::string action = description_ + " restore";
			return StateAfter(group_.Restore(action.c_str()));
		}

	private:
		// The sites' names point into it.
		const std::string description_;
		std::vector<CapturedSite> sites_;
		SitePatch::PatchedSiteGroup group_{ "PLUGIN PATCH" };
	};
}

std::unique_ptr<Framework::PatchTransaction> PluginPatchWriter::Open(std::string description,
	std::vector<Framework::InstructionPatch::CapturedSite> sites) {
	return std::make_unique<SiteGroupTransaction>(std::move(description), std::move(sites));
}
