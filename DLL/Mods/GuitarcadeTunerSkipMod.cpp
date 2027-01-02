#include "../stdafx.h"
#include "GuitarcadeTunerSkipMod.hpp"
#include "GuitarcadeTunerSkipPolicy.hpp"
#include "../EngineString.hpp"

#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

using Framework::GameVersion::Site;
using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
namespace Policy = GuitarcadeTunerSkipPolicy;

namespace {
	constexpr char kEnabled[] = "SkipGuitarcadeTuner";
	constexpr char kTag[] = "GUITARCADE TUNER SKIP";

	// Target functions called at the hooked sites.
	constexpr Site kJsonStringLookup{ "JSON string lookup", 0x008899F0, 0x489470 };
	constexpr Site kStringAssign{ "stlp_std::basic_string::_M_assign", 0x00407840, 0x007790 };

	// Hooked call sites: Guitarcade game list, leaderboard challenges, and Playnexts.
	constexpr Site kGamesListResolveCall{ "Guitarcade game list selection", 0x006072C8, 0x207D08 };
	constexpr Site kChallengesResolveCall{ "Guitarcade leaderboard challenge selection", 0x0060C81E, 0x20D3CE };
	constexpr Site kPlaynextsAssignCall{ "Guitarcade play-next selection", 0x005C126E, 0x1C29EE };

	struct Addresses {
		std::uintptr_t jsonStringLookup = 0;
		std::uintptr_t stringAssign = 0;
	};
	Addresses addresses;

	MemUtil::ManagedPatchSet patches;

	void AssignGameStageInPlace(EngineString* str) {
		if (!str)
			return;

		char* dst = EngineStrings::Data(str);
		if (!dst || !str->endOfStorage || str->endOfStorage < dst)
			return;

		const std::size_t capacity = static_cast<std::size_t>(str->endOfStorage - dst);
		if (capacity <= Policy::kGameStageId.size())
			return;

		std::memcpy(dst, Policy::kGameStageId.data(), Policy::kGameStageId.size());
		dst[Policy::kGameStageId.size()] = '\0';
		str->finish = dst + Policy::kGameStageId.size();
	}

	void __stdcall AfterJsonStringLookup(const char* jsonKey, EngineString* outStageId) {
		if (!jsonKey || !outStageId)
			return;

		if (!Policy::ShouldSkipResolveStageKey(jsonKey))
			return;

		AssignGameStageInPlace(outStageId);
	}

	void __stdcall RewritePlaynextsRange(const char** begin, const char** end) {
		if (!begin || !end || !*begin || !*end || *end < *begin)
			return;

		const std::string_view stage(*begin, static_cast<std::size_t>(*end - *begin));
		if (!Policy::ShouldSkipDirectStageId(stage))
			return;

		*begin = Policy::kGameStageId.data();
		*end = Policy::kGameStageId.data() + Policy::kGameStageId.size();
	}

	// Reads a string value from a JSON object: ECX = the object, EAX = const char* key, [ESP+4] = EngineString* out (caller-cleaned).
	__declspec(naked) void JsonStringLookupStub() {
		__asm {
			push eax
			mov edx, [esp + 8]
			push edx
			call dword ptr [addresses.jsonStringLookup]
			add esp, 4
			pop edx
			push eax
			mov ecx, [esp + 8]
			push ecx
			push edx
			call AfterJsonStringLookup
			pop eax
			ret
		}
	}

	// stlp_std::basic_string::_M_assign: EAX = dst, [ESP+4] = begin, [ESP+8] = end.
	__declspec(naked) void PlaynextsAssignStub() {
		__asm {
			push eax
			push ecx
			push edx
			lea eax, [esp + 20]
			push eax
			lea eax, [esp + 20]
			push eax
			call RewritePlaynextsRange
			pop edx
			pop ecx
			pop eax
			jmp dword ptr [addresses.stringAssign]
		}
	}

	MemUtil::PreparedPatchRequest CallRequest(const Site& site, std::uintptr_t expected, void (*stub)()) {
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(site));
		request.kind = MemUtil::PreparedPatchKind::Call;
		request.expectedTarget = expected;
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(stub);
		request.length = 5;
		return request;
	}
}

SettingDefs GuitarcadeTunerSkipMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Skip Guitarcade Tuner")
			.Default("on")
			.Hint("Skips the pre-song tuner when launching Guitarcade games (preserves Gone Wailin' calibration).")
			.Heading(Framework::SettingHeading::Tuning),
	};
}

bool GuitarcadeTunerSkipMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void GuitarcadeTunerSkipMod::OnEnabled(ModContext&) {
	addresses.jsonStringLookup = GameVersion::Resolve(kJsonStringLookup);
	addresses.stringAssign = GameVersion::Resolve(kStringAssign);
	if (!addresses.jsonStringLookup || !addresses.stringAssign)
		throw std::runtime_error("Guitarcade tuner skip: target functions did not resolve for this game version");

	std::vector<MemUtil::PreparedPatchRequest> requests;
	requests.push_back(CallRequest(kGamesListResolveCall, addresses.jsonStringLookup, &JsonStringLookupStub));
	requests.push_back(CallRequest(kChallengesResolveCall, addresses.jsonStringLookup, &JsonStringLookupStub));
	requests.push_back(CallRequest(kPlaynextsAssignCall, addresses.stringAssign, &PlaynextsAssignStub));

	if (patches.Install(kTag, requests) != MemUtil::PatchResult::Installed)
		throw std::runtime_error("Guitarcade tuner skip: could not patch Guitarcade call sites");

	LOG_INFO("(" << kTag << ") Installed" << std::endl);
}

void GuitarcadeTunerSkipMod::OnDisabled(ModContext&) {
	if (!patches.IsInstalled())
		return;

	if (patches.Restore(kTag) != MemUtil::PatchResult::Original)
		throw std::runtime_error("Guitarcade tuner skip: could not restore Guitarcade call sites");

	LOG_INFO("(" << kTag << ") Restored" << std::endl);
}

static Framework::ModRegistrar<GuitarcadeTunerSkipMod> _guitarcadeTunerSkipModReg;
