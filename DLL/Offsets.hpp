#pragma once

#include "VersioningStruct.h"
#include "Framework/GameMemory.hpp"
#include <vector>
#include <cstddef>

namespace Offsets {
	// Initialize startup targets at module load, before Initialize runs.
	extern VersioningStruct<uintptr_t> startupProfileTickSlot;
	extern VersioningStruct<uintptr_t> startupProfileTick;
	extern VersioningStruct<uintptr_t> startupProfileFlowSlot;
	extern VersioningStruct<uintptr_t> startupProfileFlow;
	extern VersioningStruct<uintptr_t> startupProfileLoadDoneSlot;
	extern VersioningStruct<uintptr_t> startupProfileLoadDone;
	extern VersioningStruct<uintptr_t> startupConfigBoolSlot;
	extern VersioningStruct<uintptr_t> startupConfigBool;
	extern VersioningStruct<uintptr_t> startupServicesRoot;
	extern VersioningStruct<uintptr_t> startupConnectSingleton;
	extern VersioningStruct<uintptr_t> startupConnectVtable;
	extern VersioningStruct<uintptr_t> startupConnectSelect;
	extern VersioningStruct<uintptr_t> startupSelectorCall;
	extern VersioningStruct<uintptr_t> startupStartSelector;
	extern VersioningStruct<uintptr_t> startupConnectBegin;
	extern VersioningStruct<uintptr_t> startupTitleVtable;
	extern VersioningStruct<uintptr_t> startupTitleTick;
	extern VersioningStruct<uintptr_t> startupArmWarning;
	extern VersioningStruct<uintptr_t> startupProfileStore;
	extern VersioningStruct<uintptr_t> startupSignInDone;
	extern VersioningStruct<uintptr_t> startupInputModeGetter;
	extern VersioningStruct<uintptr_t> startupInputModeSetter;
	extern VersioningStruct<uintptr_t> startupDefaultInputMode;
	extern VersioningStruct<uintptr_t> startupProfileContinuation;
	extern VersioningStruct<uintptr_t> startupHandlerTail;
	extern VersioningStruct<uintptr_t> startupIntroTableEntry;
	extern VersioningStruct<uintptr_t> startupIntroStateZero;
	extern VersioningStruct<uintptr_t> startupIntroCleanup;
	extern VersioningStruct<uintptr_t> startupSceneObjectRemoval;
	extern VersioningStruct<uintptr_t> startupMenuRootSetup;
	extern VersioningStruct<uintptr_t> startupSplashCheck;
	extern VersioningStruct<uintptr_t> startupSplashSite;
	extern VersioningStruct<uintptr_t> startupSplashResume;
	extern VersioningStruct<uintptr_t> startupPreLoadClickVtable;

	// The engine's global texture list and source-texture vtables (Sept 2022 fixed VA, LNP module-relative).
	extern VersioningStruct<uintptr_t> textureListHead;
	extern VersioningStruct<uintptr_t> textureListLock;
	extern VersioningStruct<uintptr_t> fileTextureVtable54;
	extern VersioningStruct<uintptr_t> fileTextureVtable50;
	extern VersioningStruct<uintptr_t> renderDataVtable;
	extern VersioningStruct<uintptr_t> tunerManagerGlobal;
	extern uintptr_t baseHandle; // Beginning of Rocksmith

	// An offset from the start of Rocksmith as an address GameMemory reads, where a static pointer chain begins.
	inline Framework::GameAddress GameAddressOf(uintptr_t offset) {
		return static_cast<Framework::GameAddress>(baseHandle + offset);
	}

	inline VersioningStruct<uintptr_t> baseEnd; // End of Rocksmith

	// Loft Settings
	inline VersioningStruct<uintptr_t> ptr_loft;
	extern std::vector<unsigned int> ptr_loft_nearOffsets;
	extern std::vector<unsigned int> ptr_loft_farOffsets;

	// Ultrawide: Riff Repeater post-effects state substitution (Mods/UltrawideRRDim.cpp).
	inline VersioningStruct<uintptr_t> hook_loftPostEffectsUpdate;   // Relative call that updates the loft effects
	inline VersioningStruct<uintptr_t> func_loftPostEffectsUpdate;   // Target of the post-effects call

