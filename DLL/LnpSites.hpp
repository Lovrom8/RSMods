#pragma once

#include "SiteText.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// Sites are RVAs. @RVA expands to a relocated 32-bit module pointer.
namespace LnpSites {
	struct Span {
		uint32_t rva;
		const char* bytes;
	};

	// Expand with the live module base relocates each @RVA operand.
	using SiteText::Expand;

	// Uplay sign-in failure. The shared dialog call also handles credentials and keys.
	inline constexpr Span kUplaySessionError = { 0xBBEF60, "55 8B EC 83 EC 4C 53 56 57 8D 45 F4 33 DB 68" };
	inline constexpr Span kUplayErrorCall = { 0x34DCBC, "E8 CF 03 00 00 C7 43 04 00 00 00 00" };
	inline constexpr Span kUplayShowError = { 0x34E090, "55 8B EC 83 EC 3C A1" };
	inline constexpr Span kUplayUnavailable = { 0xDBC8C0, "24 5B 33 36 31 31 37 5D" }; // $[36117]

	inline constexpr Span kDirectInputCallbackArgument = {
		0x80112D, "68 @800E60 8D 96 8C 00 00 00 52 6A 00 50 8B 41 24 FF D0"
	};

	// Uplay dialog skips. Dialog and list vtables: per-frame update +0x18, transition start +0x6C, cancel +0x110.
	inline constexpr Span kUplayDialogCancel = { 0x2A9C20, "55 8B EC 83 E4 F8 83 EC 08 56 8B 35 @F6062C" };
	inline constexpr Span kUplayDialogIdRead = { 0x2A9C35, "8D B9 C0 02 00 00" };
	inline constexpr Span kUplayDialogTickSlot = { 0xDC4798, "@34DCF0" };
	inline constexpr Span kUplayDialogTransitionSlot = { 0xDC47EC, "@2A9150" };
	inline constexpr Span kUplayDialogCancelSlot = { 0xDC4890, "@2A9C20" };
	inline constexpr Span kUplayDialogTick = { 0x34DCF0, "55 8B EC 51 53 56 57 8B F1 E8" };
	inline constexpr Span kUplayTransitionBegin = { 0x2A9150, "55 8B EC 83 EC 08 8D 45 F8 50 81 C1 C0 02 00 00" };
	inline constexpr Span kUplayListTickSlot = { 0xDBD820, "@1DC090" };
	inline constexpr Span kUplayListTransitionSlot = { 0xDBD874, "@2A9150" };
	inline constexpr Span kUplayListCancelSlot = { 0xDBD918, "@2A9C20" };
	inline constexpr Span kUplayListTick = { 0x1DC090, "51 56 57 8B F1 E8" };
	inline constexpr Span kUplayConnectSkip = { 0x4B83C0, "8B 01 8B 90 00 02 00 00 FF D2" };
	// The connect service's +0x200 slot: the getter that returns its profile service at +0xC.
	inline constexpr Span kUplayProfileServiceSlot = { 0xDDD5DC, "@0010D0" };
	inline constexpr Span kUplayProfileServiceGetter = { 0x0010D0, "8B 41 0C C3" };
	inline constexpr Span kUplayDialogCloser = { 0x1A48F0, "55 8B EC 8B 45 08 8B 0D @F6062C 8B 51 10 50 52 E8 DA 9A 03 00 5D C2 04 00" };
	inline constexpr Span kUplayDialogCloserTarget = { 0x1DE3E0, "55 8B EC 83 E4 F8 83 EC 24 A1 @E5C240 33 C4" };
	inline constexpr Span kUplayWin32Skip = { 0x4CABE0, "C7 81 CC 00 00 00 04 00 00 00 83 3D @F75E90" };

	// The menu movie retry: movie setup, load update and the movie request it calls, whole signatures.
	inline constexpr Span kMenuMovieSetup = { 0x815EE0, "55 8B EC 83 E4 F8 83 EC 14 56 8B F1 80 BE 21 01 00 00 00" };
	inline constexpr Span kMenuLoadUpdate = { 0x19EF80, "55 8B EC 83 E4 F8 83 EC 14 8B 45 08 53 8B 58 0C 83 C3 04" };
	inline constexpr Span kMenuMovieRequest = { 0x8189E0, "55 8B EC 83 E4 F8 83 EC 08 56 8B F0 8B 4E" };

