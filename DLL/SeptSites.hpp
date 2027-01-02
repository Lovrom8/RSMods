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

	// Uplay sign-in failure. The shared dialog call also handles credentials and keys.
	inline constexpr Span kUplaySessionError = { 0x00FBE760, "55 8B EC 83 EC 4C 53 56 57 8D 45 F4 33 DB 68" };
	inline constexpr Span kUplayErrorCall = { 0x0074D21C, "E8 CF 03 00 00 C7 43 04 00 00 00 00" };
	inline constexpr Span kUplayShowError = { 0x0074D5F0, "55 8B EC 83 EC 3C A1" };
	inline constexpr Span kUplayUnavailable = { 0x011BB040, "24 5B 33 36 31 31 37 5D" }; // $[36117]

	// The boot service's early setup loads the frame budget here; the span runs through the 30.0 operand.
	inline constexpr Span kFrameBudgetLoad = { 0x005A43CF, "DD 05 @01224428 8B 46 04 DD 98 B0 00 00 00" };

	// The boot update's timer branch and audio service release, and the menu setup step's teardown flag check.
	inline constexpr Span kBootCacheTimer = { 0x005A4464, "80 7E 2F 00 D9 EE DD 5E 38 0F 85 56 02 00 00" };
	inline constexpr Span kBootAudioRelease = { 0x005A46C9, "85 FF 0F 84 BC 04 00 00" };
	inline constexpr Span kBootMenuCleanup = { 0x005A5A32, "38 43 2F 0F 85 6B 02 00 00 A1 @0135F564 C6 43 2F 01" };

	// The boot phase switch, mov eax,[esi+48h]; cmp eax,3; ja, and the menu-init package step switch,
	// mov eax,[ebx+28h]; inc eax; cmp eax,0Ah; ja.
	inline constexpr Span kBootPhaseRead = { 0x005A4B8D, "8B 46 48 83 F8 03 77 45" };
	inline constexpr Span kBootMountStepRead = { 0x005A5CB6, "8B 43 28 40 83 F8 0A 0F 87" };

	// The file system's open (bool open(path, out*), thiscall).
	inline constexpr Span kVfsOpen = { 0x0089DA50, "55 8B EC 83 E4 F8 83 EC 74" };

	// The loft's first light set during registration, and the function that sets a camera's view frustum.
	inline constexpr Span kBootLoftLight = { 0x00775304, "83 7F 14 00 75 0C 6A 00 6A 00 53 33 C0 E8 5A 00 00 00" };
	inline constexpr Span kCameraFrustumSetter = { 0x009D90C0, "55 8B EC 51 D9 42 10" };

	// The open function for menu movie files, through its stack cookie operand, and the file methods TitleFade calls.
	inline constexpr Span kGfxOpenEx = { 0x00C30330, "55 8B EC 83 E4 F8 83 EC 1C A1 @0125B240" };
	inline constexpr Span kGfxTell = { 0x00C30500, "8B 49 08 8B 01 8B 50 0C FF D2 33 D2 C3" };
	inline constexpr Span kGfxLength = { 0x00C30510, "8B 49 08 8B 01 8B 50 24 FF E2" };
	inline constexpr Span kGfxRead = { 0x00C30530, "55 8B EC 56 8B F1 83 7E 08 00" };
	inline constexpr Span kGfxSeek = { 0x00C305E0, "55 8B EC 83 79 08 00 75 07 83 C8 FF 5D C2 08 00 8B 45 0C 8B 49 08 56 8B 31 50 8B 45 08 99 52 8B 56 20 50 FF D2 0F B6 C0 5E 5D C2 08 00" };

	// Score Attack return: the screen transition's entry, the transient database flag setter, the Learn a Song
	// button's flag clear and transition call, and the LAS options call into Score Attack. Each call span ends
	// at the call to the transition.
	inline constexpr Span kStageTransition = { 0x0076DD90, "55 8B EC 83 E4 F8 83 EC 14 53 56 57 8B F8 A1 @01357654 85 C0 74 03 8B 40 10 83 78 20 06 74 33" };
	inline constexpr Span kGameModeFlagSetter = { 0x0041B9E0, "55 8B EC 51 56 57 8D 45 08 50 8B 45 08 E8 3E 02 00 00 8B 7D 08 85 FF 74 6B 8B 55 0C 8D 4D 08 51 8B 0C 95 @012F589C" };
	inline constexpr Span kLearnASongFlagClearCall = { 0x00692F80, "A1 @013604CC 85 C0 74 11 8B 40 14 85 C0 74 0A 6A 00 6A 00 50 E8 46 8A D8 FF" };
	inline constexpr Span kLearnASongTransitionCall = { 0x00692FA4, "51 8B 0D @0135F62C 8B C4 C7 00 00 00 00 00 8B 41 28 8D 54 24 38 52 50 8D 44 24 28 E8 CB AD 0D 00" };
	inline constexpr Span kLasToScoreAttackCall = { 0x0064495B, "51 8B 0D @0135F62C 8B C4 66 89 9F 68 04 00 00 89 18 8B 41 28 8D 55 CC 52 50 8D 45 E4 E8 13 94 12 00" };

	// Pitch detection: the search of the interval from the strongest lag L to L+1, from its load of the note table
	// through the loop's branch back. The table index operand (offset 9) is [L-1]; the interval's own lower
	// lag is [L], so the pitch it reports is one lag step sharp. The interval before L reads [L-1] correctly.
	inline constexpr Span kPeakSecondInterval = { 0x004E152D, "8B 87 B0 05 00 00 D9 44 B0 FC D9 44 24 30 DC 0D @01224430 DE E9 D9 5C 24 2C D9 5C 24 20 EB 02 DD D8 42 89 54 24 30 3B D3 0F 8C 71 FF FF FF" };

	// Detection tweaker: the function that returns the pitch tolerance for a note, the one that judges a played note's
	// timing, and the store of the tuner's tolerance when it moves to a string.
	inline constexpr Span kPitchToleranceGetter = { 0x004E58E0, "55 8B EC 51 8B 46 04" };
	inline constexpr Span kNoteTimingCheck = { 0x007B8820, "55 8B EC 83 EC 38" };
	inline constexpr Span kTunerToleranceStore = { 0x005B04A2, "D9 9E 88 01 00 00" };

	// The float 33.0 the bass checks compare a note against, and its three loads: the precision tuner's check, the check
	// on the note history and the calibration meter's. Nothing else reads it.
	inline constexpr Span kBassThresholdConstant = { 0x01224640, "00 00 04 42" };
	inline constexpr Span kBassThresholdPrecisionRead = { 0x00402399, "D9 05 @01224640 D8 58 04 83 C4 04 DF E0 F6 C4 41 0F 85" };
	inline constexpr Span kBassThresholdHistoryRead = { 0x004023E4, "D9 05 @01224640 8B F0 B9 F4 01 00 00 8D 7C 24 14 F3 A5 D8 5C 24 18 DF" };
	inline constexpr Span kBassThresholdCalibrationRead = { 0x005EF3CA, "D9 05 @01224640 D8 D2 DF E0 F6 C4 41 0F 85" };

	// Live song headers: the getter for the root of the loaded song data (EAX is the database service, one stack
	// argument), the string intern pair (ECX is the text, ESI the interned value) and the setter that stores a string in
	// a JSON object (the result comes back through EDI).
	inline constexpr Span kStaticDataRoot = { 0x00894720, "55 8B EC 51 53 56 57 33 FF 89 7D FC 8B 48 20 8B 49 08 3B CF 74 20 8B 11 8B 42 5C" };
	inline constexpr Span kStringInterner = { 0x0087C470, "55 8B EC 83 E4 F8 83 EC 1C A1 @0125B240 33 C4 89 44 24 18 53 8B 5D 08 8D 44 24 04 56 89 44 24 18 8D 54 24 18 8B C1 57 89 54 24 20 8D 70 01" };
	inline constexpr Span kInternedStringRelease = { 0x0087C3D0, "80 3D @012E15FB 00 57 74 63 8B 3D @01358150 57" };
	inline constexpr Span kJsonStringWriter = { 0x00882790, "55 8B EC 56 33 C0 50 6A 0C E8 A2 75 07 00 8B F0 83 C4 08 85 F6 74 1D 8B 4D 10 8D 46 08 50 C7 46 04 00 00 00 00 C7 06 @011D89C8 E8 B0 9C FF FF 8B CE EB 02 33 C9 89 0F" };

	// The early-exit check of the function that lists the still locked reward songs (cmp byte ptr [edi+0x68], 0; jne
	// epilogue).
	// Patching the jne to an unconditional jmp skips both mission-locked bonus songs and Uplay RS2REWARD02.
	inline constexpr Span kLockedRewardSongsBranch = { 0x0050FF0E, "80 7F 68 00 0F 85 1A 04 00 00" };

	// Wait on missed notes. The Learn a Song game's per-frame update slot and its prologue, the function that sets and
	// clears the song's pause and freeze flags, through its active flags test (thiscall set, clear; ret 8), the getter
	// for the latest onset note (EAX is the player, the note comes back in EAX), the missed-note handler through its
	// store of the note's rating record at +0x28, and the timing judge's chord read (chord record at +0x1C, six MIDI
	// notes from +0x10).
	inline constexpr Span kLasGameTickSlot = { 0x011B3198, "@006233D0" };
	inline constexpr Span kLasGameTick = { 0x006233D0, "55 8B EC 83 E4 F8 83 EC 44 A1 @0125B240 33 C4 89 44 24 40 53 56 57" };
	inline constexpr Span kPauseFreezeFlagSetter = { 0x007DE070, "55 8B EC 83 EC 0C 53 56 57 8B 3D @0135F54C 8B F1 C7 45 F8 00 00 00 00 89 7D F4 85 FF 74 09 8B 07 8B 50 04 8B CF FF D2 0F B7 86 90 03 00 00 83 F8 04 72 09 C6 45 FF 01 83 F8 06 76 04 C6 45 FF 00 F6 46 0C 01 8B 5D 0C 8B 45 08 0F 84 87 00 00 00 A8 01 74 35 85 C0 74 1C 8B 4E 10 23 C8 3B C8" };
	inline constexpr Span kOnsetNote = { 0x0048DC40, "83 E8 00 57 74 11 48 74 07 B9 05 00 00 00 EB 09 B9 02 00 00 00 EB 02 33 C9 E8 A2 AE 05 00 85 C0 74 1C D9 05 @0119A1EC 8D 48 40 51 8B F8 D9 1C 24 C7 01 FF FF FF FF E8 A4 73 05 00 EB 03 83 C8 FF 3B 05 @012F6920 74 07 A3 @012F6920 5F C3" };
	inline constexpr Span kMissedBeatStore = { 0x007F2F10, "55 8B EC 51 53 8B 5D 08 57 56 E8 11 01 00 00 80 7E 44 00 C6 46 3C 00 74 15 8B 46 50 85 C0 74 0A 6A 00 E8 39 B4 FB FF 83 C4 04 C6 46 44 00 8B 7E 0C 89 7D 08 85 FF 0F 84 D1 00 00 00 80 7B 52 00 0F 85 C7 00 00 00 6A 2C FF 15 @010B75E0 83 C4 04 85 C0 74 07 E8 16 58 FC FF EB 02 33 C0 89 46 28" };
	inline constexpr Span kNoteTimingChordRead = { 0x007B8832, "8B 7E 1C 32 C0 83 CB FF 85 FF 0F 84 9C 01 00 00 39 5E 10 0F 8F 84 01 00 00 8D 55 E4 83 C7 10 C7 45 C8 06 00 00 00 8B 0F 3B CB" };

	inline constexpr Span kLearnASongMasteryCall = { 0x0044E6EA, "56 E8 A0 04 00 00 8B C6" };
	inline constexpr Span kLearnASongMasteryWriter = { 0x0044EB90, "55 8B EC 83 EC 58 A1 @0125B240 33 C5 89 45 F8 8B 45 08 53 56 89 45 C4 8B 40 0C 57 8B 78 18" };
	inline constexpr Span kLearnASongRestartCall = { 0x0062C650, "55 8B EC 51 E8 37 F8 FF FF" };
	inline constexpr Span kLearnASongRestart = { 0x0062BE90, "55 8B EC 83 E4 F8 83 EC 34 A1 @0125B240 33 C4 89 44 24 30 53 8B 1D @0135F54C 56 57 8B F9" };
}