	// True Tuning
	inline VersioningStruct<uintptr_t> ptr_trueTuning;
	extern std::vector<unsigned int> ptr_trueTuningOffsets;
	inline VersioningStruct<uintptr_t> ptr_disableTrueTuning;
	inline VersioningStruct<uintptr_t> ptr_disableTrueTuning_jmpBck;
	inline VersioningStruct<uintptr_t> ptr_disableTrueTuning_forceTT;
	inline VersioningStruct<uintptr_t> ptr_disableTrueTuningGate;

	// Tuning - Textual Form
	inline VersioningStruct<uintptr_t> ptr_tuningText;

	// Tuner menu: its per-frame tick, hooked to find the open tuner and read the arrangement's tuning from it
	inline VersioningStruct<uintptr_t> ptr_tunerTickSlot;
	inline VersioningStruct<uintptr_t> func_tunerTick;
	inline VersioningStruct<uintptr_t> func_resolveGuitarClass;
	inline VersioningStruct<uintptr_t> func_playerRoute;
	inline VersioningStruct<uintptr_t> func_tuningDifferenceCheck;
	inline VersioningStruct<uintptr_t> func_currentTuningGetter;
	inline VersioningStruct<uintptr_t> func_referencePitchDifferenceCheck;
	inline VersioningStruct<uintptr_t> func_previousTuningGetter;
	inline VersioningStruct<uintptr_t> func_tunerNeeded;
	inline VersioningStruct<uintptr_t> func_tuningCompletedCheck;
	inline VersioningStruct<uintptr_t> ptr_scoreAttackTuningCompletedCall;
	extern std::vector<unsigned int> ptr_tuningTextOffsets;

	// Current Note (Midi value: https://djip.co/w/wp-content/uploads/drupal/blog/logic-midi-note-numbers.png | 0 - 96 are used in Rocksmith).
	inline VersioningStruct<uintptr_t> ptr_guitarSpeak;
	extern std::vector<unsigned int> ptr_guitarSpeakOffets;

	// Note Detection
	inline VersioningStruct<uintptr_t> ptr_noteDetectionFloor;

	// Fast Load soft lock retry
	inline VersioningStruct<uintptr_t> ptr_menuLoadUpdate;
	inline VersioningStruct<uintptr_t> ptr_menuLoadUpdateJmpBck;
	inline VersioningStruct<uintptr_t> ptr_menuMovieSetup;
	inline VersioningStruct<uintptr_t> ptr_menuMovieSetupJmpBck;
	inline VersioningStruct<uintptr_t> func_menuMovieRequest;
	inline VersioningStruct<uintptr_t> ptr_menuMovieVTable;

	// Removed do to access to Wwise calls.
	//// Mixer Volumes
	//extern uintptr_t ptr_songVolume;
	//extern std::vector<unsigned int> ptr_songVolumeOffsets;
	//extern uintptr_t ptr_mixerVolumeBase;
	//extern std::vector<unsigned int> ptr_playerOneGuitarOffsets;
	//extern std::vector<unsigned int> ptr_playerOneBassOffsets;
	//extern std::vector<unsigned int> ptr_playerTwoGuitarOffsets;
	//extern std::vector<unsigned int> ptr_playerTwoBassOffsets;
	//extern std::vector<unsigned int> ptr_micOffsets;
	//extern std::vector<unsigned int> ptr_voOffsets;
	//extern std::vector<unsigned int> ptr_sfxOffsets;

	// Force Enumeration
	inline VersioningStruct<uintptr_t> hookBackAddr_ForceEnumeration, hookBackAddr_Enumeration;
	inline VersioningStruct<uintptr_t> func_ForceEnumeration;
	inline VersioningStruct<uintptr_t> ptr_enumerateService;
	extern std::vector<unsigned int> ptr_enumerateServiceOffsets;

	// Custom Song Lists
	inline VersioningStruct<uintptr_t> hookBackAddr_FakeTitles, hookBackAddr_CustomNames, hookBackAddr_missingLocalization;
	inline VersioningStruct<uintptr_t> hookAddr_ModifyLocalized;
	inline VersioningStruct<uintptr_t> hookAddr_ModifyCleanString;
	inline VersioningStruct<uintptr_t> hookAddr_MissingLocalization;
	inline VersioningStruct<uintptr_t> func_ecxAddress;
	inline VersioningStruct<uintptr_t> func_getStringFromCSV;
	inline VersioningStruct<uintptr_t> func_localizedTextGetter;
	inline VersioningStruct<uintptr_t> func_appendString; //for reference purposes
	inline VersioningStruct<uintptr_t> patch_addedSpaces;
	inline VersioningStruct<uintptr_t> patch_addedNumbers;
	inline VersioningStruct<uintptr_t> patch_sprintfArg;
	extern const char* patch_ListSpaces;
	extern const char* patch_ListNumbers;
	extern const char* patch_SprintfArgs;