	// Bug prevention hooks: each span starts at the stolen bytes and runs on into the code the hook returns to.
	inline constexpr Span kAdvancedDisplayCrash = { 0x51E343, "8A 51 04 57 8B 7E 0C 88 10 2B 01 33 D2 F7 F7 FE 41 05 88 41 04" };
	inline constexpr Span kPortAudioInCrash = { 0x842C25, "83 7B 0C 01 0F 8C 75 02 00 00 8B 85 C8 FE FF FF 80 B8 DF 1B 00 00 00 75 0B" };
	inline constexpr Span kInvalidInputTreeCheck = { 0x570130, "85 DB 0F 84 98 00 00 00 8B 4D 0C 8B 41 10 8B 51 14 56 57 89 45 F4 89 55 F8" };
	// Starts before the jump-back address, so the span is an identity instead of a bare epilogue that
	// would match hundreds of functions. The epilogue itself is the last 7 bytes, at 0x5701D0.
	inline constexpr Span kInvalidInputTreeEmpty = { 0x5701C6, "85 C0 8B C7 78 02 8B C6 5F 5E 5B 8B E5 5D C2 08 00" };
	inline constexpr Span kCalibrationSampleCount = { 0x1EADF1, "8B 54 24 10 89 93 88 07 00 00 D9 6C 24 0E 85 C9 74 07 8B 01 8B 50 08 FF D2" };

	inline constexpr Span kSustainHoldQuietCheck = { 0x0E1B6F, "DC 1D @E25C38" };
	inline constexpr Span kSustainHoldCalculation = { 0x0DF0B0, "DC 1D @E25C38" };
	inline constexpr Span kSustainHold50 = { 0xE25C38, "00 00 00 00 00 00 49 40" };

	// Noise gate: the profile float reader (cdecl player, key, float* -> AL), the guitar class
	// resolver (player in ECX), the RTPC writer (string in EAX, float on the stack), and the
	// detector chain root +0x10/+0x14 -> +0x4 DSP whose +0xCE8 float is the live level.
	inline constexpr Span kGateProfileFloatReader = { 0x462020, "55 8B EC 83 EC 08 A1 @F614CC 53 56 57 50 8B" };
	// The profile float writer (cdecl player, key, float) and the input RTPC updater (cdecl player, gain, floor)
	// the saved-instrument apply calls; same bodies as the 2022 functions at 0x00862530 and 0x00589B60.
	inline constexpr Span kGateProfileFloatWriter = { 0x462570, "55 8B EC 83 E4 C0 83 EC 34 A1 @F614CC 53 56 57 50 8B 45 08 8D 7C 24 3C" };
	inline constexpr Span kGateInputRtpcs = { 0x18B2F0, "55 8B EC 83 EC 38 A1 @E5C240 33 C5 89 45 F8 8B 45 08 56 83 F8 05" };
	inline constexpr Span kGateGuitarClass = { 0x195620, "55 8B EC 83 E4 F8 83 EC 1C A1 @E5C240 33 C4" };
	inline constexpr Span kGateRtpcWriter = { 0x3CF5C0, "55 8B EC 51 57 8B F8 A1 @F58654 85 C0 0F 84" };
	inline constexpr Span kGateDetectorChain = { 0x0EA5B2, "A1 @F6057C 8B 40 10 EB 0E 83 F9 02 75 E5 8B 0D @F6057C 8B 41 14 85 C0 74 D8 8B 40 04" };
	inline constexpr Span kGateDetectorLevel = { 0x0E9AC9, "D8 99 E8 0C 00 00" };

