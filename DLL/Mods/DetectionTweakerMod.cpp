#include "../stdafx.h"
#include "DetectionTweakerMod.hpp"
#include "DetectionTweakerPolicy.hpp"
#include "../Framework/ModRegistry.hpp"
#include "../LnpSiteCheck.hpp"
#include "../LnpSites.hpp"
#include "../MemUtil.hpp"
#include "../SeptSites.hpp"

#include <atomic>
#include <stdexcept>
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
	bool g_hooksInstalled = false;
	void* g_getPitchToleranceGateway = nullptr;
	void* g_doNoteRatingGateway = nullptr;
	void* g_tunerSetStringFocusGateway = nullptr;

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
	// DSPAnalysis::GetPitchTolerance(int targetMidi): ESI = DSPAnalysis*, returns float in ST(0), ret 4.
	__declspec(naked) void Hook_GetPitchTolerance() {
		__asm {
			push dword ptr [esp + 4]
			call dword ptr [g_getPitchToleranceGateway]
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

	// noteRating::DoNoteRating: ESI = NoteRating* ([ESI+8] early bound, [ESI+12] late bound), ret 0.
	__declspec(naked) void Hook_DoNoteRating() {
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

			call dword ptr [g_doNoteRatingGateway]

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

	// PlayerTuner::SetStringFocus store: ST(0) holds tuner tolerance about to be stored to [ESI+0x188].
	__declspec(naked) void Hook_TunerSetStringFocusStore() {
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
			jmp dword ptr [g_tunerSetStringFocusGateway]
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

	void InstallHooks() {
		if (g_hooksInstalled)
			return;

#if defined(_M_IX86)
		const uintptr_t pitchSite = GameVersion::CheckedSite(kTag, "GetPitchTolerance",
			SeptSites::kGetPitchTolerance, LnpSites::kGetPitchTolerance);
		const uintptr_t timingSite = GameVersion::CheckedSite(kTag, "DoNoteRating",
			SeptSites::kDoNoteRating, LnpSites::kDoNoteRating);
		const uintptr_t tunerSite = GameVersion::CheckedSite(kTag, "SetStringFocusStore",
			SeptSites::kTunerSetStringFocusStore, LnpSites::kTunerSetStringFocusStore);
		if (!pitchSite || !timingSite || !tunerSite)
			throw std::runtime_error("Detection Tweaker sites are unavailable on this game build");

		std::vector<unsigned char> pitchBytes;
		std::vector<unsigned char> timingBytes;
		std::vector<unsigned char> tunerBytes;
		if (!ExpandSiteBytes(SeptSites::kGetPitchTolerance, LnpSites::kGetPitchTolerance, pitchBytes)
			|| !ExpandSiteBytes(SeptSites::kDoNoteRating, LnpSites::kDoNoteRating, timingBytes)
			|| !ExpandSiteBytes(SeptSites::kTunerSetStringFocusStore, LnpSites::kTunerSetStringFocusStore, tunerBytes)) {
			throw std::runtime_error("Detection Tweaker failed to expand expected site bytes");
		}

		MemUtil::PreparedPatchRequest requests[3]{};
		requests[0].address = reinterpret_cast<LPVOID>(pitchSite);
		requests[0].kind = MemUtil::PreparedPatchKind::Jump;
		requests[0].expectedBytes = pitchBytes;
		requests[0].replacementTarget = reinterpret_cast<uintptr_t>(&Hook_GetPitchTolerance);
		requests[0].captureNativeEntry = true;

		requests[1].address = reinterpret_cast<LPVOID>(timingSite);
		requests[1].kind = MemUtil::PreparedPatchKind::Jump;
		requests[1].expectedBytes = timingBytes;
		requests[1].replacementTarget = reinterpret_cast<uintptr_t>(&Hook_DoNoteRating);
		requests[1].captureNativeEntry = true;

		requests[2].address = reinterpret_cast<LPVOID>(tunerSite);
		requests[2].kind = MemUtil::PreparedPatchKind::Jump;
		requests[2].expectedBytes = tunerBytes;
		requests[2].replacementTarget = reinterpret_cast<uintptr_t>(&Hook_TunerSetStringFocusStore);
		requests[2].captureNativeEntry = true;

		if (!g_patches.Prepare(requests)) {
			g_patches.Report(kTag);
			throw std::runtime_error("Detection Tweaker failed to prepare patch set");
		}

		g_getPitchToleranceGateway = g_patches.NativeEntry(0);
		g_doNoteRatingGateway = g_patches.NativeEntry(1);
		g_tunerSetStringFocusGateway = g_patches.NativeEntry(2);
		if (!g_getPitchToleranceGateway || !g_doNoteRatingGateway || !g_tunerSetStringFocusGateway)
			throw std::runtime_error("Detection Tweaker failed to allocate hook gateways");

		const auto result = g_patches.Commit();
		g_patches.Report(kTag);
		if (result != MemUtil::PatchResult::Installed)
			throw std::runtime_error("Detection Tweaker failed to commit hooks");

		g_hooksInstalled = true;
		LOG_INFO("(" << kTag << ") Installed pitch, timing, and tuner tolerance hooks" << std::endl);
#else
		throw std::runtime_error("Detection Tweaker hooks require x86");
#endif
	}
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