	// Non-Stop Play: extra song lists (Mods/ExtraSongLists.cpp). The service's +0x10 holds the song lists object.
	inline VersioningStruct<uintptr_t> ptr_songListService;
	inline VersioningStruct<uintptr_t> ptr_nspSongListIdsLoop, ptr_nspSongListIdsLoopTop, ptr_nspSongListIdsLoopExit;
	inline VersioningStruct<uintptr_t> ptr_nspSongListLabelsLoop, ptr_nspSongListLabelsLoopTop, ptr_nspSongListLabelsLoopExit;
	inline VersioningStruct<uintptr_t> ptr_nspPoolSongListSwitch, ptr_nspPoolDispatch, ptr_nspPoolSongList, ptr_nspPoolEmpty;

	void Initialize();

	// Current Menu
	// extern uintptr_t ptr_currentMenu;
	// extern std::vector<unsigned int> ptr_currentMenuOffsets; // Old menu check, decided it loved to not work on some builds
	inline VersioningStruct<uintptr_t> ptr_currentMenu; // https://media.discordapp.net/attachments/711633334983196756/744071651498655814/unknown.png, the game uses this one, so we may as well
	extern std::vector<unsigned int> ptr_currentMenuOffsets; // But the offsets stay the same, hurray!
	extern std::vector<unsigned int> ptr_preMainMenuOffsets;

	// Active song session
	inline VersioningStruct<uintptr_t> ptr_sessionRoot;
	inline VersioningStruct<uintptr_t> ptr_songPlayerVTable;
	inline VersioningStruct<uintptr_t> ptr_learnASongPlayerVTable;
	inline VersioningStruct<uintptr_t> ptr_scoreAttackPlayerVTable;
	inline VersioningStruct<uintptr_t> ptr_lessonPlayerVTable;
	inline VersioningStruct<uintptr_t> ptr_multiplayerSessionVTable;
	inline VersioningStruct<uintptr_t> ptr_multiplayerLearnASongVTable;
	inline VersioningStruct<uintptr_t> ptr_multiplayerHeadToHeadVTable;
	inline VersioningStruct<uintptr_t> ptr_multiplayerDuetVTable;
	inline VersioningStruct<uintptr_t> ptr_learnASongCountersVTable;
	inline VersioningStruct<uintptr_t> ptr_scoreAttackCountersVTable;
	inline VersioningStruct<uintptr_t> ptr_missedBeatComponentVTable;
	inline VersioningStruct<uintptr_t> ptr_timeStretchComponentVTable;

	// Song Speed (Riff Repeater Speed! Not Scroll Speed)
	inline VersioningStruct<uintptr_t> ptr_previewName;
	extern std::vector<unsigned int> ptr_previewNameOffsets;
	inline VersioningStruct<uintptr_t> ptr_timeStretchCalculations;
	inline VersioningStruct<uintptr_t> ptr_timeStretchCalculationsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_scoreAttackEligibilityCall;
	inline VersioningStruct<uintptr_t> ptr_scoreAttackSongEnd;
	inline VersioningStruct<uintptr_t> ptr_learnASongMasteryCall;
	inline VersioningStruct<uintptr_t> ptr_learnASongMasteryWriter;
	inline VersioningStruct<uintptr_t> ptr_learnASongMasteryResume;
	inline VersioningStruct<uintptr_t> ptr_learnASongRestartCall;
	inline VersioningStruct<uintptr_t> ptr_learnASongRestart;

	// Selected Profile Name
	inline VersioningStruct<uintptr_t> ptr_selectedProfileName;
	extern std::vector<unsigned int> ptr_selectedProfileNameOffsets;