	inline constexpr Span kCalibrationRms = { 0x0DF53D, "D9 05 @E260E0 83 C4 04" };
	inline constexpr Span kCalibrationMuteP1 = { 0x19327C, "E8 1F 3B F5 FF" };
	inline constexpr Span kCalibrationMuteP2 = { 0x1939AB, "E8 F0 33 F5 FF" };
	inline constexpr Span kCalibrationBeginInput = { 0x1EF8F0, "E8 1B 9B FF FF" };
	inline constexpr Span kCaptureInputList = { 0x843850, "33 C0 8D 8A 14 02 00 00 57 8D A4 24 00 00 00 00 80 79 FC 00 74 07 8B 39 39 77 0C 74 10 40 81 C1 14 02 00 00 83 F8 0A 7C E7 33 C0 5F C3 69 C0 14 02 00 00 8D 44 10 04 5F C3" };
	inline constexpr Span kCaptureInputActive = { 0x843983, "8B 88 10 02 00 00 85 C9 74 18 80 79 13 00 74 12 8B 01 D9 45 0C 8B 50 08 51 D9 1C 24 FF D2" };
	inline constexpr Span kCaptureInputName = { 0x845370, "8D 81 64 40 00 00 C3" };
	inline constexpr Span kCaptureGainWriter = { 0x8453A0, "55 8B EC 56 8B F1 8B 8E 48 40 00 00 B8 F0 D8 FF FF 85 C9 74 0F 6A 01 8D 45 08 50 51 E8 1F D0 22 00 83 C4 0C" };
	inline constexpr Span kCaptureEndpointVolume = { 0xA723EA, "83 B8 FC 01 00 00 00 74 40 83 7D 10 00 8B 80 FC 01 00 00 8B 55 0C 8B 08 75 12 52 50 8B 41 24 FF D0 85 C0 74 20 B8 FE D8 FF FF 5D C3 D9 02 6A 00 51 D9 1C 24 50 8B 41 1C FF D0" };
	inline constexpr Span kCaptureModeRead = { 0x1E9410, "55 8B EC 8B 8C 91 0C 03 00 00" };
	inline constexpr Span kCaptureModeTable = { 0x1E9427, "39 0C B5 @F587B0" };
	inline constexpr Span kCaptureRegistry = { 0xEB40E, "8B 42 34 B9 @F8C2D8 FF D0" };
	inline constexpr Span kCaptureVtable = { 0x844D3C, "C7 06 @E22FC0" };

	// Calibration hooks cover both gain paths, their hold timers, the second pass, and floor writers.
	inline constexpr Span kCalibrationGainRamp = { 0x1EE124, "E8 47 10 00 00" };
	inline constexpr Span kCalibrationGainPrompt = { 0x1EE2A0, "E8 CB 0E 00 00" };
	inline constexpr Span kCalibrationEnableRamp = { 0x1EE137, "E8 D4 B2 FF FF" };
	inline constexpr Span kCalibrationEnablePrompt = { 0x1EE2B3, "E8 58 B1 FF FF" };
	inline constexpr Span kCalibrationRampTimer = { 0x1EE10F, "E8 CC 10 00 00" };
	inline constexpr Span kCalibrationPromptTimer = { 0x1EE2D0, "E8 0B 0F 00 00" };
	inline constexpr Span kCalibrationIntensity = { 0x1F0160, "E8 DB CE FF FF" };
	inline constexpr Span kCalibrationFloorSample = { 0x1ED79B, "E8 40 CE EF FF" };
	inline constexpr Span kCalibrationClosingTimer = { 0x1ECD8A, "D9 05 @D99904" };
	inline constexpr Span kCalibrationFloorRTPC = { 0x1ED7F5, "E8 C6 1D 1E 00" };
	inline constexpr Span kCalibrationFloorProfile = { 0x1ED825, "E8 46 4D 27 00" };
	inline constexpr Span kCalibrationMultiplayerP1RTPC = { 0x1932BE, "E8 FD C2 23 00" };
	inline constexpr Span kCalibrationMultiplayerP1Profile = { 0x1932EF, "E8 7C F2 2C 00" };
	inline constexpr Span kCalibrationMultiplayerP2RTPC = { 0x1939FE, "E8 BD BB 23 00" };
	inline constexpr Span kCalibrationMultiplayerP2Profile = { 0x193A79, "E8 F2 EA 2C 00" };

	// Output sample-rate requirement: the global load, the 48000 compare and the branch the hook feeds.
	inline constexpr Span kSampleRateRequirement = { 0xAC5CB2, "A1 @F52888 48 B8 80 BB 00 00 75 05 B8 C0 5D 00 00 50" };

	// The song-preview Wwise event name, overwritten in place with a same-length string.
	inline constexpr Span kSongPreviewEvent = { 0xDB3088, "50 6C 61 79 5F 25 73 5F 50 72 65 76 69 65 77 00 53 6F 72 74 4C 69 73 74 56 69 65 77 00" };

