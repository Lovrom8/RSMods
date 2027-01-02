#include "stdafx.h"
#include "Offsets.hpp"
#include "LnpSites.hpp"
#include "SeptSites.hpp"

namespace {
	// Initialize startup targets at module load, before DLL-attach hooks run.
	// Learn & Play uses module-relative RVAs; callers byte-check each patch site.
	const uintptr_t startupBase = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));
}

VersioningStruct<uintptr_t> Offsets::startupProfileTickSlot = { {0x011DBFEC, startupBase + 0x00DDD8BC} };
VersioningStruct<uintptr_t> Offsets::startupProfileTick = { {0x008CAD00, startupBase + 0x004CA360} };
VersioningStruct<uintptr_t> Offsets::startupProfileFlowSlot = { {0x011DC040, startupBase + 0x00DDD910} };
VersioningStruct<uintptr_t> Offsets::startupProfileFlow = { {0x008BFA70, startupBase + 0x004BF020} };
VersioningStruct<uintptr_t> Offsets::startupProfileLoadDoneSlot = { {0x011ABE78, startupBase + 0x00DAD6E8} };
VersioningStruct<uintptr_t> Offsets::startupProfileLoadDone = { {0x005A37B0, startupBase + 0x001A4DE0} };
VersioningStruct<uintptr_t> Offsets::startupConfigBoolSlot = { {0x011ABE2C, startupBase + 0x00DAD69C} };
VersioningStruct<uintptr_t> Offsets::startupConfigBool = { {0x005A2AF0, startupBase + 0x001A4120} };
VersioningStruct<uintptr_t> Offsets::startupServicesRoot = { {0x0135FBFC, startupBase + 0x00F60BFC} };
// Connect slot +0x5C selects a local profile.
VersioningStruct<uintptr_t> Offsets::startupConnectSingleton = { {0x01374E90, startupBase + 0x00F75E90} };
VersioningStruct<uintptr_t> Offsets::startupConnectVtable = { {0x011DBB0C, startupBase + 0x00DDD3DC} };
VersioningStruct<uintptr_t> Offsets::startupConnectSelect = { {0x008BB830, startupBase + 0x004BAE20} };
VersioningStruct<uintptr_t> Offsets::startupSelectorCall = { {0x008C7CAA, startupBase + 0x004C725A} };
VersioningStruct<uintptr_t> Offsets::startupStartSelector = { {0x008C1FA0, startupBase + 0x004C1550} };
// Begin is connect slot +0x7C.
VersioningStruct<uintptr_t> Offsets::startupConnectBegin = { {0x00C7D5B0, startupBase + 0x0087C6B0} };
VersioningStruct<uintptr_t> Offsets::startupTitleVtable = { {0x011C1648, startupBase + 0x00DC2EC8} };
VersioningStruct<uintptr_t> Offsets::startupTitleTick = { {0x0073C580, startupBase + 0x0033CFD0} };
VersioningStruct<uintptr_t> Offsets::startupArmWarning = { {0x0073D303, startupBase + 0x0033DD53} };
VersioningStruct<uintptr_t> Offsets::startupProfileStore = { {0x007CDB50, startupBase + 0x003CE750} };
VersioningStruct<uintptr_t> Offsets::startupSignInDone = { {0x0073D060, startupBase + 0x0033DAB0} };
VersioningStruct<uintptr_t> Offsets::startupInputModeGetter = { {0x00863F40, startupBase + 0x00463FB0} };
VersioningStruct<uintptr_t> Offsets::startupInputModeSetter = { {0x00863EF0, startupBase + 0x00463F60} };
VersioningStruct<uintptr_t> Offsets::startupDefaultInputMode = { {0x00863D70, startupBase + 0x00463DE0} };
VersioningStruct<uintptr_t> Offsets::startupProfileContinuation = { {0x00689A80, startupBase + 0x0028A810} };
VersioningStruct<uintptr_t> Offsets::startupHandlerTail = { {0x0073D360, startupBase + 0x0033DDB0} };
VersioningStruct<uintptr_t> Offsets::startupIntroTableEntry = { {0x005A5768, startupBase + 0x001A6D28} };
VersioningStruct<uintptr_t> Offsets::startupIntroStateZero = { {0x005A53C8, startupBase + 0x001A6988} };
VersioningStruct<uintptr_t> Offsets::startupIntroCleanup = { {0x005A5728, startupBase + 0x001A6CE8} };
VersioningStruct<uintptr_t> Offsets::startupSceneObjectRemoval = { {0x00498EF0, startupBase + 0x00099750} };
VersioningStruct<uintptr_t> Offsets::startupMenuRootSetup = { {0x0076C950, startupBase + 0x0036CF60} };
VersioningStruct<uintptr_t> Offsets::startupSplashCheck = { {0x005A5362, startupBase + 0x001A6922} };
VersioningStruct<uintptr_t> Offsets::startupSplashSite = { {0x005A536C, startupBase + 0x001A692C} };
VersioningStruct<uintptr_t> Offsets::startupSplashResume = { {0x005A5375, startupBase + 0x001A6935} };
VersioningStruct<uintptr_t> Offsets::startupPreLoadClickVtable = { {0x011D069C, startupBase + 0x00DD1EC4} };

VersioningStruct<uintptr_t> Offsets::textureListHead = { {0x01360B00, startupBase + 0x00F61B00} };
VersioningStruct<uintptr_t> Offsets::textureListLock = { {0x01383D74, startupBase + 0x00F84D74} };
VersioningStruct<uintptr_t> Offsets::fileTextureVtable54 = { {0x011EA2A0, startupBase + 0x00DEBB40} };
VersioningStruct<uintptr_t> Offsets::fileTextureVtable50 = { {0x011E8C58, startupBase + 0x00DEA4F8} };
VersioningStruct<uintptr_t> Offsets::renderDataVtable = { {0x0121A688, startupBase + 0x00E1BEF0} };
VersioningStruct<uintptr_t> Offsets::tunerManagerGlobal = { {0x0135F5D4, startupBase + 0x00F605D4} };