	// Two RTC Bypass
	inline VersioningStruct<uintptr_t> ptr_twoRTCBypass;
	extern const char* ptr_twoRTCBypass_patch_call;
	extern const char* ptr_twoRTCBypass_patch_test;
	extern const char* ptr_twoRTCBypass_patch_jz;
	extern const char* ptr_twoRTCBypass_patch_mov;
	extern const char* ptr_twoRTCBypass_patch_lea;
	extern const char* ptr_twoRTCBypass_origina;
	extern const char* ptr_twoRTCBypass_original;

	// Non-stop Play Pre-Song Timer.
	// STATIC. This does not need any offsets since the address is hard-coded into the executable.
	inline VersioningStruct<uintptr_t> ptr_NonStopPlayPreSongTimer;

	// Colorblind Mode
	inline VersioningStruct<uintptr_t> ptr_colorBlindMode;
	extern std::vector<unsigned int> ptr_colorBlindModeOffsets;

	// Twitch Mods
	inline VersioningStruct<uintptr_t> ptr_wavyNotesHook;
	inline VersioningStruct<uintptr_t> ptr_wavyNotesJmpBck;

	// Wwise Logging
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_PostEventHook;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_PostEventHookJmpBck;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SetRTPCValueHook;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SetRTPCValueHookJmpBck;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SeekOnEventHook;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SeekOnEventHookJmpBck;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SetBusEffect;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_SetBusEffectJmpBck;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_CloneBusEffect;
	inline VersioningStruct<uintptr_t> ptr_Wwise_Log_CloneBusEffectJmpBck;

	// Bug Prevention
	inline VersioningStruct<uintptr_t> ptr_OculusCrashJmp;
	inline VersioningStruct<uintptr_t> ptr_StuckToneJmp;
	inline VersioningStruct<uintptr_t> ptr_PnpJmp_1;
	inline VersioningStruct<uintptr_t> ptr_PnpJmp_2;
	inline VersioningStruct<uintptr_t> ptr_Password_LimitCharacters_Clipboard;
	inline VersioningStruct<uintptr_t> ptr_Password_LimitCharacters;
	inline VersioningStruct<uintptr_t> ptr_SaveFilePlatformIdCheck;
	inline VersioningStruct<uintptr_t> ptr_AdvancedDisplayCrash;
	inline VersioningStruct<uintptr_t> ptr_AdvancedDisplayCrashJmpBck;
	inline VersioningStruct<uintptr_t> ptr_PortAudioInCrash; 
	inline VersioningStruct<uintptr_t> ptr_AdditionalAudioDevicesCrash;
	inline VersioningStruct<uintptr_t> ptr_AudioExclusivityWarningCases;
	inline VersioningStruct<uintptr_t> ptr_AudioExclusivityWarningExit;
	inline VersioningStruct<uintptr_t> ptr_ModdedPtrCrashFix;
	inline VersioningStruct<uintptr_t> ptr_ControllerAxisBounds;
	inline VersioningStruct<uintptr_t> ptr_ControllerAxisBoundsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_InvalidInputTreeRootCheck;
	inline VersioningStruct<uintptr_t> ptr_InvalidInputTreeRootJmpBck;
	inline VersioningStruct<uintptr_t> ptr_InvalidInputTreeRootEmptyJmpBck;
	inline VersioningStruct<uintptr_t> ptr_indexKeyStringTable;
	inline VersioningStruct<uintptr_t> ptr_jsonFindByPath;
	inline VersioningStruct<uintptr_t> ptr_jsonFindByPathJmpBck;
	inline VersioningStruct<uintptr_t> ptr_jsonResolveByPath;
	inline VersioningStruct<uintptr_t> ptr_jsonResolveByPathJmpBck;

	// Lyrics glyph count
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountConstructor;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountReset;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountAdd;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountPositions;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountTexCoords0;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountTexCoords1;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountIndices;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountIndexLoopStart;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphCountIndexLoop;

	// Hand shape chord repeats on song load
	inline VersioningStruct<uintptr_t> ptr_handShapeScan;
	inline VersioningStruct<uintptr_t> ptr_handShapeScanJmpBck;
	inline VersioningStruct<uintptr_t> ptr_handShapeRepeatLoop;
	inline VersioningStruct<uintptr_t> ptr_handShapeNext;

	// Splitting hand shapes at anchor starts on song load
	inline VersioningStruct<uintptr_t> ptr_splitSpanLoop;
	inline VersioningStruct<uintptr_t> ptr_splitSpanLoopJmpBck;
	inline VersioningStruct<uintptr_t> ptr_splitSpanLoopDone;