	// Custom song titles: the two appendage calls, the localized-title load of the game services global
	// (the one func_ecxAddress names), and the missing-localization format push with its sprintf cleanup.
	inline constexpr Span kTitleAddedSpaces = { 0x152544, "E8 17 51 EB FF 8D 45 B0 8D 55 A8 8D 4D C0 89 45 C0 89 4D C4 8B C6 39 55 AC 74 03 8B 45 98" };
	inline constexpr Span kTitleAddedNumbers = { 0x152585, "E8 D6 50 EB FF 8B D6 3B D7 74 19 8D 45 C0 39 45 C4 8B C6 74 03 8B 45 B0 8B 4D C0 51 50" };
	inline constexpr Span kTitleLocalizedLoad = { 0x1524F8, "8B 45 E0 8B 0D @F60BFC 50 6A 01 51 8D 4D 80" };
	inline constexpr Span kTitleMissingPush = { 0x43290A, "8B 54 24 18 8B 4C 24 14 50 8B 42 2C 50 68 @DD5378" };
	inline constexpr Span kTitleSprintfCleanup = { 0x432921, "83 C4 0C 8B 44 24 18 8B 48 4C 2B 48 48 B8 AB AA AA 2A" };

	// Online metadata guard: the entry of the function that downloads it, and its no-download branch.
	inline constexpr Span kRdvMetadataEntry = { 0x4C4090, "51 83 7E 04 03" };
	inline constexpr Span kRdvMetadataNoop = { 0x4C40EC, "C6 44 37 0A 01 59 C3" };

	// Steam DLC setup at boot: the store prefetch call and the installed check.
	inline constexpr Span kDlcStorePrefetch = { 0x4DB03A, "50 56 E8 1F 07 00 00" };
	inline constexpr Span kDlcInstalledCheck = { 0x4DAFC4, "50 8B 42 1C FF D0 88 44 24 5D 8B 46 1C C6 44 24 5F 01" };

	// LAS song-list Tick and the existing focus-preserving refresh branch.
	inline constexpr Span kSongListTickSlot = { 0xDB8B78, "@251310" };
	inline constexpr Span kSongListTick = { 0x251310, "55 8B EC 83 E4 F8 83 EC 5C" };
	inline constexpr Span kSongListRefreshFlagRead = { 0x2514FD, "8A 83 34 03 00 00 84 C0" };
	// Non-Stop Play and Score Attack song-list Ticks; Non-Stop Play's opens with a call to the LAS Tick.
	inline constexpr Span kNonStopPlayTickSlot = { 0xDBB1D8, "@27D680" };
	inline constexpr Span kNonStopPlayTick = { 0x27D680, "53 56 8B F1 E8 87 3C FD FF" };
	inline constexpr Span kScoreAttackTickSlot = { 0xDBD6E8, "@29E2A0" };
	inline constexpr Span kScoreAttackTick = { 0x29E2A0, "55 8B EC 83 E4 F8 83 EC 5C" };
	// Shop Gear, Shop Packs and Tone Designer song-list Ticks; the Tone Designer one opens with a call to the LAS Tick.
	inline constexpr Span kShopGearTickSlot = { 0xDBE348, "@2B5B30" };
	inline constexpr Span kShopGearTick = { 0x2B5B30, "55 8B EC 83 E4 F8 83 EC 20" };
	inline constexpr Span kShopPacksTickSlot = { 0xDBE548, "@2C0340" };
	inline constexpr Span kShopPacksTick = { 0x2C0340, "55 8B EC 83 E4 F8 83 EC 20" };
	inline constexpr Span kToneDesignerTickSlot = { 0xDC2848, "@334430" };
	inline constexpr Span kToneDesignerTick = { 0x334430, "55 8B EC 83 E4 F8 83 EC 4C A1 @E5C240 33 C4 89 44 24 48 53 56 57 8B F1 E8 C2 CE F1 FF" };

	// The boot service's early setup loads the frame budget here, and the 30.0 it loads.
	inline constexpr Span kFrameBudgetLoad = { 0x1A598F, "DD 05 @E25CC0 8B 46 04 DD 98 B0 00 00 00" };
	inline constexpr Span kFrameBudgetThirty = { 0xE25CC0, "00 00 00 00 00 00 3E 40" };