// An entry whose slots carry no baseHandle holds RVAs, not addresses: its consumers add
// Offsets::baseHandle or GameVersion::ModuleBase() themselves. Adding a base here would double it,
// so keep the convention of the entry you are editing and never read one of those with a raw Get().
void Offsets::Initialize() {
	baseHandle = (uintptr_t)GetModuleHandle(NULL);

	baseEnd = { {0x04F80000, baseHandle + MemUtil::GetTextSectionLength()  } };			// End of Rocksmith /* or close enough */
	ptr_loft = { {0x00F5F56C, 0x00F6056C} };											// Memory | Scan for a float, rounded (default), of 10000. Grab all of them. Then in chunks set them to 1. Once the loft turns off, narrow down to the specific one. Pointer map to far offsets.
	// The game sends the selected loft state to the lighting system
	// and then, at this site, to the post-effects manager. The site is +0x7A into the
	// function on both builds.
	// Code | 8b 4d 0c 8b 53 0c 8b 42 20 51 50 8b c7 e8 51 17 00 00 (the e8 is the site)
	hook_loftPostEffectsUpdate = { {0x007753EA, baseHandle + 0x00375B5A} };
	// Post-effects update. EAX = requested state, [esp+4] = manager,
	// [esp+8] = immediate flag, RET 8.
	// Code | 55 8b ec 53 8b 5d 08 83 7b 0c 00 56 57 8b f0
	func_loftPostEffectsUpdate = { {0x00776B40, baseHandle + 0x00377360} };
	ptr_trueTuning = { {0x00F5F57C, 0x00F6057C} };										// Memory | Copied from timer
	ptr_disableTrueTuning = { {0x004DCCF2, baseHandle + 0x00DD972 } };					// Code | Bytes d9 05 68 44 22 01 after the mask below (roughly 0x31 bytes away)
	ptr_disableTrueTuning_jmpBck = { {0x004DCCF8, baseHandle + 0x00DD978 } };			// Code | Bytes 33 c0 after the mask below (roughly 0x37 bytes away)
	ptr_disableTrueTuning_forceTT = { {0x004DCCC1, baseHandle + 0x00DD941 } };			// Code | 83 7d 08 00 53 57 74 ? db 45 08 (db is the byte we want)
	ptr_disableTrueTuningGate = { {0x004DCCBF, baseHandle + 0x00DD93F } };				// Code | 83 7d 08 00 53 57 74 ? db 45 08 (74 is the byte we want)
	ptr_tunerTickSlot = { {0x011C2270, baseHandle + 0x00DC3AF0} };					// Static Memory | The tuner menu's vtable, slot 6 (per-frame tick): the only data reference to func_tunerTick
	func_tunerTick = { {0x0073E210, baseHandle + 0x0033EC60} };						// Code | 55 8b ec 83 e4 c0 83 ec 74 a1 ? ? ? ? 33 c4 89 44 24 70 53 56 57 8b d9 53 e8 (start of function). thiscall, no stack args
	func_resolveGuitarClass = { {0x00594190, baseHandle + 0x00195620} };				// Code | 55 8b ec 83 e4 f8 83 ec 24 a1 ? ? ? ? 33 c4 89 44 24 20 8b 45 08 8b 0c 85 (start of function, Sept 2022). The player's instrument: 1 guitar, 2 bass. Player index on the stack (Sept 2022), in ECX (Dec 2024)
	func_tuningDifferenceCheck = { {0x005B6DA0, baseHandle + 0x001B82E0} };							// Code | 55 8b ec 83 ec 2c a1. Player index in ECX; AL: the current tuning differs from the one last tuned to
	func_currentTuningGetter = { {0x005B6340, baseHandle + 0x001B7880} };						// Code | 55 8b ec 83 ec 14 56 8b f0. Player index in EAX, out object in EDI (string0..string5, CentOffset), released through vtable +4
	func_referencePitchDifferenceCheck = { {0x005B7160, baseHandle + 0x001B86A0} };						// Code | 55 8b ec 83 ec 08 56 57. Player index in EAX; AL: the reference pitch differs from the one last tuned to
	func_previousTuningGetter = { {0x005B66C0, baseHandle + 0x001B7C00} };						// Code | 55 8b ec 83 ec 10 53 56 57 8b f8. Player index in EAX, out object pointer on the stack (caller pops)
	func_tunerNeeded = { {0x00645640, baseHandle + 0x002464B0} }; // Code | 56 8b f0 e8 (Sept 2022), 56 8b f0 56 e8 ? ? ? ? 83 c4 04 (Dec 2024). Player in EAX; AL: the pre-song tuner should open
	func_tuningCompletedCheck = { {0x005B7300, baseHandle + 0x001B8840} };					// Code | 55 8b ec 83 ec 10 56 e8 (Sept 2022), 55 8b ec 83 ec 10 8b ce e8 (Dec 2024). Player in ESI; AL: the player's tuning was completed this session
	ptr_scoreAttackTuningCompletedCall = { {0x0069A7B2, baseHandle + 0x0029B322} };			// Code | e8 <func_tuningCompletedCheck> 33 c9 88 44 24 19 e8: Score Attack song options' inline tuner check, with ESI = 0 (the first player)
	func_playerRoute = { {0x00863AF0, baseHandle + 0x00463B00} };					// Code | 55 8b ec 83 ec 0c (Sept 2022), 55 8b ec 83 ec 08 (Dec 2024). The player's arrangement route: 0 lead, 1 rhythm, 2 bass. Player index in EAX (Sept 2022), on the stack (Dec 2024); returns in AL
	ptr_tuningText = { {0x00F5F62C, 0x00F6062C} };										// Memory | Copied from loft
	ptr_guitarSpeak = { {0x00F5F57C, 0x00F6057C} };										// Memory | Copied from timer
	ptr_noteDetectionFloor = { {0x004DBF79, baseHandle + 0x000DCBF9 } };				// Code | c7 83 f4 11 00 00 18 00 00 00 (we want the 18)
	// Fast Load soft lock retry. A menu needs its object ready and its Flash movie made; the movie waits on the answer to a request.
	ptr_menuLoadUpdate = { {0x0059DB80, baseHandle + 0x0019EF80} };							// Code | 55 8b ec 83 e4 f8 83 ec 14 8b 45 08 53 8b 58 0c 83 c3 04 (per frame, menu loader as the first argument)
	ptr_menuLoadUpdateJmpBck = { {0x0059DB86, baseHandle + 0x0019EF86} };
	ptr_menuMovieSetup = { {0x00C167A0, baseHandle + 0x00815EE0} };							// Code | 55 8b ec 83 e4 f8 83 ec 14 56 8b f1 80 be 21 01 00 00 00 (menu movie object in ECX)
	ptr_menuMovieSetupJmpBck = { {0x00C167A6, baseHandle + 0x00815EE6} };
	func_menuMovieRequest = { {0x00C192A0, baseHandle + 0x008189E0} };						// Code | 55 8b ec 83 e4 f8 83 ec 08 56 8b f0 8b 4e 38 (movie object in EAX, 8 byte request id on the stack, RET 8)
	ptr_menuMovieVTable = { {0x0121E1B8, baseHandle + 0x00E1FA30} };							// Data | First dword of every menu movie object
	func_ForceEnumeration = { {0x008c9cb0, baseHandle + 0x004C9310 } };					// Code | c6 86 dc 00 00 00 01 38 5e 05 (we want addresss of the start of the function)
	ptr_enumerateService = { { 0xF74E90 } };											// Memory |
	hookAddr_ModifyLocalized = { {0x005511EB, baseHandle + 0x001524FB } };				// Code | 8b 45 e0 8b ? ? ? ? ? 50 6a 01 51 8d 4d 80 (8b ? near the MOV + DWORD is what we want)
	hookAddr_ModifyCleanString = { {0x0055120F, baseHandle + 0x0015251F } };			// Code | 89 45 ac 89 55 a8 8d 45 80 39 4d 94 (we want 8d 45 80).
	hookAddr_MissingLocalization = { {0x00832647, baseHandle + 0x00432917 } };			// Code | Only xref for #%d#%s - 8b 54 24 18 8b 4c 24 14 50 8b 42 2c 50 68 ? ? ? ? (68 is the byte we want)
	func_ecxAddress = { {0x135FBFC, baseHandle + 0x00F60BFC } };						// Code | Addr comes from hookAddr_ModifyLocalized hook place.
	func_getStringFromCSV = { {0x007bf420, baseHandle + 0x003C0150 } };		// Code | 83 c0 04 89 44 24 18 8b 00 85 c9 0f ? ? ? ? ? 80 38 24 (we want address of the start of the function)
	func_localizedTextGetter = { {0x004079d0, baseHandle + 0x007920 } };		// Code | 81 fb 00 00 00 40 (we want address of the start of the function)
	func_appendString = { {0x00407710, baseHandle + 0x00007660 } };			// Code | 81 fb ff ff ff 3f 0f ? ? ? ? ? (we want address of the  start of the function)
	patch_addedSpaces = { {0x00551234, baseHandle + 0x00152544 } };			// Code | 8d 45 b0 8d 55 a8 8d 4d c0 89 45 c0 89 4d c4 8b c6 39 55 ac (function call right before these bytes)
	patch_addedNumbers = { {0x00551275, baseHandle + 0x00152585 } };		// Code | 8b d6 3b d7 74 19 8d 45 c0 39 45 c4 (function call right before these bytes)
	patch_sprintfArg = { {0x00832653, baseHandle + 0x00432923 } };			// Code | 83 c4 0c 8b 44 24 18 8b 48 4c 2b 48 48 b8 ab aa aa 2a (we want byte 0c)
	// Non-Stop Play song list choice, built in one function of the Non-Stop Play menu (0x0067A630 / +0x0027B370).
	// Static Memory | a1 ? ? ? ? at the start of that function (read before the 8 option ids are pushed)
	ptr_songListService = { {0x0135F5A8, baseHandle + 0x00F605A8 } };
	// Code | 43 83 fb 08 72 d8 8b 5d a8 b8 08 00 00 00 (the 43), the 72 d8 target, and the 8b 5d a8
	ptr_nspSongListIdsLoop = { {0x0067A6B7, baseHandle + 0x0027B3F7 } };
	ptr_nspSongListIdsLoopTop = { {0x0067A695, baseHandle + 0x0027B3D5 } };
	ptr_nspSongListIdsLoopExit = { {0x0067A6BD, baseHandle + 0x0027B3FD } };
	// Code | 8b 4d a0 41 89 4d a0 83 f9 08 0f 85 (the first 8b), the 0f 85 target, and the instruction after it
	ptr_nspSongListLabelsLoop = { {0x0067A855, baseHandle + 0x0027B595 } };
	ptr_nspSongListLabelsLoopTop = { {0x0067A6EF, baseHandle + 0x0027B42F } };
	ptr_nspSongListLabelsLoopExit = { {0x0067A865, baseHandle + 0x0027B5A5 } };
	// Code | 8b 86 a4 00 00 00 83 f8 07 0f 87 ? ? ? ? ff 24 85 (the 83: the pool builder's switch on the chosen id),
	// the ff 24 85, the table's song list entry (ids 2-7), and the 0f 87 target
	ptr_nspPoolSongListSwitch = { {0x004EEACE, baseHandle + 0x000EF6CE } };
	ptr_nspPoolDispatch = { {0x004EEAD7, baseHandle + 0x000EF6D7 } };
	ptr_nspPoolSongList = { {0x004EEB08, baseHandle + 0x000EF708 } };
	ptr_nspPoolEmpty = { {0x004EEC6B, baseHandle + 0x000EF86B } };
	ptr_currentMenu = { {0x135F62C, baseHandle + 0x00F6062C} };				// Memory | Look for menu names with offset matching ptr_currentMenuOffsets; probably easiest way is by x-refing FECalibrationMeter and finding the place where it dereferences the pointer at the beginning of the function

	// Active song session
	ptr_sessionRoot = { {0x0135F54C, baseHandle + 0x00F6054C} };
	ptr_songPlayerVTable = { {0x011D1218, baseHandle + 0x00DD2A70} };
	ptr_learnASongPlayerVTable = { {0x011D1430, baseHandle + 0x00DD2C60} };
	ptr_scoreAttackPlayerVTable = { {0x011A0700, baseHandle + 0x00DA1F18} };
	ptr_lessonPlayerVTable = { {0x011A0B70, baseHandle + 0x00DA2388} };
	ptr_multiplayerSessionVTable = { {0x011D15A0, baseHandle + 0x00DD2DD0} };
	ptr_multiplayerLearnASongVTable = { {0x011A0418, baseHandle + 0x00DA1C30} };
	ptr_multiplayerHeadToHeadVTable = { {0x011A0470, baseHandle + 0x00DA1C88} };
	ptr_multiplayerDuetVTable = { {0x011A04C8, baseHandle + 0x00DA1CE0} };
	ptr_learnASongCountersVTable = { {0x0119F838, baseHandle + 0x00DA1048} };
	ptr_scoreAttackCountersVTable = { {0x0119F9F8, baseHandle + 0x00DA1208} };
	// The component that handles missed notes: its constructor stores it after the base vtable (c7 06 ? ? ? ? 89 5e 50)
	ptr_missedBeatComponentVTable = { {0x011D1628, baseHandle + 0x00DD2E50} };
	ptr_timeStretchComponentVTable = { {0x0119FE98, baseHandle + 0x00DA16A8} };

	ptr_previewName = { {0x00F5F514, 0x00F60514} };							// Memory | Look for "Play_", add all results, then go scrolling through songs till you find an entry changing. Then pointer map with ptr_previewNameOffsets.
	ptr_timeStretchCalculations = { {0x00409406, baseHandle + 0x009366 } };				// Code | dd 05 ? ? ? ? d8 d1 df e0 dd 05 ? ? ? ? (we want first byte)
	ptr_timeStretchCalculationsJmpBck = { {0x00409441, baseHandle + 0x000093A1 } };		// Code | dd 05 ? ? ? ? d8 d1 df e0 dd 05 ? ? ? ? (0x3B bytes after first byte in mask)
	// Score Attack finish eligibility: 53 e8 ? ? ? ? 8b 53 10 after the 80 bb 8c 01 00 00 00 eligibility test
	ptr_scoreAttackEligibilityCall = { {0x00458360, baseHandle + 0x00058200} };
	ptr_scoreAttackSongEnd = { {0x00459C50, baseHandle + 0x00059AF0} };
	// Learn a Song mastery serialization: 56 e8 ? ? ? ? 8b c6 after 80 7e 11 00 75 1d 56 e8
	ptr_learnASongMasteryCall = { {SeptSites::kLearnASongMasteryCall.va, baseHandle + LnpSites::kLearnASongMasteryCall.rva} };
	ptr_learnASongMasteryWriter = { {SeptSites::kLearnASongMasteryWriter.va, baseHandle + LnpSites::kLearnASongMasteryWriter.rva} };
	ptr_learnASongMasteryResume = { {0x0044E6F0, baseHandle + 0x0004E500} };
	ptr_learnASongRestartCall = { {SeptSites::kLearnASongRestartCall.va, baseHandle + LnpSites::kLearnASongRestartCall.rva} };
	ptr_learnASongRestart = { {SeptSites::kLearnASongRestart.va, baseHandle + LnpSites::kLearnASongRestart.rva} };
	ptr_selectedProfileName = { {0x00F5F62C, 0x00F6062C} };					// Memory | Copied from Tuning.
	ptr_twoRTCBypass = { {0x007C0C5F, baseHandle + 0x003C1A2F} };			// Code | dc a3 90 01 00 00 dc ? ? ? ? ? df e0 f6 c4 41 (0x28 bytes after first byte in mask)
	ptr_NonStopPlayPreSongTimer = { {0x1224410, baseHandle + 0x00E25CA8} };				// Static memory | 00 00 00 40 e1 fa 25 40
	ptr_colorBlindMode = { {0x00F5F58C, 0x00F6058C} };						// Memory | Offset interpolated from others (old value +0x1000)
	ptr_wavyNotesHook = { {0x007AE0AD, baseHandle + 0x003AF13D } };						// Code | 80 7c 24 0c 00 8b 45 0c d9 00 d9 5c 24 24 d9 40 04 (we want bytes d9 00)
	ptr_wavyNotesJmpBck = { {0x007AE0D6, baseHandle + 0x003AF166 } };					// Code | 80 7c 24 0c 00 8b 45 0c d9 00 d9 5c 24 24 d9 40 04 (0x29 bytes after the first byte in mask)
	ptr_OculusCrashJmp = { {0x00E7CFEF, baseHandle + 0x00A7C04F } };					// Code | 8b 95 ec fd ff ff 8b 02 8b 95 e8 fd ff ff 8b 34 90 8b 55 08 (opcode before this)
	ptr_StuckToneJmp = { {0x007D1BCA, baseHandle + 0x003D263A} };						// Code | 80 bc 37 82 00 00 00 01 (opcode after mask)
	ptr_PnpJmp_1 = { {0x00E7CFEF, baseHandle + 0x00A7C04F} };							// Code | 8b 95 ec fd ff ff 8b 02 8b 95 e8 fd ff ff 8b 34 90 (opcode before this)
	ptr_PnpJmp_2 = { {0x00E7D220, baseHandle + 0x00A7C280 } };							// Code | 89 85 dc fd ff ff 3b 83 34 04 00 00 (opcode after this)
	ptr_Password_LimitCharacters_Clipboard = { {0x005CF24E, baseHandle + 0x001D03CE} };	// Code | 8d 55 b4 52 8d 45 c8 50 8b ce (opcode before this)
	ptr_Password_LimitCharacters = { {0x005CF318, baseHandle + 0x001D0498} };			// Code | 8b 43 10 8d 7b 10 8b cb 39 7b 14 (opcode before this)
	ptr_SaveFilePlatformIdCheck = { {0x007CE5C1, baseHandle + 0x003CF151} };	// Code | 74 2f JZ skips service-ID comparison; patch opcode to EB
	ptr_AdvancedDisplayCrash = { {0x0091FB73, baseHandle + 0x0051E343} };				// Code | 8a 51 04 57 8b 7e 0c 88 10 2b 01 33 d2 (first opcode)
	ptr_AdvancedDisplayCrashJmpBck = { {0x0091FB7A, baseHandle + 0x0051E34A} };			// Code | 8a 51 04 57 8b 7e 0c 88 10 2b 01 33 d2 (fourth opcode)
	ptr_PortAudioInCrash = { {0x00C43AF5, baseHandle + 0x00842C25} };		// Code | 8b 85 c8 fe ff ff 80 b8 df 1b 00 00 00 (two opcodes before this - cmp)
	ptr_AdditionalAudioDevicesCrash = { { 0x00E7CF70, baseHandle + 0x00A7BFD0 } };   // Code 8b 8d c4 fd ff ff 8b 1c 81
	// Jump table | cases 5 and 6 of the sound error switch (the exclusive-mode warnings), and the switch exit.
	ptr_AudioExclusivityWarningCases = { { 0x00788DBC, baseHandle + 0x00389ABC } };
	ptr_AudioExclusivityWarningExit = { { 0x00788D62, baseHandle + 0x00389A62 } };
	ptr_ModdedPtrCrashFix = { {0x0001C640, 0x0001C8A0} };		// Code | 89 46 1c 89 46 2c 89 7e 28 (MOV for ForceSuccess)
	ptr_ControllerAxisBounds = { {0x005E2080, baseHandle + 0x001E3070} };
	ptr_ControllerAxisBoundsJmpBck = { {0x005E2086, baseHandle + 0x001E3076} };
	ptr_InvalidInputTreeRootCheck = { {0x0092DB50, baseHandle + 0x00570130} };
	ptr_InvalidInputTreeRootJmpBck = { {0x0092DB58, baseHandle + 0x00570138} };
	ptr_InvalidInputTreeRootEmptyJmpBck = { {0x0092DBF0, baseHandle + 0x005701D0} };
	ptr_indexKeyStringTable = { {0x012E8BB8, baseHandle + 0x00EE9BB8} };				// Static Memory | 101 char* to "0".."100", used as JSON keys for phrase iterations, difficulties, etc. 82 code refs in .text on both builds
	ptr_jsonFindByPath = { {0x00880A40, baseHandle + 0x004811B0} };				// Code | 55 8b ec 83 ec 14 a1 ? ? ? ? 33 c5 89 45 fc (JSON object path lookup)
	ptr_jsonFindByPathJmpBck = { {0x00880A46, baseHandle + 0x004811B6} };			// Code | ptr_jsonFindByPath + 0x6, after the 6 stolen prologue bytes
	ptr_jsonResolveByPath = { {0x00880B00, baseHandle + 0x00481270} };				// Code | Same prologue, directly after ptr_jsonFindByPath (JSON path lookup that resolves the value)
	ptr_jsonResolveByPathJmpBck = { {0x00880B06, baseHandle + 0x00481276} };		// Code | ptr_jsonResolveByPath + 0x6

	// Lyrics glyph count (lyrics renderer + 0x9C). Every instruction that reads or writes it as 16 bits.
	ptr_lyricsGlyphCountConstructor = { {0x0082B98A, baseHandle + 0x0042BCFA} };	// Code | 66 89 90 9c 00 00 00 (renderer constructor)
	ptr_lyricsGlyphCountReset = { {0x0082DE17, baseHandle + 0x0042E187} };			// Code | 66 89 87 9c 00 00 00 (lyrics setup, reset)
	ptr_lyricsGlyphCountAdd = { {0x0082E26F, baseHandle + 0x0042E5DF} };			// Code | 66 01 90 9c 00 00 00 (lyrics setup, per line)
	ptr_lyricsGlyphCountPositions = { {0x0082C001, baseHandle + 0x0042C371} };		// Code | 0f b7 8b 9c 00 00 00 (mesh setup, vertex count)
	ptr_lyricsGlyphCountTexCoords0 = { {0x0082C02D, baseHandle + 0x0042C39D} };		// Code | 0f b7 83 9c 00 00 00
	ptr_lyricsGlyphCountTexCoords1 = { {0x0082C05C, baseHandle + 0x0042C3CC} };		// Code | 0f b7 83 9c 00 00 00
	ptr_lyricsGlyphCountIndices = { {0x0082C152, baseHandle + 0x0042C4C2} };		// Code | 0f b7 83 9c 00 00 00 (index count)
	ptr_lyricsGlyphCountIndexLoopStart = { {0x0082C1BC, baseHandle + 0x0042C52C} };	// Code | 66 3b 8b 9c 00 00 00
	ptr_lyricsGlyphCountIndexLoop = { {0x0082C224, baseHandle + 0x0042C594} };		// Code | 0f b7 bb 9c 00 00 00

	// Hand shape chord repeats on song load (function at 0x0055D490, same code on both builds)
	ptr_handShapeScan = { {0x0055D96F, baseHandle + 0x0015ED1F} };				// Code | 8b 8d 48 f6 ff ff (before the first note walk)
	ptr_handShapeScanJmpBck = { {0x0055D975, baseHandle + 0x0015ED25} };
	ptr_handShapeRepeatLoop = { {0x0055DA34, baseHandle + 0x0015EDE4} };			// Code | d9 47 0c d8 d9 (second walk, from the repeat note)
	ptr_handShapeNext = { {0x0055DD5A, baseHandle + 0x0015F10A} };					// Code | 8b 8d 34 f6 ff ff (next hand shape)

	// Splitting hand shapes at anchor starts on song load (function at 0x0055F3F0, same code on both builds)
	ptr_splitSpanLoop = { {0x0055F4B6, baseHandle + 0x00160866} };					// Code | d9 44 31 04 d9 5d e0 (top of the hand shape walk)
	ptr_splitSpanLoopJmpBck = { {0x0055F4BD, baseHandle + 0x0016086D} };
	ptr_splitSpanLoopDone = { {0x0055F619, baseHandle + 0x001609C9} };				// Code | 8b f3 2b 75 d0 (after the walk)

	// Per frame lyrics glyph walk in the lyrics renderer update (0x0082E2B0, same code on both builds)
	ptr_lyricsGlyphWalk = { {0x0082E6E1, baseHandle + 0x0042EA51} };				// Code | dd 05 ?? ?? ?? ?? 89 7d f0 8b be b8 00 00 00 8b 8e bc 00 00 00
	ptr_lyricsGlyphWalkJmpBck = { {0x0082E6E7, baseHandle + 0x0042EA57} };
	ptr_lyricsGlyphWalkDone = { {0x0082E7F4, baseHandle + 0x0042EB64} };			// Code | f6 05 ?? ?? ?? ?? 01 (after the walk)

	// Anchor phrase starts on song load (loop in the song load finishing step, same code on both builds)
	ptr_anchorPhraseStarts = { {0x0055AECD, baseHandle + 0x0015C27D} };				// Code | c7 44 24 38 00 00 00 00 8b 54 24 20
	ptr_anchorPhraseStartsJmpBck = { {0x0055AED5, baseHandle + 0x0015C285} };
	ptr_anchorPhraseStartsDone = { {0x0055B0FE, baseHandle + 0x0015C4AE} };			// Code | 8b 7b 40 8b 4b 44 8b 74 24 28 (after the anchor loop)

	// 10000 second limit on the anchor end search in the song load function at 0x0055B430 (FLD float ptr [10000.0f])
	ptr_anchorEndSearchLimit = { {0x0055B62D, baseHandle + 0x0015C9DD} };			// Code | d9 05 c0 d5 13 01 c7 45 f0 00 00 00 00
	ptr_lastPhraseEndLimit = { {0x0055B8C2, baseHandle + 0x0015CC72} };			// Code | d9 05 c0 d5 13 01 eb 02

	// Anchor zone lookup during play (per frame anchor zone update at 0x007E5260, same code on both builds)
	ptr_anchorZoneWalkA = { {0x007E5771, baseHandle + 0x003E6141} };				// Code | 3b f7 0f 84 ?? ?? ?? ?? 8d a4 24 00 00 00 00 d9 44 24 28 d9 06
	ptr_anchorZoneWalkAJmpBck = { {0x007E5780, baseHandle + 0x003E6150} };
	ptr_anchorZoneWalkAEmpty = { {0x007E5809, baseHandle + 0x003E61D9} };
	ptr_anchorZoneWalkADone = { {0x007E57F9, baseHandle + 0x003E61C9} };			// Code | 3a 5c 24 12 75 55
	ptr_anchorZoneWalkB = { {0x007E5A06, baseHandle + 0x003E63D6} };				// Code | 3b f7 0f 84 ?? ?? ?? ?? 8b ff d9 44 24 3c d9 06
	ptr_anchorZoneWalkBJmpBck = { {0x007E5A10, baseHandle + 0x003E63E0} };
	ptr_anchorZoneWalkBEmpty = { {0x007E5A99, baseHandle + 0x003E6469} };
	ptr_anchorZoneWalkBDone = { {0x007E5A89, baseHandle + 0x003E6459} };			// Code | 3a 5c 24 12 75 11

	// Preroll anchor lookup during play, in the per frame preroll update (0x00462170; 0x00232520 on Dec 2024)
	ptr_prerollNoteSearch = { {0x004624B8, baseHandle + 0x00062868} };				// Code | 8b 72 30 dd d8 (before the note walk)
	ptr_prerollNoteSearchJmpBck = { {0x004624BD, baseHandle + 0x0006286D} };
	ptr_prerollAnchorFound = { {0x00462589, baseHandle + 0x00062939} };				// Code | 8a 4e 10 3a 4b 10 (fret / width comparison)
	ptr_prerollNextAnchor = { {0x00462608, baseHandle + 0x000629B8} };				// Code | 83 c3 1c 3b 5d bc (next upcoming anchor)

	// Per phrase iteration difficulty caches (256 ints inside the dynamic difficulty component at + 0x38, the score attack difficulty component at + 0x18)
	ptr_phraseDifficultyCompute = { {0x0043C660, baseHandle + 0x0003A070} };		// Code | 56 57 8b f9 8b 48 0c 8b 71 7c (component in EAX, phrase iteration in ECX)
	ptr_ddFillPhraseDifficulties = { {0x00439E60, baseHandle + 0x0003A0D0} };		// Code | 55 8b ec 51 8b 45 08 80 78 14 00 (fills the cache)
	ptr_ddGetPhraseDifficulty = { {0x00439DF0, baseHandle + 0x0003A000} };			// Code | Reads one cached difficulty
	ptr_ddResolvePhraseDifficulty = { {0x00439E20, baseHandle + 0x0003A030} };		// Code | Reads one cached difficulty, with fallback
	ptr_ddConstructed = { {0x004392B2, baseHandle + 0x000394C2} };					// Code | 5f 8b c6 5b 59 5d, end of the component constructor
	ptr_ddConstructedJmpBck = { {0x004392B8, baseHandle + 0x000394C8} };			// Code | c2 04 00
	ptr_saFillPhraseDifficulties = { {0x0043C6C0, baseHandle + 0x0003C8B0} };		// Code | Fills the cache
	ptr_saGetPhraseDifficulty = { {0x0043C610, baseHandle + 0x0003C860} };			// Code | Reads one cached difficulty
	ptr_saConstructed = { {0x0046D2F8, baseHandle + 0x0006D688} };					// Code | 8b 7c 24 10 eb 02, right after the score attack setup creates the component
	ptr_saConstructedJmpBck = { {0x0046D300, baseHandle + 0x0006D690} };

	// Phrase banner limit. Same code on both builds.
	ptr_phraseBannerBuild = { {0x0081C050, baseHandle + 0x0041C700} };				// Code | 55 8b ec 83 e4 f8 83 ec 3c 53 8b 5d 0c 8b 4b 0c 2b 4b 08 (builds the banner)
	ptr_phraseBannerBuildLimitJump = { {0x0081C079, baseHandle + 0x0041C729} };		// Code | 83 f8 64 [0f 87 8d 01 00 00] (the ja after cmp eax, 0x64)
	ptr_phraseBannerWriteAllPhrases = { {0x0081C830, baseHandle + 0x0041CEE0} };		// Code | 55 8b ec 83 ec 60 53 56 68 d0 06 00 00 6a 00 57 (writes every phrase slot)
	ptr_phraseBannerWritePhraseHeight = { {0x0081C9F0, baseHandle + 0x0041D0A0} };	// Code | 55 8b ec dd 05 ? ? ? ? 83 ec 4c d9 e8 53 8b 5d 08 (writes one phrase's height)
	ptr_phraseBannerWritePhraseState = { {0x0081CAC0, baseHandle + 0x0041D170} };	// Code | 55 8b ec 51 d9 e8 8b 45 08 d9 55 fc 89 41 24 (writes one phrase's state)
	ptr_phraseBannerRender = { {0x00821480, baseHandle + 0x00421B40} };				// Code | 55 8b ec 83 ec 10 57 8b f8 80 bf 60 07 00 00 00 (draws the banner)
	ptr_phraseBannerScreenWidth = { {0x0081BFD0, baseHandle + 0x0041C680} };			// Code | 55 8b ec 83 ec 48 83 b8 7c 07 00 00 00 74 0a d9 05 (the width the banner is laid out in: 1024 for menu banners, else the resolution width)

	// Per difficulty level anchor pass on song load (function at 0x0055DDC0, rva 0x0015F170 on Dec 2024; same code on both builds)
	ptr_anchorPassPhraseScan = { {0x0055DF0C, baseHandle + 0x0015F2BC} };			// Code | c6 85 ac fe ff ff 00 (before the phrase iteration note loop)
	ptr_anchorPassPhraseScanJmpBck = { {0x0055DF13, baseHandle + 0x0015F2C3} };
	ptr_anchorPassPhraseScanDone = { {0x0055DF17, baseHandle + 0x0015F2C7} };		// Code | 8b b5 98 fe ff ff (after the loop)
	ptr_anchorPassPhraseScanDoneJmpBck = { {0x0055DF1D, baseHandle + 0x0015F2CD} };
	ptr_anchorPassNoteScan = { {0x0055E212, baseHandle + 0x0015F5C2} };				// Code | 8b 85 08 ff ff ff (before the anchor note loop)
	ptr_anchorPassNoteScanJmpBck = { {0x0055E218, baseHandle + 0x0015F5C8} };
	ptr_anchorPassNoteScanDone = { {0x0055E3F3, baseHandle + 0x0015F7A3} };			// Code | 80 bd 1e ff ff ff 00 (after the loop)
	ptr_anchorPassNoteScanDoneJmpBck = { {0x0055E3FA, baseHandle + 0x0015F7AA} };
	ptr_anchorPassLookahead = { {0x0055E400, baseHandle + 0x0015F7B0} };			// Code | 8b 85 98 fe ff ff (empty anchor lookahead)
	ptr_anchorPassLookaheadJmpBck = { {0x0055E406, baseHandle + 0x0015F7B6} };
	ptr_anchorPassRemoveAnchor = { {0x0055E5B1, baseHandle + 0x0015F961} };			// Code | c6 85 1d ff ff ff 01 (lookahead says remove)
	ptr_anchorPassLookaheadDone = { {0x0055E5B8, baseHandle + 0x0015F968} };		// Code | 80 bd 1f ff ff ff 00 (lookahead says keep, or after it)
	ptr_anchorPassLookaheadDoneJmpBck = { {0x0055E5BF, baseHandle + 0x0015F96F} };
	ptr_anchorPassSkipBeforePhrase = { {0x0055E192, baseHandle + 0x0015F542} };		// Code | 0f 8a ec 11 00 00 eb 04 (anchor starts before the phrase iteration: jp 0x0055F384)
	ptr_anchorPassSkipAfterPhrase = { {0x0055E1B1, baseHandle + 0x0015F561} };		// Code | 0f 85 c9 11 00 00 de e1 (starts at or after its end: jnz 0x0055F380)
	ptr_anchorPassSkipAtPhraseEnd = { {0x0055E1C4, baseHandle + 0x0015F574} };		// Code | 0f 85 ba 11 00 00 8b 4e (starts within 0.002 of its end: jnz 0x0055F384)
	ptr_anchorPassAnchorLoopNext = { {0x0055F384, baseHandle + 0x00160734} };		// Code | 8b 4e 04 2b 0e 8b 9d b8 (next step of the anchor loop)
	// Chart prep pass on song load (function at 0x0055B430, rva 0x0015C7E0 on Dec 2024; same code on both builds)
	ptr_chartPrepAnchors = { {0x0055B607, baseHandle + 0x0015C9B7} };
	ptr_chartPrepAnchorsJmpBck = { {0x0055B60C, baseHandle + 0x0015C9BC} };
	ptr_chartPrepAnchorsDone = { {0x0055B9A8, baseHandle + 0x0015CD58} };
	ptr_chartPrepAnchorsDoneJmpBck = { {0x0055B9AE, baseHandle + 0x0015CD5E} };
	ptr_chartPrepNoteAnchors = { {0x0055BDCD, baseHandle + 0x0015D17D} };
	ptr_chartPrepNoteAnchorsJmpBck = { {0x0055BDD3, baseHandle + 0x0015D183} };
	ptr_chartPrepNoteAnchorsDone = { {0x0055BE2B, baseHandle + 0x0015D1DB} };
	ptr_chartPrepNoteAnchorsDoneJmpBck = { {0x0055BE31, baseHandle + 0x0015D1E1} };
	ptr_chartPrepEmptyLoop = { {0x0055BF2E, baseHandle + 0x0015D2DE} };
	ptr_chartPrepEmptyLoopJmpBck = { {0x0055BF34, baseHandle + 0x0015D2E4} };
	ptr_chartPrepEmptyLoopDone = { {0x0055BFA0, baseHandle + 0x0015D350} };
	ptr_chartPrepNoteShapes = { {0x0055C333, baseHandle + 0x0015D6E3} };
	ptr_chartPrepNoteShapesJmpBck = { {0x0055C339, baseHandle + 0x0015D6E9} };
	ptr_chartPrepNoteShapesDone = { {0x0055C453, baseHandle + 0x0015D803} };
	ptr_chartPrepNoteShapesDoneJmpBck = { {0x0055C459, baseHandle + 0x0015D809} };
	ptr_chartPrepNoteLinks = { {0x0055C5F7, baseHandle + 0x0015D9A7} };
	ptr_chartPrepNoteLinksJmpBck = { {0x0055C5FD, baseHandle + 0x0015D9AD} };
	ptr_chartPrepNoteLinksDone = { {0x0055C6FB, baseHandle + 0x0015DAAB} };
	ptr_chartPrepNoteLinksDoneJmpBck = { {0x0055C701, baseHandle + 0x0015DAB1} };
	ptr_chartPrepSpans = { {0x0055C7AC, baseHandle + 0x0015DB5C} };
	ptr_chartPrepSpansJmpBck = { {0x0055C7B2, baseHandle + 0x0015DB62} };
	ptr_chartPrepSpansDone = { {0x0055C9A6, baseHandle + 0x0015DD56} };
	ptr_chartPrepSpansDoneJmpBck = { {0x0055C9AC, baseHandle + 0x0015DD5C} };
	ptr_chartPrepSections = { {0x0055CB14, baseHandle + 0x0015DEC4} };
	ptr_chartPrepSectionsJmpBck = { {0x0055CB1A, baseHandle + 0x0015DECA} };
	ptr_chartPrepSectionsDone = { {0x0055CD00, baseHandle + 0x0015E0B0} };
	ptr_chartPrepSectionsDoneJmpBck = { {0x0055CD06, baseHandle + 0x0015E0B6} };

	// Window focus check
	ptr_IsWindowInFocus = { {0x1251A78, baseHandle + 0x00E52A78} };						// Static Memory | 00 00 00 80 01 00 00 00 04 00 00 00 01 00 00 00 (second variable)
	ptr_WindowNotInFocusValue = { {0xEC5D46, baseHandle + 0x00AC5486} };    // Code | c6 05 <IsWindowInFocus> 00 c3: the immediate of the setter that writes 0.
	// Window-procedure focus loss: PUSH ESI; CALL the native pause event.
	patch_FocusLostPauseCall = { {0x0078CA4B, baseHandle + 0x0038D82B} };

	// Lua Hijack
	// Gamebryo Game Engine
	ptr_luaBehaviorModule = { {0x019a4664, baseHandle + 0x005865D0 } };					// Code | Export
	ptr_luaEngineCoreModule = { {0x01c5ffb5, baseHandle + 0x00807300 } };							// Code | Export
	ptr_luaInputModule = { {0x019d7f58, baseHandle + 0x005B7F50 } };						// Code | Export
	ptr_luaAnimationModule = { {0x01c6d459, baseHandle + 0x00814060 } };					// Code | Export
	// Rocksmith
	ptr_luaMainGameModule = { {0x0178e7c7, baseHandle + 0x0039A870 } };						// Code | Export
	ptr_luaDetectionModule = { {0x0176be6f, baseHandle + 0x0037B160 } };				// Code | Export
	ptr_luaGameplayModule = { {0x0176d7fb, baseHandle + 0x0037CF30 } };					// Code | Export
	ptr_luaGuitarModule = { {0x0176eaef, baseHandle + 0x0037DEF0 } };				// Code | Export
	ptr_luaGuitarcadeModule = { {0x01779cbf, baseHandle + 0x00388CD0 } };					// Code | Export
	ptr_luaAudioModule = { {0x0178261b, baseHandle + 0x00390A70} };				// Code | Export
	ptr_luaMenuModule = { {0x018c2595, baseHandle + 0x004B6D80 } };					// Code | Export
	ptr_luaVenueModule = { {0x018c3d08, baseHandle + 0x004B7F00} };					// Code | Export
	// Misc
	ptr_luaFlashModule = { {0x01c75fcc, baseHandle + 0x0081CCC0 } };						// Code | Export | Scaleform x Flash
	ptr_luaWwiseModule = { {0x01cb197d, baseHandle + 0x00854FF0 } };						// Code | Export | Wwise

	// Sample Rate mod
	ptr_sampleRateRequirementAudioOutput = { {0x00EC6508, baseHandle + 0x00AC5CB8 } };			// Code | 48 b8 80 bb 00 00 (second opcode)
	ptr_sampleRateRequirementAudioOutput_JmpBck = { {0x00EC650D, baseHandle + 0x00AC5CBD } };	// Code | 48 b8 80 bb 00 00 (opcode after this)
	ptr_sampleRateDivZeroCrash = { {0x00F13896, baseHandle + 0x00B13D26 } };					// Code | f7 f3 c1 ee 10 89 4d c4 89 5d f0 39 45 f8 (first opcode)
	ptr_sampleRateDivZeroCrash_JmpBck = { {0x00F1389B, baseHandle + 0x00B13D2B } };				// Code | 89 4d c4 89 5d f0 39 45 f8 (first opcode)
	ptr_sampleRateSize = { {0x135198C, baseHandle + 0x00F5298C } };								// Static Memory | 00 40 1c 46 02 00 00 00 00 00 00 00 (second variable)
	ptr_sampleRateBuffer = { {0x1251A9C, baseHandle + 0x00E52A9C } };							// Static Memory | 80 bb 00 00 80 00 00 00 (second variable)

	ptr_stringColor = { {0x135F58C, baseHandle + 0x00F6058C } };								// Static Memory | 56 e8 ? ? ? ? 83 c4 04 89 46 14 (look at variable set at end of function)
	ptr_drunkShit = { {0x12F7C20, baseHandle + 0x00EF8C20 } };									// Static Memory | ab aa aa 3e (first variable)

	ptr_scrollSpeedMultiplier = { {0x1190F40, baseHandle + 0x00D90EF0 } };						// Static Memory | 01 db 0f 49 40 db 0f 49 40 00 00 00 00 00 00 14 40 (second variable)
	Offsets::ref_scrollSpeedMultiplier = ((volatile double*)ptr_scrollSpeedMultiplier.Get());
	patch_SongPreviewWwiseEvent = { {0x011B1818, baseHandle + 0x00DB3088 } };					// Static Memory | Name format of the song preview sound event
	steamApiUri = { {0x011DC908, baseHandle + 0x00DDE1D8 } };									// Static Memory | "%s://api.steampowered.com ..."

	ptr_rootObject = { {0x00F5F588, 0x00F60588} };											// Memory | Pointer to the root of the game's object tree

	patch_scrollSpeedLTTarget = { {0x0046A319, baseHandle + 0x006A7E9 } };					// Code | d9 43 1c d8 89 c0 00 00 00 de e9 d9 5d e0 (first opcode)
	patch_scrollSpeedGTTarget = { {0x0046A2E9, baseHandle + 0x006A7B9 } };					// Code | d9 43 1c d8 89 c0 00 00 00 d8 43 20 (first opcode)

	func_wwiseOutputCallback = { {0x00EF6A80, baseHandle + 0x00AF6840} };											// Code | 55 8b ec 56 8b 75 1c 57 8d 7e 10 57 ff 15 (callback of the PortAudio output stream, stream+0xC).

	// Calibration meter volume sample count. Both sit in the block that sizes the volume-averaging ring
	// buffer to the current framerate, even though the buffer is a fixed 100 floats per player.
	ptr_calibrationSampleCountClamp = { {0x005EA378, baseHandle + 0x001EADF1} };		// Code | d9 81 c0 00 00 00 d9 e8 de f1 (0x4D bytes after the first byte in the mask - the 10 byte load + store pair 8b 54 24 10 89 93 88 07 00 00)
	ptr_calibrationSampleCountClampJmpBck = { {0x005EA382, baseHandle + 0x001EADFB} };	// Code | ptr_calibrationSampleCountClamp + 0xA, the first byte after the 10 stolen ones (d9 6c 24 0e)

	// Large profile save / load. All of these sit in the profile JSON writer, the PRFLDB writer (the function that
	// compresses, encrypts and writes the file) and the profile load.
	ptr_profileSaveCloneSection = { {0x0089709F, baseHandle + 0x00496C50} };			// Code | 8b 13 8b 52 10 8d 45 cc 50 8b cb ff d2 (first opcode - the virtual call that copies a section)
	ptr_profileSaveCloneSectionJmpBck = { {0x008970E0, baseHandle + 0x00496C91} };		// Code | 8b 13 8b 42 04 8b cb ff d0 8b 7d c8 (first opcode - the section's release)
	ptr_profileSavePrintRoot = { {0x00897162, baseHandle + 0x00496D13} };				// Code | 8b 45 c4 8b 13 8b 52 68 6a 00 50 68 (first opcode - the call that prints the root object)
	ptr_profileSavePrintRootJmpBck = { {0x0089717B, baseHandle + 0x00496D2C} };		// Code | 8b 03 8b 50 04 8b cb ff d2 8b 4d d4 (first opcode - the root object's release)
	ptr_profileSaveCompressBoundCall = { {0x007CE0F7, baseHandle + 0x003CEC87} };		// Code | 8b 4d 0c 51 e8 ? ? ? ? 83 c4 04 89 45 d4 83 c0 24 (the e8)
	ptr_profileSaveCompress2Call = { {0x007CE147, baseHandle + 0x003CECD7} };			// Code | 8b 4d d8 51 8d 55 d4 8d 46 14 52 50 e8 ? ? ? ? 83 c4 14 (the e8)
	func_profileJsonWriter = { {0x007CDCD0, baseHandle + 0x00496B10} };				// Code | Pushed as the first callback of the print call in the profile JSON writer (push imm32 right after push 0 / push eax)
	func_zlibDeflateInit = { {0x00E351D0, baseHandle + 0x00A34250} };					// Code | zlib 1.2.7 deflateInit_, first call in compress2
	func_zlibDeflate = { {0x00E34720, baseHandle + 0x00A337A0} };						// Code | zlib 1.2.7 deflate, second call in compress2
	func_zlibDeflateEnd = { {0x00E33500, baseHandle + 0x00A32580} };					// Code | zlib 1.2.7 deflateEnd, third call in compress2
	ptr_profileLoadClearDocument = { {0x007CDABE, baseHandle + 0x003CE6BE} };			// Code | 8b 56 14 8d 4e 10 88 45 0f (first opcode, right after the profile parse)
	ptr_profileLoadClearDocumentJmpBck = { {0x007CDAE7, baseHandle + 0x003CE6E7} };	// Code | 80 7d 0f 00 75 0e c7 47 08 04 00 00 00 (first opcode)
	func_engineStringDestroy = { {0x0085C810, baseHandle + 0x00555910} };				// Code | 8b 41 14 8d 51 10 3b c2 74 3e 56 8b 31 85 f6 74 36 (start of function)
	ptr_profileLoadTick = { {0x008CB326, baseHandle + 0x004CA986} };					// Code | 80 7b 68 00 0f 84 ? ? ? ? 83 3d (the 83 3d - the profile tick's start / wait / finish block)
	ptr_profileLoadTickJmpBck = { {0x008CB418, baseHandle + 0x004CAA78} };			// Code | Target of the 0f 84 above (8b 8c 24 10 01 00 00, the epilogue)
	ptr_profileAdapter = { {0x01374E94, baseHandle + 0x00F75E94} };			// Static Memory | The dword compared by the 83 3d above
	ptr_gameServices = { {0x0135FBFC, baseHandle + 0x00F60BFC} };						// Static Memory | Same global as func_ecxAddress (game services, save manager at +0x30)
	ptr_profileParseCall = { {0x00896CDC, baseHandle + 0x0049681C} };				// Code | 8d 54 24 10 52 8d 44 24 2c 6a 00 50 e8 (the e8 - the JSON parse in the profile parse)
	ptr_profileSaveCall = { {0x007CD730, baseHandle + 0x003CE330} };		// Code | 8b ce c7 46 08 00 00 00 00 c7 46 0c 00 00 00 00 c7 46 10 00 00 00 00 e8 (the e8 - the profile save call)
	func_jsonNumberHash = { {0x0087FEF0, baseHandle + 0x00480650} };				// Code | 55 8b ec 83 ec 10 dd 00 68 1d f3 01 00 d9 7d fe (start of function - hashes a double in EAX)
	func_jsonNumberTableRehash = { {0x008800E0, baseHandle + 0x00480880} };		// Code | 55 8b ec 8b 47 08 d9 47 28 db 47 08 (start of function - the one the number table's insert calls; table in EDI)
	ptr_jsonNumberTable = { {0x013604C8, baseHandle + 0x00F614C8} };				// Static Memory | a1 ? ? ? ? after the EnterCriticalSection in the number intern function
	ptr_jsonNumberTableLock = { {0x01358154, baseHandle + 0x00F59154} };			// Static Memory | 8b 35 ? ? ? ? at the start of the number intern function
	func_getAllocatorOwner = { {0x0091FFA0, baseHandle + 0x0051E770} };				// Code | 80 3d ? ? ? ? 00 74 06 a1 ? ? ? ? c3 f6 05 (start of function - returns the allocator owner in EAX)
	func_playnextTrim = { {0x0056DF00, baseHandle + 0x0016F690} };	// Code | 55 8b ec 83 ec 18 53 56 8d 45 f8 57 50 8b 45 08 e8 (start of function - the PlaynextStats trim)
	func_profileSongs = { {0x0056D9D0, baseHandle + 0x0016F170} };			// Code | The e8 at the end of the pattern above (finds the profile's songs - profile id in EAX, out pointer on the stack)
	// Static Memory | a1 ? ? ? ? 8d 4e 3c 51 (the a1, in the display settings getter)
	ptr_renderer = { {0x01360AF0, baseHandle + 0x00F61AF0} };
	// Code | 8d bb 5c 01 00 00 57 (lea edi, [ebx+0x15C]; push edi - the CreateDevice out parameter in the renderer's setup)
	ptr_rendererDeviceSite = { {0x00BCB8A4, baseHandle + 0x007CABE4} };
	// Four stereo-to-mono conversions in a row, 0x30 apart: 8-bit, 16-bit, 32-bit (and 24-bit), float. cdecl (to, from, frames).
	func_stereoToMono8 = { {0x00E712F0, baseHandle + 0x00A70320} };
	func_stereoToMono16 = { {0x00E71320, baseHandle + 0x00A70350} };
	func_stereoToMono32 = { {0x00E71350, baseHandle + 0x00A70380} };
	func_stereoToMonoFloat = { {0x00E71380, baseHandle + 0x00A703B0} };
	// Static Memory | c7 05 ? ? ? ? 01 01 00 00 66 89 0d (the c7 05 address, in the settings getter)
	ptr_iniSettings = { {0x0138ABF0, baseHandle + 0x00F8BBF0} };

	// Zero RVAs disable unmapped DLC scan sites; byte-check mapped sites before patching.
	enumDeep49E105 = { {0x0049E105, baseHandle + 0x0009E995} };
	enumDeep8DC12D = { {0x008DC12D, baseHandle + 0x004DB57D} };
	enumMapperHash = { {0x0049BFD0, baseHandle + 0x0009C7C0} };
	enumMapperHashCall0 = { {0x0049DC08, baseHandle + 0x0009E3F8} };
	enumMapperHashCall1 = { {0x0049DC94, baseHandle + 0x0009E484} };
	enumInner49DAB2 = { {0x0049DAB2, baseHandle + 0x0009E2A2} };
	enumMenuReady = { {0x0065F1D0, baseHandle + 0x002600A0} };
	enumStageInsert = { {0x00414724, baseHandle + 0x000148B4} };
	enumStageInsertNonDlc = { {0x0041483B, baseHandle + 0x000149CB} };
	enumStageRemove = { {0x00414DFE, baseHandle + 0x00014F8E} };
	enumStageTeardown = { {0x004141BE, baseHandle + 0x0001434E} };
	enumStageInternCall = { {0x008A38E4, baseHandle + 0x004A31B4} };
	enumStageIntern = { {0x0089C550, baseHandle + 0x0049C130} };
	enumStageReleaseStart = { {0x008A3AE5, baseHandle + 0x004A33B5} };
	enumStageReleaseEnd = { {0x008A3B60, baseHandle + 0x004A3430} };
	enumStageDuplicateStart = { {0x004144E8, baseHandle + 0x00014678} };
	enumStageDuplicateCreate = { {0x00414502, baseHandle + 0x00014692} };
	enumStageDuplicateHit = { {0x00414642, baseHandle + 0x000147D2} };
	enumStageInternLock = { {0x0135815C, baseHandle + 0x00F5915C} };
	enumStagePackages = { {0x0135F51C, baseHandle + 0x00F6051C} };
	ptr_enumReadIndexCall = { {0x008A33B7, baseHandle + 0x004A2C87} };
	func_enumReadIndex = { {0x008A3440, baseHandle + 0x004A2D10} };
	ptr_enumNameHashCall = { {0x0089C588, baseHandle + 0x0049C168} };
	func_enumNameHash = { {0x0089C2A0, baseHandle + 0x0049BE80} };
	ptr_enumOpenCall = { {0x008CA407, baseHandle + 0x004C9A67} };
	func_enumOpen = { {0x0049B360, baseHandle + 0x0009BBB0} };
	func_enumReadEntry = { {0x008A4060, baseHandle + 0x004A3930} };
	func_enumInflate = { {0x00E316E0, baseHandle + 0x00A30790} };

	// Song release dates
	hookAddr_SongDatesMount = { {0x008CA4A1, baseHandle + 0x004C9B01} };			// Code | 8b d8 83 c4 18 (right after the DLC package installer's mount call)
	hookAddr_SongDatesBuilder = { {0x00575040, baseHandle + 0x001766D1} };			// Code | Sept: 57 ff 94 24 80 00 00 00, Learn & Play: 8b 74 24 44 56 (song entry handed to the list)
	hookAddr_SongDatesScoreAttack = { {0x0069F5BF, baseHandle + 0x002A0125} };		// Code | 8b 74 24 24 8d 84 24 bc 01 00 00 (Score Attack song entry done)
	func_SongDatesFormat = { {0x008FE040, baseHandle + 0x004FD110} };				// Code | 55 8b ec 8d 45 0c 50 51 8b 4d 08 e8 30 00 00 00 5d c3 (game string sprintf)
	func_dlcPackageInstall = { {0x008CA3B0, baseHandle + 0x004C9A10} };
	// Content package installer +0x339: absolute load operand.
	ptr_dlcOwnershipService = { {0x013581E8, baseHandle + 0x00F591E8} };
	// Content object getter: +0xA4.
	enumAnchorContentRead = { {0x008C9563, baseHandle + 0x004C8B13} };
	// Apps interface query in the content package installer.
	enumAnchorAppsRead = { {0x008DC122, baseHandle + 0x004DB572} };
	// Shutdown jumps to this empty diagnostic stub.
	func_enumDiagStub = { {0x00D141F0, baseHandle + 0x0034E550} };
	enumNameSplitPush = { {0x008CA791, 0} };
	func_enumNameSplitShim = { {0x01467F96, 0} };
	// Mapper hash character-count helper.
	func_mapperHashLength = { {0x008FDF80, baseHandle + 0x004FD050} };
	// Mapper hash character-at-index helper.
	func_mapperHashChar = { {0x008FD2E0, baseHandle + 0x004FC3B0} };
	// Character helpers read this table of 128 ones.
	ptr_mapperHashStrides = { {0x01190FA0, baseHandle + 0x00D90F50} };
	// Mapper hash prologue security-cookie operand.
	ptr_securityCookie = { {0x0125B240, baseHandle + 0x00E5C240} };
	// Mapper hash epilogue cookie check.
	func_securityCheckCookie = { {0x00F5AB08, baseHandle + 0x00B5B478} };
	// Character helper memset target.
	func_mapperHashMemset = { {0x00F5B0C0, baseHandle + 0x00B5BA30} };
	func_enumLlid = { {0x0049C030, baseHandle + 0x0009C820} };
	// The call to the LLID hash in the file lookup by LLID.
	enumLlidSearchCall = { {0x004A5314, baseHandle + 0x000A5954} };
	func_psarcLocate = { {0x008A4440, baseHandle + 0x004A3D10} };
	// Intern-node release in the PSARC TOC lookup.
	func_enumInternRelease = { {0x0089C7E0, baseHandle + 0x0049C3C0} };
	// PSARC TOC lookup +0x93: TOC hash-map find.
	func_psarcTocFind = { {0x008A4AC0, baseHandle + 0x0049C5F0} };
	func_vfsBackendOpen = { {0x0089DA50, baseHandle + 0x0049D060} };
	// Backend Open sort predicate.
	func_vfsSortPredicate = { {0x0089D340, baseHandle + 0x0049C950} };
	// Backend Open candidate sort.
	func_vfsSort = { {0x008A02B0, baseHandle + 0x0049FB30} };
	func_vfsCopyContainer = { {0x0089F4B0, baseHandle + 0x0049EBE0} };
	// PSARC Exists is vtable slot +0x18.
	func_psarcExists = { {0x008A4030, baseHandle + 0x004A3900} };
	func_psarcNormalise = { {0x008A4820, baseHandle + 0x004A4100} };
	ptr_psarcVtable = { {0x011D995C, baseHandle + 0x00DDB22C} };
	// Scalar deleting destructor, vtable slot 0.
	func_psarcDestructor = { {0x008A3780, baseHandle + 0x004A3050} };
	enumBannerStringDestroy = { {0x0085C810, baseHandle + 0x00555910} };
	// DLC service Tick is vtable slot 10.
	ptr_dlcServiceTickSlot = { {0x011DBF6C, baseHandle + 0x00DDD83C} };
	func_dlcServiceTick = { {0x008C9CB0, baseHandle + 0x004C9310} };
	// Tick first call: thiscall, service in ECX.
	func_dlcServiceLoadTick = { {0x008C6FD0, baseHandle + 0x004C6570} };
	// Tick second call: service in ESI, no stack arguments.
	func_dlcScanInstallNext = { {0x008C9F20, baseHandle + 0x004C9580} };
	// Scan queue pop_back: vector in EAX.
	func_dlcScanQueueRemoveLast = { {0x008CA8B0, baseHandle + 0x004C9F10} };
	// VFS existence probe calls the native access pointer at +0x13.
	func_fileExistsCheck = { {0x00499C30, baseHandle + 0x0009A470} };
	// Package-list absolute operand in the content package installer.
	ptr_packageList = { {0x0135F51C, baseHandle + 0x00F6051C} };
	// Load-step absolute operand for the package-load list.
	ptr_packageLoadQueue = { {0x0135F520, baseHandle + 0x00F60520} };
	// Package-install call to registration.
	ptr_dlcInstallRegisterCall = { {0x008CA7EA, baseHandle + 0x004C9E4A} };
	func_registerPackage = { {0x00414300, baseHandle + 0x00014490} };
	// Registration call to the package shader scan.
	ptr_packageShaderScanCall = { {0x0041472D, baseHandle + 0x000148BD} };
	// Shader scan ABI: cdecl, one stack argument.
	func_packageShaderScan = { {0x00414860, baseHandle + 0x000149F0} };
	// DLC notification-banner call site.
	ptr_dlcBannerCall = { {0x007BDFAB, baseHandle + 0x003BECCA} };
	func_showBanner = { {0x007524A0, baseHandle + 0x00352F80} };
	// Loader-thread call to the asset step.
	ptr_assetLoaderStepCall = { {0x0090ADF2, baseHandle + 0x00509A02} };
	// Asset step ABI: stdcall(this), AL indicates progress.
	func_assetLoaderStep = { {0x0090B570, baseHandle + 0x0050A180} };
}

