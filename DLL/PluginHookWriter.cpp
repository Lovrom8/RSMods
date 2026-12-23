#include "stdafx.h"
#include "PluginHookWriter.hpp"

#include "PluginHookStub.hpp"

#include <format>
#include <vector>

static_assert(RS_HOOKS_MAX_SITES <= MemUtil::PreparedPatchSet::MaxSites);

namespace {
	using Framework::HookWrite;
	using Framework::NewHook;
	using Framework::kHookThunkSize;

	// The thunks jump through it, so their bytes don't depend on where they end up.
	void (*const g_stub)() = &PluginHookStub::Entry;

	std::uint32_t AddressOf(const void* object) {
		return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(object));
	}

	std::vector<unsigned char> Thunks(std::span<const NewHook> hooks) {
		std::vector<unsigned char> code;
		for (const NewHook& hook : hooks) {
			const auto thunk = Framework::HookThunk(AddressOf(hook.point), AddressOf(&g_stub));
			code.insert(code.end(), thunk.begin(), thunk.end());
		}
		return code;
	}

	std::vector<MemUtil::PreparedPatchRequest> Jumps(std::span<const NewHook> hooks, std::uintptr_t thunks) {
		std::vector<MemUtil::PreparedPatchRequest> requests;
		for (std::size_t i = 0; i < hooks.size(); ++i) {
			MemUtil::PreparedPatchRequest request{};
			request.address = reinterpret_cast<LPVOID>(hooks[i].site.address);
			request.kind = MemUtil::PreparedPatchKind::Jump;
			request.expectedBytes = hooks[i].site.original;
			request.replacementTarget = thunks + i * kHookThunkSize;
			request.captureNativeEntry = true;
			requests.push_back(request);
		}
		return requests;
	}

	HookWrite ResultOf(MemUtil::PatchResult result) {
		switch (result) {
		case MemUtil::PatchResult::Installed:
			return HookWrite::Placed;
		case MemUtil::PatchResult::Original:
			return HookWrite::RolledBack;
		default:
			return HookWrite::Unresolved;
		}
	}
}

HookWrite PluginHookWriter::Write(const std::string& description, std::span<const NewHook> hooks) {
	const std::string logName = "(PLUGIN HOOK) " + description;

	void* const thunks = MemUtil::AllocateCode(Thunks(hooks));
	if (!thunks) {
		LOG_ERROR(logName << " got no memory for its code (error " << GetLastError() << ")" << std::endl);
		return HookWrite::Unmovable;
	}

	MemUtil::PreparedPatchSet jumps;
	if (!jumps.Prepare(Jumps(hooks, reinterpret_cast<std::uintptr_t>(thunks)))) {
		jumps.Report(logName.c_str());
		MemUtil::FreeCode(thunks);
		return HookWrite::Unmovable;
	}

	// From here on the thunks and the moved instructions stay: once a jump is written, a thread can be in them.
	for (std::size_t i = 0; i < hooks.size(); ++i)
		hooks[i].point->original = AddressOf(jumps.NativeEntry(i));

	const HookWrite result = ResultOf(jumps.Commit());
	jumps.Report(logName.c_str());
	return result;
}