	// The boot update clears the boot timer before branching past cache teardown to the audio service release.
	// The menu setup step checks and sets the same teardown flag before it remounts the content packages.
	inline constexpr Span kBootCacheTimer = { 0x1A5A24, "80 7E 2F 00 D9 EE DD 5E 38 0F 85 56 02 00 00" };
	inline constexpr Span kBootAudioRelease = { 0x1A5C89, "85 FF 0F 84 BC 04 00 00" };
	inline constexpr Span kBootMenuCleanup = { 0x1A6FF2, "38 43 2F 0F 85 6B 02 00 00 A1 @F60564 C6 43 2F 01" };

	// The boot service's phase switch: it reads the phase at +0x48 and rejects values above 3.
	// BootIntro holds the title's root stage until that phase reaches 3.
	inline constexpr Span kBootPhaseRead = { 0x1A614D, "8B 46 48 83 F8 03 77 45" };

	// The same service's menu-init step switch: it reads the package step at +0x28 and takes the default branch
	// once the step passes 9, i.e. after every content package is mounted again. BootIntro also waits for that.
	inline constexpr Span kBootMountStepRead = { 0x1A7276, "8B 43 28 40 83 F8 0A 0F 87" };

	// The file system's open (bool open(path, out*), thiscall); MissingFileLog reports the paths it cannot find.
	inline constexpr Span kVfsOpen = { 0x49D060, "55 8B EC 83 E4 F8 83 EC 74" };

	// The 16:9 camera frustum and display-ratio adjuster operands.
	inline constexpr Span kUltrawideFrustum = { 0x5B9AD7,
		"D9 44 24 1C DD 05 @E25E18 D8 C9 D9 5C 24 1C D9 44 24 1C "
		"D9 C0 D9 E0 D9 5C 24 64 D9 5C 24 68 D9 54 24 6C D9 E0 D9 5C 24 70" };
	inline constexpr Span kUltrawideAdjusterAspect = { 0x42B32B, "DD 05 @E25E18" };

	// The loft's first light set during registration, and the function that sets a camera's view frustum.
	inline constexpr Span kBootLoftLight = { 0x375A74, "83 7F 14 00 75 0C 6A 00 6A 00 53 33 C0 E8 5A 00 00 00" };
	inline constexpr Span kCameraFrustumSetter = { 0x5D7F20, "55 8B EC 51 D9 42 10" };

	// The open function for menu movie files, through its stack cookie operand.
	inline constexpr Span kGfxOpenEx = { 0x82F7B0, "55 8B EC 83 E4 F8 83 EC 1C A1 @E5C240 33 C4 89 44 24 18" };

	inline constexpr Span kGfxTell = { 0x82F990, "8B 49 08 8B 01 8B 50 0C FF D2 33 D2 C3" };
	inline constexpr Span kGfxLength = { 0x82F9A0, "8B 49 08 8B 01 8B 50 24 FF E2" };
	inline constexpr Span kGfxRead = { 0x82F9C0, "55 8B EC 56 8B F1 83 7E 08 00 74 1A" };
	inline constexpr Span kGfxSeek = { 0x82FA70, "55 8B EC 83 79 08 00 75 07 83 C8 FF 5D C2 08 00 8B 45 0C 8B 49 08 56 8B 31 50 8B 45 08 99 52 8B 56 20 50 FF D2 0F B6 C0 5E 5D C2 08 00" };

	// The file system's native file callbacks: open, exists, close, read, size, tell, seek, modification time.
	inline constexpr uint32_t kVfsNatives[8] = { 0x9A440, 0x9A470, 0x9A490, 0x9A4B0, 0x9A4D0, 0x9A4E0, 0x9A4F0, 0x9A540 };
	inline constexpr Span kVfsTable = { 0xEEF6BC, "@9A440 @9A470 @9A490 @9A4B0 @9A4D0 @9A4E0 @9A4F0 @9A540" };

	// The enumeration banner's engine string destructor, and the mapper's call that adds a reference.
	inline constexpr Span kEngineStringDestroy = { 0x555910, "8B 41 14 8D 51 10 3B C2 74 3E 56 8B 31 85 F6 74 36" };
	inline constexpr Span kMapperReferenceCall = { 0x9E995, "E8 B6 F8 FF FF" };
	inline constexpr Span kMapperReferenceTarget = { 0x9E250, "55 8B EC 81 EC B0 04 00 00" };