	// Per frame lyrics glyph walk
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphWalk;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphWalkJmpBck;
	inline VersioningStruct<uintptr_t> ptr_lyricsGlyphWalkDone;

	// Anchor phrase starts on song load
	inline VersioningStruct<uintptr_t> ptr_anchorPhraseStarts;
	inline VersioningStruct<uintptr_t> ptr_anchorPhraseStartsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPhraseStartsDone;

	// 10000 second limit on the anchor end search on song load
	inline VersioningStruct<uintptr_t> ptr_anchorEndSearchLimit;
	inline VersioningStruct<uintptr_t> ptr_lastPhraseEndLimit;

	// Anchor zone lookup during play
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkA;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkAJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkAEmpty;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkADone;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkB;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkBJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkBEmpty;
	inline VersioningStruct<uintptr_t> ptr_anchorZoneWalkBDone;

	// Preroll anchor lookup during play
	inline VersioningStruct<uintptr_t> ptr_prerollNoteSearch;
	inline VersioningStruct<uintptr_t> ptr_prerollNoteSearchJmpBck;
	inline VersioningStruct<uintptr_t> ptr_prerollAnchorFound;
	inline VersioningStruct<uintptr_t> ptr_prerollNextAnchor;

	// Per phrase iteration difficulty caches
	inline VersioningStruct<uintptr_t> ptr_phraseDifficultyCompute;
	inline VersioningStruct<uintptr_t> ptr_ddFillPhraseDifficulties;
	inline VersioningStruct<uintptr_t> ptr_ddGetPhraseDifficulty;
	inline VersioningStruct<uintptr_t> ptr_ddResolvePhraseDifficulty;
	inline VersioningStruct<uintptr_t> ptr_ddConstructed;
	inline VersioningStruct<uintptr_t> ptr_ddConstructedJmpBck;
	inline VersioningStruct<uintptr_t> ptr_saFillPhraseDifficulties;
	inline VersioningStruct<uintptr_t> ptr_saGetPhraseDifficulty;
	inline VersioningStruct<uintptr_t> ptr_saConstructed;
	inline VersioningStruct<uintptr_t> ptr_saConstructedJmpBck;

	// Phrase banner limit
	inline VersioningStruct<uintptr_t> ptr_phraseBannerBuild;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerBuildLimitJump;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerWriteAllPhrases;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerWritePhraseHeight;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerWritePhraseState;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerRender;
	inline VersioningStruct<uintptr_t> ptr_phraseBannerScreenWidth;

	// Anchor pass on song load
	inline VersioningStruct<uintptr_t> ptr_anchorPassPhraseScan;
	inline VersioningStruct<uintptr_t> ptr_anchorPassPhraseScanJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassPhraseScanDone;
	inline VersioningStruct<uintptr_t> ptr_anchorPassPhraseScanDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassNoteScan;
	inline VersioningStruct<uintptr_t> ptr_anchorPassNoteScanJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassNoteScanDone;
	inline VersioningStruct<uintptr_t> ptr_anchorPassNoteScanDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassLookahead;
	inline VersioningStruct<uintptr_t> ptr_anchorPassLookaheadJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassRemoveAnchor;
	inline VersioningStruct<uintptr_t> ptr_anchorPassLookaheadDone;
	inline VersioningStruct<uintptr_t> ptr_anchorPassLookaheadDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_anchorPassSkipBeforePhrase;
	inline VersioningStruct<uintptr_t> ptr_anchorPassSkipAfterPhrase;
	inline VersioningStruct<uintptr_t> ptr_anchorPassSkipAtPhraseEnd;
	inline VersioningStruct<uintptr_t> ptr_anchorPassAnchorLoopNext;
	// Chart prep pass on song load
	inline VersioningStruct<uintptr_t> ptr_chartPrepAnchors;
	inline VersioningStruct<uintptr_t> ptr_chartPrepAnchorsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepAnchorsDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepAnchorsDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteAnchors;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteAnchorsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteAnchorsDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteAnchorsDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepEmptyLoop;
	inline VersioningStruct<uintptr_t> ptr_chartPrepEmptyLoopJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepEmptyLoopDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteShapes;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteShapesJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteShapesDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteShapesDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteLinks;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteLinksJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteLinksDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepNoteLinksDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSpans;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSpansJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSpansDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSpansDoneJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSections;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSectionsJmpBck;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSectionsDone;
	inline VersioningStruct<uintptr_t> ptr_chartPrepSectionsDoneJmpBck;