namespace Offsets { // Addresses for pre-2021 patch are in the comments
	uintptr_t baseHandle; // Beginning of Rocksmith

	// Loft Settings
	std::vector<unsigned int> ptr_loft_nearOffsets{ 0x108, 0x14, 0x28, 0x7C };
	std::vector<unsigned int> ptr_loft_farOffsets{ 0x108, 0x14, 0x28, 0x80 };

	// True Tuning
	std::vector<unsigned int> ptr_trueTuningOffsets{ 0x10, 0x4, 0x135C };

	// Tuning - Textual Form
	std::vector<unsigned int> ptr_tuningTextOffsets{ 0x28, 0x44, 0x0 };

	// Current Note (Midi value: https://djip.co/w/wp-content/uploads/drupal/blog/logic-midi-note-numbers.png | 0 - 96 are used in Rocksmith).
	// Which offset from here holds the note depends on guitar or bass; see GuitarSpeak::GetCurrentNote.
	std::vector<unsigned int> ptr_guitarSpeakOffets{ 0x10, 0x4, 0x0 };

	// Removed do to access to Wwise calls.
	//// Mixer Volumes - the game uses 0x08 as the last offset for those mixer related things, so that could help with reducing pointerscan results - but I forgot about that, so only one of those uses 0x08 :P 
	//// If you don't need the old values, you can always just use SetRTPCValue them to whatever and they will stay in floats pointed to by these pointers 
	//uintptr_t ptr_songVolume = 0x00F4E91C;
	//std::vector<unsigned int> ptr_songVolumeOffsets{ 0x28, 0x7C0, 0x214, 0x7F4, 0xDC };
	//uintptr_t ptr_mixerVolumeBase = 0x00F4E71C;
	//std::vector<unsigned int> ptr_voOffsets = { 0xF50, 0xB44, 0x75C, 0xA5C, 0x74 };
	//std::vector<unsigned int> ptr_sfxOffsets = { 0xE6C, 0x234, 0xEDC, 0x0, 0x0, 0x74 };