	// The profile platform-ID check's branch, with its lead-in.
	inline constexpr Span kProfileIdCheck = { 0x3CF14C, "80 7C 24 0F 00 74 2F" };
	// Loft post-effects call and its target, including the callee's stack cleanup.
	inline constexpr Span kRrDimCall = { 0x375B5A, "E8 01 18 00 00" };
	inline constexpr Span kRrDimTarget = { 0x377360, "55 8B EC 53 8B 5D 08 83 7B 0C 00 56 57 8B F0" };
	inline constexpr Span kRrDimReturn = { 0x377609, "C2 08 00" };

	// Pitch reference setter and the route dispatcher through its call to the setter.
	inline constexpr uint32_t kPitchManagerGlobal = 0xF6057C;
	inline constexpr Span kPitchReference = { 0xDD930, "55 8B EC 83 E4 F8 83 EC 10 83 7D 08 00 53 57 74 31 DB 45 08 83 EC 08 DC 35 @E25D10 D9 5C 24 14 D9 44 24 14 D9 5C 24 04 D9 05 @D99904 D9 1C 24 E8 C9 7D 00 00 DC 0D @E25D08 83 C4 08 EB 06 D9 05 @E25D00 33 C0 D9 9E 5C 13 00 00" };
	inline constexpr Span kPitchRoute = { 0xEA020, "55 8B EC 56 83 F9 05 74 4E 33 C0 EB 03 8D 49 00 39 0C 85 @F587B0 74 09 40 83 F8 0A 7C F1 5E 5D C3 83 F8 FF 74 30 85 C9 75 0A A1 @F6057C 8B 40 10 EB 0E 83 F9 02 75 1D 8B 0D @F6057C 8B 41 14 85 C0 74 10 8B 70 04 85 F6 74 09 8B 55 08 52 E8 B9 38 FF FF 5E 5D C3" };

	// Multiplayer per-player input mode: options screen, mode accessors, the device picker, cable swap.
	inline constexpr Span kMpInputSetMode = { 0x463F60, "51 56 8B F0 32 C0 57 80 F9 04 73 36" };
	inline constexpr Span kMpInputGetMode = { 0x463FB0, "55 8B EC 83 EC 08 A1 @F614CC 53 56 57 50 8B 45 08" };
	inline constexpr Span kMpInputForceGate = { 0x2708E1, "74 3E E8" };
	inline constexpr Span kMpInputScreenBuild = { 0x26C630, "55 8B EC 83 E4 F8 83 EC 2C" };
	inline constexpr Span kMpInputIconsTick = { 0x365840, "55 8B EC 83 E4 F8 56 57 8B F1 E8" };
	inline constexpr Span kMpInputRowActivate = { 0x26F780, "55 8B EC 83 E4 F8 83 EC 3C" };
	inline constexpr Span kMpInputScreenBack = { 0x26F960, "55 8B EC 83 E4 F8 83 EC 24" };
	inline constexpr Span kMpInputCableSwap = { 0x270420, "55 8B EC 83 EC 10 53 56 57" };
	inline constexpr Span kMpInputFindComponent = { 0x1CA490, "55 8B EC 83 EC 08 53 56 8B F0" };
	inline constexpr Span kMpInputSliderSetValue = { 0x1C5730, "55 8B EC 83 E4 C0 83 EC 3C" };
	inline constexpr Span kMpInputSliderRedraw = { 0x1C5450, "55 8B EC 83 E4 C0 83 EC 34 53 8B 5D 08" };
	inline constexpr Span kMpInputSwapGate = { 0x27043F, "3A D8 0F 85 94 02 00 00" };
	inline constexpr Span kMpInputSwapRowGate = { 0x26C154, "3A D8 75 39" };
	inline constexpr Span kMpInputPickerSlotLookup = { 0x3C4250, "83 F9 05 74 11 33 C0 39 0C 85" };
	inline constexpr Span kMpInputPickerSlotSite = { 0x2220FD, "0F 85 74 00 00 00 33 C9" };
	inline constexpr Span kMpInputPickerFilterPlayer = { 0x2224C5, "6A 00 E8" };
	inline constexpr Span kMpInputPickerMeter = { 0x222AA9, "33 C9 E8 E0 7A EC FF D9 7C 24 5C 0F B7 44 24 5C" };
	inline constexpr Span kMpInputPickerCloseSlot = { 0xDB4768, "@2A9190" };
	inline constexpr Span kMpInputPickerAssignId = { 0x221BBA, "00 00 00 00 83 F8 FF" };
	inline constexpr Span kMpInputPickerReleaseId = { 0x221BA7, "00 74 09 40 83 F8 0A" };
	inline constexpr Span kMpInputPickerModePlayer = { 0x2211C0, "00 C6 86 20 03 00 00" };
	inline constexpr Span kMpInputDialogOpen = { 0x1CEA30, "55 8B EC A1 @F6062C 53 8B 5D 08" };
	inline constexpr Span kMpInputPickerName = { 0xDB25C4, "41 76 61 69 6C 61 62 6C 65 49 6E 70 75 74 73 00" };
	inline constexpr Span kMpInputPlayerTwoReset = { 0x2708D0, "51 53 57 6A 01 32 DB E8" };
	inline constexpr Span kMpInputSongDisconnectedCall = { 0x242DB9, "E8 F2 12 22 00 88 44 24 47" };
	inline constexpr Span kMpInputConnectServiceRef = { 0x4640BF, "83 3D @F75E90 00" };

