#pragma once

#include "SiteText.hpp"

#include <cstdint>

// September 2022 sites, the counterparts of the LnpSites spans with the same names. The image loads at its fixed
// base, so sites are VAs and @VA is the absolute pointer itself.
namespace SeptSites {
	struct Span {
		uint32_t va;
		const char* bytes;
	};

	// Expand with base 0 writes each @VA operand as it is.
	using SiteText::Expand;

	// RSBootService::OnPreInit's frame budget load, through the 30.0 it loads.
	inline constexpr Span kFrameBudgetLoad = { 0x005A43CF, "DD 05 @01224428 8B 46 04 DD 98 B0 00 00 00" };

	// OnInit's boot timer branch and audio service release, and OnInit_Menu's teardown flag check.
	inline constexpr Span kBootCacheTimer = { 0x005A4464, "80 7E 2F 00 D9 EE DD 5E 38 0F 85 56 02 00 00" };
	inline constexpr Span kBootAudioRelease = { 0x005A46C9, "85 FF 0F 84 BC 04 00 00" };
	inline constexpr Span kBootMenuCleanup = { 0x005A5A32, "38 43 2F 0F 85 6B 02 00 00 A1 @0135F564 C6 43 2F 01" };

	// The boot phase switch, mov eax,[esi+48h]; cmp eax,3; ja, and the menu-init package step switch,
	// mov eax,[ebx+28h]; inc eax; cmp eax,0Ah; ja.
	inline constexpr Span kBootPhaseRead = { 0x005A4B8D, "8B 46 48 83 F8 03 77 45" };
	inline constexpr Span kBootMountStepRead = { 0x005A5CB6, "8B 43 28 40 83 F8 0A 0F 87" };

	// The file system's open (bool open(path, out*), thiscall).
	inline constexpr Span kVfsOpen = { 0x0089DA50, "55 8B EC 83 E4 F8 83 EC 74" };

	// The loft's first light set during registration, and NiCamera::SetViewFrustum.
	inline constexpr Span kBootLoftLight = { 0x00775304, "83 7F 14 00 75 0C 6A 00 6A 00 53 33 C0 E8 5A 00 00 00" };
	inline constexpr Span kSetViewFrustum = { 0x009D90C0, "55 8B EC 51 D9 42 10" };

	// NiGFxFile OpenEx through its stack cookie operand, and the file methods TitleFade calls.
	inline constexpr Span kGfxOpenEx = { 0x00C30330, "55 8B EC 83 E4 F8 83 EC 1C A1 @0125B240" };
	inline constexpr Span kGfxTell = { 0x00C30500, "8B 49 08 8B 01 8B 50 0C FF D2 33 D2 C3" };
	inline constexpr Span kGfxLength = { 0x00C30510, "8B 49 08 8B 01 8B 50 24 FF E2" };
	inline constexpr Span kGfxRead = { 0x00C30530, "55 8B EC 56 8B F1 83 7E 08 00" };
	inline constexpr Span kGfxSeek = { 0x00C305E0, "55 8B EC 83 79 08 00 75 07 83 C8 FF 5D C2 08 00 8B 45 0C 8B 49 08 56 8B 31 50 8B 45 08 99 52 8B 56 20 50 FF D2 0F B6 C0 5E 5D C2 08 00" };

	// Score Attack return: the screen transition's entry, the transient database flag setter, the Learn a Song
	// button's flag clear and transition call, and the LAS options call into Score Attack. Each call span ends
	// at the call to the transition.
	inline constexpr Span kStageTransition = { 0x0076DD90, "55 8B EC 83 E4 F8 83 EC 14 53 56 57 8B F8 A1 @01357654 85 C0 74 03 8B 40 10 83 78 20 06 74 33" };
	inline constexpr Span kSetGameSectionFlag = { 0x0041B9E0, "55 8B EC 51 56 57 8D 45 08 50 8B 45 08 E8 3E 02 00 00 8B 7D 08 85 FF 74 6B 8B 55 0C 8D 4D 08 51 8B 0C 95 @012F589C" };
	inline constexpr Span kSwitchToLasFlagCall = { 0x00692F80, "A1 @013604CC 85 C0 74 11 8B 40 14 85 C0 74 0A 6A 00 6A 00 50 E8 46 8A D8 FF" };
	inline constexpr Span kSwitchToLasCall = { 0x00692FA4, "51 8B 0D @0135F62C 8B C4 C7 00 00 00 00 00 8B 41 28 8D 54 24 38 52 50 8D 44 24 28 E8 CB AD 0D 00" };
	inline constexpr Span kLasToScoreAttackCall = { 0x0064495B, "51 8B 0D @0135F62C 8B C4 66 89 9F 68 04 00 00 89 18 8B 41 28 8D 55 CC 52 50 8D 45 E4 E8 13 94 12 00" };

