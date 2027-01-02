#include "../stdafx.h"
#include "DetectionTweakerMod.hpp"
#include "DetectionTweakerPolicy.hpp"
#include "../Framework/ModRegistry.hpp"
#include "../LnpSiteCheck.hpp"
#include "../LnpSites.hpp"
#include "../MemUtil.hpp"
#include "../SeptSites.hpp"

#include <array>
#include <atomic>
#include <span>
#include <sstream>
#include <vector>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "DetectionTweakerEnabled";
	constexpr char kPitchScale[] = "PitchToleranceScale";
	constexpr char kTimingScale[] = "TimingWindowScale";
	constexpr char kTunerScale[] = "TunerToleranceScale";
	constexpr char kTag[] = "DETECTION TWEAKER";

	std::atomic<bool> g_active{ false };
	std::atomic<int> g_pitchScale{ DetectionTweakerPolicy::kPitchScaleDefault };
	std::atomic<int> g_timingScale{ DetectionTweakerPolicy::kTimingScaleDefault };
	std::atomic<int> g_tunerScale{ DetectionTweakerPolicy::kTunerScaleDefault };

	MemUtil::PreparedPatchSet g_patches;
	bool g_hooksAttempted = false;
	void* g_pitchToleranceGetterGateway = nullptr;
	void* g_noteTimingCheckGateway = nullptr;
	void* g_tunerToleranceStoreGateway = nullptr;

	void SyncSettings(const ModContext& ctx) {
		g_pitchScale.store(
			DetectionTweakerPolicy::ClampPitchScale(ctx.Int(kPitchScale)),
			std::memory_order_relaxed);
		g_timingScale.store(
			DetectionTweakerPolicy::ClampTimingScale(ctx.Int(kTimingScale)),
			std::memory_order_relaxed);
		g_tunerScale.store(
			DetectionTweakerPolicy::ClampTunerScale(ctx.Int(kTunerScale)),
			std::memory_order_relaxed);
	}

	float __cdecl ScalePitchTolerance(float stock) noexcept {
		return DetectionTweakerPolicy::ScaleTolerance(
			stock,
			g_active.load(std::memory_order_relaxed),
			g_pitchScale.load(std::memory_order_relaxed));
	}

	void __cdecl ApplyTimingBounds(float* ratingStruct, float* savedEarly, float* savedLate) noexcept {
		const float early = ratingStruct[2];
		const float late = ratingStruct[3];
		*savedEarly = early;
		*savedLate = late;

		const bool active = g_active.load(std::memory_order_relaxed);
		const int scale = g_timingScale.load(std::memory_order_relaxed);
		if (!active || scale == 100)
			return;

		ratingStruct[2] = DetectionTweakerPolicy::ScaleSignedBound(early, active, scale);
		ratingStruct[3] = DetectionTweakerPolicy::ScaleSignedBound(late, active, scale);
	}

	float __cdecl ScaleTunerTolerance(float stock) noexcept {
		return DetectionTweakerPolicy::ScaleTolerance(
			stock,
			g_active.load(std::memory_order_relaxed),
			g_tunerScale.load(std::memory_order_relaxed));
	}

#if defined(_M_IX86)
	// Pitch tolerance for a note: target MIDI note on the stack, ESI = the analysis object, returns float in ST(0), ret 4.
	__declspec(naked) void Hook_PitchToleranceGetter() {
		__asm {
			push dword ptr [esp + 4]
			call dword ptr [g_pitchToleranceGetterGateway]
			sub esp, 4
			fstp dword ptr [esp]
			push eax
			push ecx
			push edx
			push dword ptr [esp + 12]
			call ScalePitchTolerance
			add esp, 4
			pop edx
			pop ecx
			pop eax
			add esp, 4
			ret 4
		}
	}

	// Judges a note's timing: ESI = its rating record ([ESI+8] early bound, [ESI+12] late bound), ret 0.
	__declspec(naked) void Hook_NoteTimingCheck() {
		__asm {
			sub esp, 8
			push eax
			push ecx
			push edx
			lea eax, [esp + 16]
			push eax
			lea eax, [esp + 16]
			push eax
			push esi
			call ApplyTimingBounds
			add esp, 12
			pop edx
			pop ecx
			pop eax

			call dword ptr [g_noteTimingCheckGateway]

			push ecx
			mov ecx, [esp + 4]
			mov [esi + 8], ecx
			mov ecx, [esp + 8]
			mov [esi + 12], ecx
			pop ecx
			add esp, 8
			ret
		}
	}

	// The tuner moves to a string: ST(0) holds tuner tolerance about to be stored to [ESI+0x188].
	__declspec(naked) void Hook_TunerToleranceStore() {
		__asm {
			sub esp, 4
			fstp dword ptr [esp]
			push eax
			push ecx
			push edx
			push dword ptr [esp + 12]
			call ScaleTunerTolerance
			add esp, 4
			pop edx
			pop ecx
			pop eax
			add esp, 4
			jmp dword ptr [g_tunerToleranceStoreGateway]
		}
	}