	// Score Attack return: the same sites as the SeptSites spans of these names.
	inline constexpr Span kStageTransition = { 0x36E3A0, "55 8B EC 83 E4 F8 83 EC 14 53 56 57 8B F8 A1 @F58654 85 C0 74 03 8B 40 10 83 78 20 06 74 33" };
	inline constexpr Span kGameModeFlagSetter = { 0x1BBF0, "55 8B EC 51 56 57 8D 45 08 50 8B 45 08 E8 3E 02 00 00 8B 7D 08 85 FF 74 6B 8B 55 0C 8D 4D 08 51 8B 0C 95 @EF689C" };
	inline constexpr Span kLearnASongFlagClearCall = { 0x293BF0, "A1 @F614CC 85 C0 74 11 8B 40 14 85 C0 74 0A 6A 00 6A 00 50 E8 E6 7F D8 FF" };
	inline constexpr Span kLearnASongTransitionCall = { 0x293C14, "51 8B 0D @F6062C 8B C4 C7 00 00 00 00 00 8B 41 28 8D 54 24 38 52 50 8D 44 24 28 E8 6B A7 0D 00" };
	inline constexpr Span kLasToScoreAttackCall = { 0x24565B, "51 8B 0D @F6062C 8B C4 66 89 9F 68 04 00 00 89 18 8B 41 28 8D 55 CC 52 50 8D 45 E4 E8 23 8D 12 00" };

	// The same pitch detection interval search as the SeptSites span of this name.
	inline constexpr Span kPeakSecondInterval = { 0xE21BD, "8B 87 B0 05 00 00 D9 44 B0 FC D9 44 24 30 DC 0D @E25CC8 DE E9 D9 5C 24 2C D9 5C 24 20 EB 02 DD D8 42 89 54 24 30 3B D3 0F 8C 71 FF FF FF" };

	// Detection tweaker: the same pitch tolerance, timing and tuner sites as the SeptSites spans of these names.
	inline constexpr Span kPitchToleranceGetter = { 0x0E6520, "55 8B EC 51 8B 46 04" };
	inline constexpr Span kNoteTimingCheck = { 0x3B9530, "55 8B EC 83 EC 38" };
	inline constexpr Span kTunerToleranceStore = { 0x1B19C2, "D9 9E 88 01 00 00" };

	// The same bass threshold sites as the SeptSites spans of these names.
	inline constexpr Span kBassThresholdConstant = { 0xE25ED8, "00 00 04 42" };
	inline constexpr Span kBassThresholdPrecisionRead = { 0x2389, "D9 05 @E25ED8 D8 58 04 83 C4 04 DF E0 F6 C4 41 0F 85" };
	inline constexpr Span kBassThresholdHistoryRead = { 0x23D4, "D9 05 @E25ED8 8B F0 B9 F4 01 00 00 8D 7C 24 14 F3 A5 D8 5C 24 18 DF" };
	inline constexpr Span kBassThresholdCalibrationRead = { 0x1EFE9A, "D9 05 @E25ED8 D8 D2 DF E0 F6 C4 41 0F 85" };