	// Audio In Background
	inline VersioningStruct<uintptr_t> ptr_IsWindowInFocus;
	inline VersioningStruct<uintptr_t> ptr_WindowNotInFocusValue;
	inline VersioningStruct<uintptr_t> patch_FocusLostPauseCall;

	// Lua Hijack
		// Gamebryo Game Engine
	inline VersioningStruct<uintptr_t> ptr_luaBehaviorModule;
	inline VersioningStruct<uintptr_t> ptr_luaEngineCoreModule;
	inline VersioningStruct<uintptr_t> ptr_luaInputModule;
	inline VersioningStruct<uintptr_t> ptr_luaAnimationModule;
		// Rocksmith
	inline VersioningStruct<uintptr_t> ptr_luaMainGameModule;
	inline VersioningStruct<uintptr_t> ptr_luaDetectionModule;
	inline VersioningStruct<uintptr_t> ptr_luaGameplayModule;
	inline VersioningStruct<uintptr_t> ptr_luaGuitarModule;
	inline VersioningStruct<uintptr_t> ptr_luaGuitarcadeModule;
	inline VersioningStruct<uintptr_t> ptr_luaAudioModule;
	inline VersioningStruct<uintptr_t> ptr_luaMenuModule;
	inline VersioningStruct<uintptr_t> ptr_luaVenueModule;
		// Misc
	inline VersioningStruct<uintptr_t> ptr_luaFlashModule;
	inline VersioningStruct<uintptr_t> ptr_luaWwiseModule;

	// Adjust sample rate requirements
	inline VersioningStruct<uintptr_t> ptr_sampleRateRequirementAudioOutput;
	inline VersioningStruct<uintptr_t> ptr_sampleRateRequirementAudioOutput_JmpBck;
	inline VersioningStruct<uintptr_t> ptr_sampleRateDivZeroCrash;
	inline VersioningStruct<uintptr_t> ptr_sampleRateDivZeroCrash_JmpBck;
	inline VersioningStruct<uintptr_t> ptr_sampleRateSize;
	inline VersioningStruct<uintptr_t> ptr_sampleRateBuffer;

	// Misc Mods
	inline VersioningStruct<uintptr_t> ptr_stringColor;
	inline VersioningStruct<uintptr_t> ptr_drunkShit; //search for float 0.333333, seems like it's static
	inline VersioningStruct<uintptr_t> ptr_scrollSpeedMultiplier;
	inline VersioningStruct<uintptr_t> patch_SongPreviewWwiseEvent;
	inline VersioningStruct<uintptr_t> steamApiUri;

	inline volatile double* ref_scrollSpeedMultiplier;

	// Objects
	inline VersioningStruct<uintptr_t> ptr_rootObject;
	extern std::vector<unsigned int> ptr_rootObjectOffsets;

	// Faster dynamic density / scroll speed change
	inline VersioningStruct<uintptr_t> patch_scrollSpeedLTTarget; // Less than target
	inline VersioningStruct<uintptr_t> patch_scrollSpeedGTTarget; // Greater than target
	extern const char* patch_scrollSpeedChange;

	// Calibration meter volume sample count
	inline VersioningStruct<uintptr_t> ptr_calibrationSampleCountClamp;
	inline VersioningStruct<uintptr_t> ptr_calibrationSampleCountClampJmpBck;

