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

	// Counts a note as hit or missed, through its stack cookie operand: hit in CL, player in EDX, note on the stack.
	inline constexpr Span kNoteJudged = { 0x007E6AD0, "55 8B EC 83 E4 C0 81 EC 34 02 00 00 A1 @0125B240" };

	// Copies Wwise's next rendered block to the audio device, and the music decoder's output function in its vtable.
	inline constexpr Span kOutputCallback = { 0x00EF6A80, "55 8B EC 56 8B 75 1C 57 8D 7E 10 57 FF 15 @010B707C 8B 86 AC 00 00 00 80 7C C6 2C 00" };
	inline constexpr Span kMusicDecoderOutputSlot = { 0x01124D98, "@00F29590" };

	// Keeps a capture packet for Wwise, up to 0x4000 bytes for an input, and the detector callback's read of what an input
	// is used for.
	inline constexpr Span kCaptureCallback = { 0x00C45DC0, "55 8B EC 51 53 56 8B 75 1C 57 8D 9E 4C 40 00 00 53 FF 15 @010B707C 0F B7 4E 24 0F AF 4D 10 8B 96 40 40 00 00 B8 00 40 00 00" };
	inline constexpr Span kCaptureInputMode = { 0x004EA4EE, "8B 45 08 83 F8 09 0F 87 0C 02 00 00 8B 0C 85 @013577B0" };

	// The game's objects: goes through all of them, finds the holder of an object's setting, changes a setting, and
	// resizes an object the game moves itself.
	inline constexpr Span kListObjects = { 0x0094CD50, "55 8B EC 51 8B 0D @0137C60C 8B 01 8B 50 3C 53" };
	inline constexpr Span kSettingHolder = { 0x00942DC0, "55 8B EC 53 8B 5D 08 56 8D 4B 08 57 8B F8 8B 41" };
	inline constexpr Span kChangeSetting = { 0x00942AC0, "55 8B EC 83 EC 08 53 8B 5D 08 56 8D 45 FC 50 51" };
	inline constexpr Span kResizeMoving = { 0x007AE2C0, "55 8B EC 83 E4 F8 51 53 56 8B F0 8B 86 D8 00 00 00 B3 01 C1 E8 07 57 84 C3" };

	// How the game recolours an object: gets its model, lists the shapes it is made of, in the middle of a function, and
	// frees that list.
	inline constexpr Span kModelOfObject = { 0x0048C4E0, "55 8B EC A1 @0135FBFC 83 EC 10 85 C0 74 07 8B 48 04 85 C9 75 0C C7 07 00 00 00 00 8B C7 8B E5 5D C3" };
	inline constexpr Span kListShapes = { 0x0048CB94, "C7 45 D4 @0121CAB4 8B 06 8B 50 5C 51 68 @012F3F28 8B CE FF D2" };
	inline constexpr Span kFreeShapes = { 0x00C377C0, "56 57 8B F9 8B 77 04 C7 07 @011C5364 85 F6 74 10 8B 17 8B 42 08 56" };

	// Fades of the whole picture, there and back.
	inline constexpr Span kSaturationFade = { 0x00404800, "55 8B EC 51 A1 @0135FBFC 85 C0 74 05 8B 48 04 EB 02 33 C9 8B 01 8B 50 3C 68 16 98 00 01 FF D2" };
	inline constexpr Span kColorFade = { 0x00404770, "55 8B EC A1 @0135FBFC 83 EC 10 85 C0 74 05 8B 48 04 EB 02 33 C9 8B 01 8B 50 3C 68 16 98 00 01 FF D2" };
}