	//uintptr_t ptr_playerVolumeBase = 0x00F4E738;
	//std::vector<unsigned int> ptr_playerOneGuitarOffsets = { 0xA4, 0x30, 0x4, 0x4, 0x68, 0x54 }; // Not set to the correct value in mic mode!
	//std::vector<unsigned int> ptr_playerOneBassOffsets = { 0x1C, 0x28, 0x3C, 0x0, 0x68, 0x28, 0x88 }; // Not updated - not sure how these work since there's same object for Player1/Player2 guitar and bass - maybe it even uses the same variable when you are in bass mode 
	//std::vector<unsigned int> ptr_playerTwoGuitarOffsets = { 0xBC, 0xB4, 0x4, 0x4, 0xBC, 0x8 }; // Will only have the correct value if you are in MP mode, otherwise 
	//std::vector<unsigned int> ptr_playerTwoBassOffsets = { 0x18, 0x18, 0x14, 0x68, 0xC, 0x28, 0x88 }; // Not updated

	//std::vector<unsigned int> ptr_micOffsets = { 0x18, 0x18, 0x14, 0x64, 0xC, 0x28, 0x88 }; // Not updated - this one is an oddball 

	// Force Enumeration
	std::vector<unsigned int> ptr_enumerateServiceOffsets{ 0x8, 0x4 };