	// Large profile save / load
	inline VersioningStruct<uintptr_t> ptr_profileSaveCloneSection;
	inline VersioningStruct<uintptr_t> ptr_profileSaveCloneSectionJmpBck;
	inline VersioningStruct<uintptr_t> ptr_profileSavePrintRoot;
	inline VersioningStruct<uintptr_t> ptr_profileSavePrintRootJmpBck;
	inline VersioningStruct<uintptr_t> ptr_profileSaveCompressBoundCall;
	inline VersioningStruct<uintptr_t> ptr_profileSaveCompress2Call;
	inline VersioningStruct<uintptr_t> func_profileJsonWriter;
	inline VersioningStruct<uintptr_t> func_zlibDeflateInit;
	inline VersioningStruct<uintptr_t> func_zlibDeflate;
	inline VersioningStruct<uintptr_t> func_zlibDeflateEnd;
	inline VersioningStruct<uintptr_t> ptr_profileLoadClearDocument;
	inline VersioningStruct<uintptr_t> ptr_profileLoadClearDocumentJmpBck;
	inline VersioningStruct<uintptr_t> func_engineStringDestroy;
	inline VersioningStruct<uintptr_t> ptr_profileLoadTick;
	inline VersioningStruct<uintptr_t> ptr_profileLoadTickJmpBck;
	inline VersioningStruct<uintptr_t> ptr_profileAdapter;
	inline VersioningStruct<uintptr_t> ptr_gameServices;
	inline VersioningStruct<uintptr_t> ptr_profileParseCall;
	inline VersioningStruct<uintptr_t> ptr_profileSaveCall;
	inline VersioningStruct<uintptr_t> func_jsonNumberHash;
	inline VersioningStruct<uintptr_t> func_jsonNumberTableRehash;
	inline VersioningStruct<uintptr_t> ptr_jsonNumberTable;
	inline VersioningStruct<uintptr_t> ptr_jsonNumberTableLock;
	inline VersioningStruct<uintptr_t> func_getAllocatorOwner;
	inline VersioningStruct<uintptr_t> func_playnextTrim;
	inline VersioningStruct<uintptr_t> func_profileSongs;

	// Non-Exclusive Fullscreen: the renderer and the offset of its display flags (0x80 non-exclusive, 0x04 exclusive).
	inline VersioningStruct<uintptr_t> ptr_renderer;
	inline constexpr unsigned int rendererDisplayFlagsOffset = 0x910;
	// The renderer's IDirect3DDevice9*, and the instruction that passes its address to CreateDevice.
	inline VersioningStruct<uintptr_t> ptr_rendererDeviceSite;
	inline constexpr unsigned int rendererDeviceOffset = 0x15C;

	// MonoToStereoChannel: the audio input's stereo-to-mono conversions, and the loaded Rocksmith.ini settings.
	inline VersioningStruct<uintptr_t> func_stereoToMono8;
	inline VersioningStruct<uintptr_t> func_stereoToMono16;
	inline VersioningStruct<uintptr_t> func_stereoToMono32;
	inline VersioningStruct<uintptr_t> func_stereoToMonoFloat;
	inline VersioningStruct<uintptr_t> ptr_iniSettings;
	inline constexpr unsigned int iniSettingsMonoToStereoChannelOffset = 0x10;