#endif

	bool ExpandSiteBytes(const SeptSites::Span& sept, const LnpSites::Span& lnp, std::vector<unsigned char>& out) {
		if (GameVersion::IsLearnAndPlay())
			return LnpSites::Expand(lnp.bytes, static_cast<uint32_t>(GameVersion::ModuleBase()), out);

		if (GameVersion::IsSeptember2022())
			return SeptSites::Expand(sept.bytes, 0, out);

		return false;
	}

#if defined(_M_IX86)
	struct HookDef {
		const char* name;
		const SeptSites::Span& september;
		const LnpSites::Span& learnAndPlay;
		uintptr_t hook;
		void** gateway;
	};

	// The site's address when it matches this build, or 0 after one logged line.
	uintptr_t MatchSite(const HookDef& def, std::vector<unsigned char>& expectedBytes) {
		const uintptr_t address = GameVersion::CheckedSite(kTag, def.name, def.september, def.learnAndPlay);
		if (!address)
			return 0;

		if (!ExpandSiteBytes(def.september, def.learnAndPlay, expectedBytes)) {
			LOG_WARNING("(" << kTag << ") " << def.name << ": site bytes could not be expanded; this hook is off" << std::endl);
			return 0;
		}

		return address;
	}

	void LogInstalled(const HookDef (&defs)[DetectionTweakerPolicy::kHookSiteCount], const DetectionTweakerPolicy::HookPlan& plan) {
		std::ostringstream names;
		for (std::size_t i = 0; i < plan.count; ++i)
			names << " " << defs[static_cast<std::size_t>(plan.sites[i])].name;

		LOG_INFO("(" << kTag << ") Installed " << plan.count << " of " << DetectionTweakerPolicy::kHookSiteCount
			<< " hooks:" << names.str() << std::endl);
	}

	// Hooks every site that matches this build. A site that does not match turns off only its own slider.
	void InstallHooks() {
		if (g_hooksAttempted)
			return;

		g_hooksAttempted = true;

		const HookDef defs[DetectionTweakerPolicy::kHookSiteCount] = {
			{ "pitch-tolerance", SeptSites::kPitchToleranceGetter, LnpSites::kPitchToleranceGetter,
				reinterpret_cast<uintptr_t>(&Hook_PitchToleranceGetter), &g_pitchToleranceGetterGateway },
			{ "note-timing", SeptSites::kNoteTimingCheck, LnpSites::kNoteTimingCheck,
				reinterpret_cast<uintptr_t>(&Hook_NoteTimingCheck), &g_noteTimingCheckGateway },
			{ "tuner-tolerance", SeptSites::kTunerToleranceStore, LnpSites::kTunerToleranceStore,
				reinterpret_cast<uintptr_t>(&Hook_TunerToleranceStore), &g_tunerToleranceStoreGateway },
		};

		uintptr_t addresses[DetectionTweakerPolicy::kHookSiteCount]{};
		std::vector<unsigned char> expectedBytes[DetectionTweakerPolicy::kHookSiteCount];
		std::array<bool, DetectionTweakerPolicy::kHookSiteCount> matched{};
		for (std::size_t i = 0; i < DetectionTweakerPolicy::kHookSiteCount; ++i) {
			addresses[i] = MatchSite(defs[i], expectedBytes[i]);
			matched[i] = addresses[i] != 0;
		}

		const DetectionTweakerPolicy::HookPlan plan = DetectionTweakerPolicy::PlanHooks(matched);
		if (plan.count == 0) {
			LOG_WARNING("(" << kTag << ") No site matches this game build; the Detection Tweaker has no effect" << std::endl);
			return;
		}

		MemUtil::PreparedPatchRequest requests[DetectionTweakerPolicy::kHookSiteCount]{};
		for (std::size_t i = 0; i < plan.count; ++i) {
			const std::size_t site = static_cast<std::size_t>(plan.sites[i]);
			requests[i].address = reinterpret_cast<LPVOID>(addresses[site]);
			requests[i].kind = MemUtil::PreparedPatchKind::Jump;
			requests[i].expectedBytes = expectedBytes[site];
			requests[i].replacementTarget = defs[site].hook;
			requests[i].captureNativeEntry = true;
		}

		if (!g_patches.Prepare(std::span<MemUtil::PreparedPatchRequest>(requests, plan.count))) {
			g_patches.Report(kTag);
			LOG_ERROR("(" << kTag << ") The hooks could not be prepared; the Detection Tweaker has no effect" << std::endl);
			return;
		}

		bool gatewaysReady = true;
		for (std::size_t i = 0; i < plan.count; ++i) {
			void* gateway = g_patches.NativeEntry(i);
			*defs[static_cast<std::size_t>(plan.sites[i])].gateway = gateway;
			gatewaysReady = gatewaysReady && gateway != nullptr;
		}

		if (!gatewaysReady) {
			LOG_ERROR("(" << kTag << ") A hook gateway could not be allocated; the Detection Tweaker has no effect" << std::endl);
			return;
		}

		const auto result = g_patches.Commit();
		g_patches.Report(kTag);
		if (result != MemUtil::PatchResult::Installed) {
			LOG_ERROR("(" << kTag << ") The hooks could not be committed; the Detection Tweaker has no effect" << std::endl);
			return;
		}

		LogInstalled(defs, plan);
	}