	// Custom Song Lists
	const char* patch_ListSpaces = "\x58\x58\x90\x90\x90";
	const char* patch_ListNumbers = "\x5A\x5A\x90\x90\x90";
	const char* patch_SprintfArgs = "\x04";

	void Initialize();

	// Current Menu
	// uintptr_t ptr_currentMenu = 0x00F5C5AC;
	// std::vector<unsigned int> ptr_currentMenuOffsets{ 0x2C, 0x30, 0x8C, 0x0 }; // Old menu check, decided it loved to not work on some builds
	std::vector<unsigned int> ptr_currentMenuOffsets{ 0x28, 0x8C, 0x0 }; // But the offsets stay the same, hurray!
	std::vector<unsigned int> ptr_preMainMenuOffsets{ 0x28, 0x8C };

	// Song Speed (Riff Repeater Speed! Not Scroll Speed)
	std::vector<unsigned int> ptr_previewNameOffsets{ 0xBC, 0x0 };

	// Selected Profile Name
	std::vector<unsigned int> ptr_selectedProfileNameOffsets{ 0x18, 0x3C, 0x28, 0x1FC };

	// Two RTC Bypass
	/*
	Previous ver:

	uintptr_t ptr_twoRTCBypass = 0x017b9518;
	const char* ptr_twoRTCBypass_patch = "\xE9\x2F\x01\x00\x00\x90";
	const char* ptr_twoRTCBypass_original = "\x8B\xB5\x8C\xFF\xFF\xFF";*/

	const char* ptr_twoRTCBypass_patch_call = "\x90\x90\x90\x90\x90";
	const char* ptr_twoRTCBypass_patch_test = "\x90\x90";
	const char* ptr_twoRTCBypass_patch_jz = "\x90\x90";
	const char* ptr_twoRTCBypass_patch_mov = "\x90\x90\x90\x90\x90";
	const char* ptr_twoRTCBypass_patch_lea = "\x90\x90\x90\x90\x90\x90";
	const char* ptr_twoRTCBypass_original = "\x8B\x75\x8C";

	// Colorblind Mode
	std::vector<unsigned int> ptr_colorBlindModeOffsets{ 0x14, 0x24, 0x348 };

	// Objects
	 // 0x00F5C508
	std::vector<unsigned int> ptr_rootObjectOffsets{ 0xAC, 0x20, 0x24, 0x24, 0x0 };

	// Faster dynamic density / scroll speed change
	const char* patch_scrollSpeedChange = "\xD9\xE8\x90";

}