	inline VersioningStruct<uintptr_t> enumAnchorAppsRead;
	inline VersioningStruct<uintptr_t> enumAnchorContentRead;
	inline VersioningStruct<uintptr_t> enumBannerStringDestroy;
	inline VersioningStruct<uintptr_t> enumDeep49E105;
	inline VersioningStruct<uintptr_t> enumDeep8DC12D;
	inline VersioningStruct<uintptr_t> enumInner49DAB2;
	inline VersioningStruct<uintptr_t> enumLlidSearchCall;
	inline VersioningStruct<uintptr_t> enumMapperHash;
	inline VersioningStruct<uintptr_t> enumMapperHashCall0;
	inline VersioningStruct<uintptr_t> enumMapperHashCall1;
	inline VersioningStruct<uintptr_t> enumMenuReady;
	inline VersioningStruct<uintptr_t> enumNameSplitPush;
	inline VersioningStruct<uintptr_t> enumStageDuplicateCreate;
	inline VersioningStruct<uintptr_t> enumStageDuplicateHit;
	inline VersioningStruct<uintptr_t> enumStageDuplicateStart;
	inline VersioningStruct<uintptr_t> enumStageInsert;
	inline VersioningStruct<uintptr_t> enumStageInsertNonDlc;
	inline VersioningStruct<uintptr_t> enumStageIntern;
	inline VersioningStruct<uintptr_t> enumStageInternCall;
	inline VersioningStruct<uintptr_t> enumStageInternLock;
	inline VersioningStruct<uintptr_t> enumStagePackages;
	inline VersioningStruct<uintptr_t> enumStageReleaseEnd;
	inline VersioningStruct<uintptr_t> enumStageReleaseStart;
	inline VersioningStruct<uintptr_t> enumStageRemove;
	inline VersioningStruct<uintptr_t> enumStageTeardown;
	inline VersioningStruct<uintptr_t> func_dlcPackageInstall;
	inline VersioningStruct<uintptr_t> func_dlcScanInstallNext;
	inline VersioningStruct<uintptr_t> func_dlcScanQueueRemoveLast;
	inline VersioningStruct<uintptr_t> func_dlcServiceLoadTick;
	inline VersioningStruct<uintptr_t> func_dlcServiceTick;
	inline VersioningStruct<uintptr_t> func_enumDiagStub;
	inline VersioningStruct<uintptr_t> func_enumInflate;
	inline VersioningStruct<uintptr_t> func_enumInternRelease;
	inline VersioningStruct<uintptr_t> func_enumLlid;
	inline VersioningStruct<uintptr_t> func_enumNameHash;
	inline VersioningStruct<uintptr_t> func_enumNameSplitShim;
	inline VersioningStruct<uintptr_t> func_enumOpen;
	inline VersioningStruct<uintptr_t> func_enumReadEntry;
	inline VersioningStruct<uintptr_t> func_enumReadIndex;
	inline VersioningStruct<uintptr_t> func_fileExistsCheck;
	inline VersioningStruct<uintptr_t> func_mapperHashChar;
	inline VersioningStruct<uintptr_t> func_mapperHashLength;
	inline VersioningStruct<uintptr_t> func_mapperHashMemset;
	inline VersioningStruct<uintptr_t> func_packageShaderScan;
	inline VersioningStruct<uintptr_t> func_psarcDestructor;
	inline VersioningStruct<uintptr_t> func_psarcExists;
	inline VersioningStruct<uintptr_t> func_psarcLocate;
	inline VersioningStruct<uintptr_t> func_psarcNormalise;
	inline VersioningStruct<uintptr_t> func_psarcTocFind;
	inline VersioningStruct<uintptr_t> func_registerPackage;
	inline VersioningStruct<uintptr_t> func_securityCheckCookie;
	inline VersioningStruct<uintptr_t> func_showBanner;
	inline VersioningStruct<uintptr_t> ptr_assetLoaderStepCall;
	inline VersioningStruct<uintptr_t> func_assetLoaderStep;
	inline VersioningStruct<uintptr_t> func_vfsBackendOpen;
	inline VersioningStruct<uintptr_t> func_vfsCopyContainer;
	inline VersioningStruct<uintptr_t> func_vfsSort;
	inline VersioningStruct<uintptr_t> func_vfsSortPredicate;
	inline VersioningStruct<uintptr_t> ptr_dlcBannerCall;
	inline VersioningStruct<uintptr_t> ptr_dlcInstallRegisterCall;
	inline VersioningStruct<uintptr_t> ptr_dlcOwnershipService;
	inline VersioningStruct<uintptr_t> ptr_dlcServiceTickSlot;
	inline VersioningStruct<uintptr_t> ptr_enumNameHashCall;
	inline VersioningStruct<uintptr_t> ptr_enumOpenCall;
	inline VersioningStruct<uintptr_t> ptr_enumReadIndexCall;
	inline VersioningStruct<uintptr_t> ptr_mapperHashStrides;
	inline VersioningStruct<uintptr_t> ptr_packageList;
	inline VersioningStruct<uintptr_t> ptr_packageLoadQueue;
	inline VersioningStruct<uintptr_t> ptr_packageShaderScanCall;
	inline VersioningStruct<uintptr_t> ptr_psarcVtable;
	inline VersioningStruct<uintptr_t> ptr_securityCookie;

	// Wwise's PortAudio output callback: copies the next rendered slot of Wwise's output ring into the device buffer.
	inline VersioningStruct<uintptr_t> func_wwiseOutputCallback;

	// Song release dates: package mount, song entry builder, Score Attack entry, game string formatter.
	inline VersioningStruct<uintptr_t> hookAddr_SongDatesMount, hookAddr_SongDatesBuilder, hookAddr_SongDatesScoreAttack;
	inline VersioningStruct<uintptr_t> hookBackAddr_SongDatesMount, hookBackAddr_SongDatesBuilder, hookBackAddr_SongDatesScoreAttack;
	inline VersioningStruct<uintptr_t> func_SongDatesFormat;
};