	// NoteDetection::DSP::CalcPeakFrequency, the search of the interval from the strongest lag L to L+1, from its load of
	// the note table through the loop's branch back. The table index operand (offset 9) is [L-1]; the interval's own lower
	// lag is [L], so the pitch it reports is one lag step sharp. The interval before L reads [L-1] correctly.
	inline constexpr Span kPeakSecondInterval = { 0x004E152D, "8B 87 B0 05 00 00 D9 44 B0 FC D9 44 24 30 DC 0D @01224430 DE E9 D9 5C 24 2C D9 5C 24 20 EB 02 DD D8 42 89 54 24 30 3B D3 0F 8C 71 FF FF FF" };

	// Detection tweaker: DSPAnalysis::GetPitchTolerance, noteRating::DoNoteRating, and PlayerTuner::SetStringFocus store.
	inline constexpr Span kGetPitchTolerance = { 0x004E58E0, "55 8B EC 51 8B 46 04" };
	inline constexpr Span kDoNoteRating = { 0x007B8820, "55 8B EC 83 EC 38" };
	inline constexpr Span kTunerSetStringFocusStore = { 0x005B04A2, "D9 9E 88 01 00 00" };

	// The float 33.0 the bass checks compare a note against, and its three loads: the precision tuner's check, the check
	// on the note history and the calibration meter's. Nothing else reads it.
	inline constexpr Span kBassThresholdConstant = { 0x01224640, "00 00 04 42" };
	inline constexpr Span kBassThresholdPrecisionRead = { 0x00402399, "D9 05 @01224640 D8 58 04 83 C4 04 DF E0 F6 C4 41 0F 85" };
	inline constexpr Span kBassThresholdHistoryRead = { 0x004023E4, "D9 05 @01224640 8B F0 B9 F4 01 00 00 8D 7C 24 14 F3 A5 D8 5C 24 18 DF" };
	inline constexpr Span kBassThresholdCalibrationRead = { 0x005EF3CA, "D9 05 @01224640 D8 D2 DF E0 F6 C4 41 0F 85" };

	// In-song tuner: NoteDetection::GetTuningNote (input id in EDX, MIDI note as a float in ST0, -1.0 without a
	// pitch) and the two detector getters it calls, root +0x10 -> +0x4 DSP and +0x8 analysis, each with the root.
	inline constexpr Span kTuningNote = { 0x004E92E0, "56 8B CA E8 68 F8 FF FF 8B CA 8B F0 E8 0F F8 FF FF 85 F6 74 39 85 C0 74 35 8B 48 04 85 C9 74 26 D9 05 @0119AA60 D8 99 94 0D 00 00 DF E0 F6 C4 41 74 1B D9 05 @0122437C D8 99 E8 0C 00 00 DF E0 F6 C4 41 74 08 D9 86 98 0D 00 00 5E C3 D9 05 @0118F90C 5E C3" };
	inline constexpr Span kTuningNoteDsp = { 0x004E8B50, "83 F9 05 74 11 33 C0 39 0C 85 @013577B0 74 09 40 83 F8 0A 7C F1 33 C0 C3 83 F8 FF 74 F8 85 C9 75 0A A1 @0135F57C 8B 40 10 EB 0E 83 F9 02 75 E5 8B 0D @0135F57C 8B 41 14 85 C0 74 D8 8B 40 04 C3" };
	inline constexpr Span kTuningNoteAnalysis = { 0x004E8B00, "83 F9 05 74 11 33 C0 39 0C 85 @013577B0 74 09 40 83 F8 0A 7C F1 33 C0 C3 83 F8 FF 74 F8 85 C9 75 0A A1 @0135F57C 8B 40 10 EB 0E 83 F9 02 75 E5 8B 0D @0135F57C 8B 41 14 85 C0 74 D8 8B 40 08 C3" };

	// Live song headers: DatabaseService::GetStaticDataRoot (EAX is the service, one stack argument), the string intern
	// pair (ECX is the text, ESI the interned value) and JSON::Object::SetString (the result comes back through EDI).
	inline constexpr Span kStaticDataRoot = { 0x00894720, "55 8B EC 51 53 56 57 33 FF 89 7D FC 8B 48 20 8B 49 08 3B CF 74 20 8B 11 8B 42 5C" };
	inline constexpr Span kInternString = { 0x0087C470, "55 8B EC 83 E4 F8 83 EC 1C A1 @0125B240 33 C4 89 44 24 18 53 8B 5D 08 8D 44 24 04 56 89 44 24 18 8D 54 24 18 8B C1 57 89 54 24 20 8D 70 01" };
	inline constexpr Span kInternedStringRelease = { 0x0087C3D0, "80 3D @012E15FB 00 57 74 63 8B 3D @01358150 57" };
	inline constexpr Span kJsonSetString = { 0x00882790, "55 8B EC 56 33 C0 50 6A 0C E8 A2 75 07 00 8B F0 83 C4 08 85 F6 74 1D 8B 4D 10 8D 46 08 50 C7 46 04 00 00 00 00 C7 06 @011D89C8 E8 B0 9C FF FF 8B CE EB 02 33 C9 89 0F" };
}