#else
	void InstallHooks() {
		g_hooksAttempted = true;
		LOG_WARNING("(" << kTag << ") Detection Tweaker hooks require x86; it has no effect" << std::endl);
	}
#endif
}

SettingDefs DetectionTweakerMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Detection Tweaker")
			.Default("off")
			.Hint("Scale in-song pitch tolerance, note timing hit window, and tuner cents tolerance. Leave off for stock detection.")
			.Heading(Framework::SettingHeading::Practice),
		SettingDef::Numeric(kPitchScale, "Pitch Tolerance (%)")
			.Default("100")
			.Range(DetectionTweakerPolicy::kPitchScaleMin, DetectionTweakerPolicy::kPitchScaleMax)
			.Hint("Scales in-song pitch tolerance (50% = stricter, 100% = stock, 200% = wider).")
			.WithVisibleWhen(kEnabled),
		SettingDef::Numeric(kTimingScale, "Timing Hit Window (%)")
			.Default("100")
			.Range(DetectionTweakerPolicy::kTimingScaleMin, DetectionTweakerPolicy::kTimingScaleMax)
			.Hint("Scales in-song early/late note timing hit window (50% = stricter, 100% = stock, 200% = wider).")
			.WithVisibleWhen(kEnabled),
		SettingDef::Numeric(kTunerScale, "Tuner Tolerance (%)")
			.Default("100")
			.Range(DetectionTweakerPolicy::kTunerScaleMin, DetectionTweakerPolicy::kTunerScaleMax)
			.Hint("Scales tuner in-tune cents tolerance (25% = stricter, 100% = stock, 200% = wider).")
			.WithVisibleWhen(kEnabled),
	};
}

bool DetectionTweakerMod::IsEnabled(const ModContext& ctx) const {
	return ctx.IsOn(kEnabled);
}

void DetectionTweakerMod::OnEnabled(ModContext& ctx) {
	SyncSettings(ctx);
	InstallHooks();
	g_active.store(true, std::memory_order_relaxed);
}

void DetectionTweakerMod::OnDisabled(ModContext&) {
	g_active.store(false, std::memory_order_relaxed);
}

void DetectionTweakerMod::OnSettingsChanged(ModContext& ctx) {
	SyncSettings(ctx);
}

static Framework::ModRegistrar<DetectionTweakerMod> _detectionTweakerReg;