	// The same live song header functions as the SeptSites spans of these names.
	inline constexpr Span kStaticDataRoot = { 0x494260, "55 8B EC 51 53 56 57 33 FF 89 7D FC 8B 48 20 8B 49 08 3B CF 74 20 8B 11 8B 42 5C" };
	inline constexpr Span kStringInterner = { 0x47CB80, "55 8B EC 83 E4 F8 83 EC 1C A1 @E5C240 33 C4 89 44 24 18 53 8B 5D 08 8D 44 24 04 56 89 44 24 18 8D 54 24 18 8B C1 57 89 54 24 20 8D 70 01" };
	inline constexpr Span kInternedStringRelease = { 0x47CAE0, "80 3D @EE25FB 00 57 74 63 8B 3D @F59150 57" };
	inline constexpr Span kJsonStringWriter = { 0x482E60, "55 8B EC 56 33 C0 50 6A 0C E8 72 63 07 00 8B F0 83 C4 08 85 F6 74 1D 8B 4D 10 8D 46 08 50 C7 46 04 00 00 00 00 C7 06 @DDA298 E8 F0 9C FF FF 8B CE EB 02 33 C9 89 0F" };

	// The same locked reward song check as the SeptSites span of this name.
	inline constexpr Span kLockedRewardSongsBranch = { 0x110BAE, "80 7F 68 00 0F 85 1E 04 00 00" };

	// The same wait on missed notes sites as the SeptSites spans of these names.
	inline constexpr Span kLasGameTickSlot = { 0xDB4A08, "@2240A0" };
	inline constexpr Span kLasGameTick = { 0x2240A0, "55 8B EC 83 E4 F8 83 EC 44 A1 @E5C240 33 C4 89 44 24 40 53 56 57" };
	inline constexpr Span kPauseFreezeFlagSetter = { 0x3DEA30, "55 8B EC 83 EC 0C 53 56 57 8B 3D @F6054C 8B F1 C7 45 F8 00 00 00 00 89 7D F4 85 FF 74 09 8B 07 8B 50 04 8B CF FF D2 0F B7 86 90 03 00 00 83 F8 04 72 09 C6 45 FF 01 83 F8 06 76 04 C6 45 FF 00 F6 46 0C 01 8B 5D 0C 8B 45 08 0F 84 87 00 00 00 A8 01 74 35 85 C0 74 1C 8B 4E 10 23 C8 3B C8" };
	inline constexpr Span kOnsetNote = { 0x08E590, "83 E8 00 57 74 11 48 74 07 B9 05 00 00 00 EB 09 B9 02 00 00 00 EB 02 33 C9 E8 E2 B1 05 00 85 C0 74 1C D9 05 @D9BA74 8D 48 40 51 8B F8 D9 1C 24 C7 01 FF FF FF FF E8 94 76 05 00 EB 03 83 C8 FF 3B 05 @EF7920 74 07 A3 @EF7920 5F C3" };
	inline constexpr Span kMissedBeatStore = { 0x3F3520, "55 8B EC 51 53 8B 5D 08 57 56 E8 11 01 00 00 80 7E 44 00 C6 46 3C 00 74 15 8B 46 50 85 C0 74 0A 6A 00 E8 B9 BE FB FF 83 C4 04 C6 46 44 00 8B 7E 0C 89 7D 08 85 FF 0F 84 D1 00 00 00 80 7B 52 00 0F 85 C7 00 00 00 6A 2C FF 15 @CB7644 83 C4 04 85 C0 74 07 E8 16 5F FC FF EB 02 33 C0 89 46 28" };
	inline constexpr Span kNoteTimingChordRead = { 0x3B9542, "8B 7E 1C 32 C0 83 CB FF 85 FF 0F 84 9C 01 00 00 39 5E 10 0F 8F 84 01 00 00 8D 55 E4 83 C7 10 C7 45 C8 06 00 00 00 8B 0F 3B CB" };

	inline constexpr Span kLearnASongMasteryCall = { 0x04E4FA, "56 E8 A0 04 00 00 8B C6" };
	inline constexpr Span kLearnASongMasteryWriter = { 0x04E9A0, "55 8B EC 83 EC 58 A1 @E5C240 33 C5 89 45 F8 8B 45 08 53 56 89 45 C4 8B 40 0C 57 8B 78 18" };
	inline constexpr Span kLearnASongRestartCall = { 0x22D410, "55 8B EC 51 E8 37 F8 FF FF" };
	inline constexpr Span kLearnASongRestart = { 0x22CC50, "55 8B EC 83 E4 F8 83 EC 34 A1 @E5C240 33 C4 89 44 24 30 53 8B 1D @F6054C 56 57 8B F9" };
}
