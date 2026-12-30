#include "../stdafx.h"
#include "MenuSpeedGuitarcade.hpp"

#include <array>
#include <atomic>
#include <cstring>

#include "../MemUtil.hpp"

namespace {
	// The functions the minigame scripts call when a round begins and when they report its score.
	constexpr uintptr_t kGameStarted = 0x00784E50;
	constexpr uintptr_t kReportGameScore = 0x00795910;
	// push ebp / mov ebp,esp / and esp,align / sub esp,size
	constexpr std::array<unsigned char, 9> kGameStartedBytes{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xC0, 0x83, 0xEC, 0x38 };
	constexpr std::array<unsigned char, 9> kReportGameScoreBytes{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x08 };
	constexpr size_t kStolenBytes = 6;

	using ScriptFunction = int(__cdecl*)(void* state);

	struct RoundHooks {
		ScriptFunction originalStarted = nullptr;
		ScriptFunction originalScore = nullptr;

		std::atomic_bool live = false;
		std::unique_ptr<MemUtil::PreparedPatchSet> patches;
		bool installed = false;
	};

	RoundHooks hooks;

	int __cdecl GameStartedHook(void* state) {
		hooks.live.store(true);
		return hooks.originalStarted(state);
	}

	int __cdecl ReportGameScoreHook(void* state) {
		hooks.live.store(false);
		return hooks.originalScore(state);
	}

	bool Matches(uintptr_t address, const std::array<unsigned char, 9>& bytes) {
		return std::memcmp(reinterpret_cast<const void*>(address), bytes.data(), bytes.size()) == 0;
	}

	MemUtil::PreparedPatchRequest Request(uintptr_t address, uintptr_t replacement) {
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<void*>(address);
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.replacementTarget = replacement;
		request.captureNativeEntry = true;
		request.minimumLength = kStolenBytes;
		return request;
	}
}

bool MenuSpeedGuitarcade::Install() {
	if (hooks.patches)
		return hooks.installed;

	// The addresses are only known for this version.
	if (!GameVersion::IsSeptember2022()
		|| !Matches(kGameStarted, kGameStartedBytes) || !Matches(kReportGameScore, kReportGameScoreBytes)) {
		LOG_WARNING("(MENU SPEED) Guitarcade stays at normal speed on this game version" << std::endl);
		return false;
	}

	const std::array<MemUtil::PreparedPatchRequest, 2> requests{
		Request(kGameStarted, reinterpret_cast<uintptr_t>(&GameStartedHook)),
		Request(kReportGameScore, reinterpret_cast<uintptr_t>(&ReportGameScoreHook))
	};

	auto patches = std::make_unique<MemUtil::PreparedPatchSet>();
	patches->RequireThreadExclusion();
	if (!patches->Prepare(std::span(requests))) {
		patches->Report("(MENU SPEED) Guitarcade rounds");
		return false;
	}

	hooks.originalStarted = reinterpret_cast<ScriptFunction>(patches->NativeEntry(0));
	hooks.originalScore = reinterpret_cast<ScriptFunction>(patches->NativeEntry(1));

	const MemUtil::PatchResult result = patches->Commit();
	patches->Report("(MENU SPEED) Guitarcade rounds");
	hooks.installed = result == MemUtil::PatchResult::Installed;

	// A set that could not be fully undone may still be reached, so it is kept.
	if (result != MemUtil::PatchResult::Original)
		hooks.patches = std::move(patches);

	return hooks.installed;
}

bool MenuSpeedGuitarcade::RoundLive() {
	return !hooks.installed || hooks.live.load();
}

void MenuSpeedGuitarcade::Reset() {
	hooks.live.store(false);
}
