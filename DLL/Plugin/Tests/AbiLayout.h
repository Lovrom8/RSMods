/* Pins the layout of every v1 struct. A plugin built against these headers relies on each offset, so a change here
 * is a break even when everything still compiles. Valid C and C++, so the host can include it as well.
 *
 * The offsets are Win32's, the only ABI a plugin is built for, and are checked only by a 32-bit compile. Other
 * builds still check what every ABI shares: each struct starts with its size, each table with its header. */
#ifndef RSMODS_ABI_LAYOUT_H
#define RSMODS_ABI_LAYOUT_H

#include "../include/RSModsPlugin.h"
#include "../include/RSModsMods.h"
#include "../include/RSModsSettings.h"
#include "../include/RSModsCommands.h"
#include "../include/RSModsHud.h"
#include "../include/RSModsAudio.h"
#include "../include/RSModsImGui.h"
#include "../include/RSModsGame.h"
#include "../include/RSModsDetection.h"
#include "../include/RSModsPatch.h"
#include "../include/RSModsHooks.h"
#include "../include/RSModsPlayback.h"
#include "../include/RSModsNotes.h"
#include "../include/RSModsObjects.h"
#include "../include/RSModsScreen.h"
#include "../include/RSModsMemory.h"
#include "../include/RSModsFeatures.h"
#include "../include/RSModsChart.h"
#include "../include/RSModsShared.h"
#include "../include/RSModsDraw.h"
#include "../include/RSModsDevices.h"

#ifdef __cplusplus
#define RS_LAYOUT(cond) static_assert(cond, #cond)
#else
#define RS_LAYOUT(cond) _Static_assert(cond, #cond)
#endif

RS_LAYOUT(offsetof(RSHost, structSize) == 0);
RS_LAYOUT(offsetof(RSModDesc, structSize) == 0);
RS_LAYOUT(offsetof(RSKeyEvent, structSize) == 0);
RS_LAYOUT(offsetof(RSKeyBinding, structSize) == 0);
RS_LAYOUT(offsetof(RSHudText, structSize) == 0);
RS_LAYOUT(offsetof(RSCaptureFormat, structSize) == 0);
RS_LAYOUT(offsetof(RSInputProcessor, structSize) == 0);
RS_LAYOUT(offsetof(RSMenuDesc, structSize) == 0);

RS_LAYOUT(offsetof(RSModsV1, hdr) == 0);
RS_LAYOUT(offsetof(RSSettingsV1, hdr) == 0);
RS_LAYOUT(offsetof(RSCommandsV1, hdr) == 0);
RS_LAYOUT(offsetof(RSHudV1, hdr) == 0);
RS_LAYOUT(offsetof(RSAudioV1, hdr) == 0);
RS_LAYOUT(offsetof(RSImGuiV1, hdr) == 0);
RS_LAYOUT(offsetof(RSGameState, structSize) == 0);
RS_LAYOUT(offsetof(RSSongInfo, structSize) == 0);
RS_LAYOUT(offsetof(RSGameV1, hdr) == 0);
RS_LAYOUT(offsetof(RSDetectionV1, hdr) == 0);
RS_LAYOUT(offsetof(RSPatchGroup, structSize) == 0);
RS_LAYOUT(offsetof(RSPatchV1, hdr) == 0);
RS_LAYOUT(offsetof(RSHookRegisters, structSize) == 0);
RS_LAYOUT(offsetof(RSHookGroup, structSize) == 0);
RS_LAYOUT(offsetof(RSHooksV1, hdr) == 0);
RS_LAYOUT(offsetof(RSPlaybackBlock, structSize) == 0);
RS_LAYOUT(offsetof(RSPlaybackProcessor, structSize) == 0);
RS_LAYOUT(offsetof(RSPlaybackV1, hdr) == 0);
RS_LAYOUT(offsetof(RSNoteJudged, structSize) == 0);
RS_LAYOUT(offsetof(RSNotesV1, hdr) == 0);
RS_LAYOUT(offsetof(RSObject, structSize) == 0);
RS_LAYOUT(offsetof(RSObjectsV1, hdr) == 0);
RS_LAYOUT(offsetof(RSScreenFade, structSize) == 0);
RS_LAYOUT(offsetof(RSScreenV1, hdr) == 0);
RS_LAYOUT(offsetof(RSMemoryV1, hdr) == 0);
RS_LAYOUT(offsetof(RSFeaturesV1, hdr) == 0);
RS_LAYOUT(offsetof(RSChartV1, hdr) == 0);
RS_LAYOUT(offsetof(RSSharedV1, hdr) == 0);
RS_LAYOUT(offsetof(RSDrawV1, hdr) == 0);
RS_LAYOUT(offsetof(RSDevicesV1, hdr) == 0);
RS_LAYOUT(offsetof(RSDrawCall, structSize) == 0);
RS_LAYOUT(offsetof(RSDrawContext, structSize) == 0);
RS_LAYOUT(offsetof(RSChartInfo, structSize) == 0);
RS_LAYOUT(offsetof(RSChartBeat, structSize) == 0);
RS_LAYOUT(offsetof(RSChartSection, structSize) == 0);
RS_LAYOUT(offsetof(RSChartPhrase, structSize) == 0);
RS_LAYOUT(offsetof(RSChartNote, structSize) == 0);
RS_LAYOUT(offsetof(RSChartChord, structSize) == 0);

/* Enums travel as 32-bit values; a compiler that packs them (-fshort-enums) would break every struct below. */
RS_LAYOUT(sizeof(RSResult) == 4);
RS_LAYOUT(sizeof(RSAudioResult) == 4);
RS_LAYOUT(sizeof(RSGamePhase) == 4);
RS_LAYOUT(sizeof(RSLogLevel) == 4);
RS_LAYOUT(sizeof(RSKeyEdge) == 4);
RS_LAYOUT(sizeof(RSAvailability) == 4);
RS_LAYOUT(sizeof(RSHudAnchor) == 4);
RS_LAYOUT(sizeof(RSGameBuild) == 4);
RS_LAYOUT(sizeof(RSGameMode) == 4);
RS_LAYOUT(sizeof(RSPath) == 4);
RS_LAYOUT(sizeof(RSHookNext) == 4);

#if UINTPTR_MAX == 0xFFFFFFFFu

RS_LAYOUT(sizeof(RSStr) == 8);
RS_LAYOUT(offsetof(RSStr, len) == 4);

RS_LAYOUT(sizeof(RSInterfaceHeader) == 8);
RS_LAYOUT(offsetof(RSInterfaceHeader, version) == 4);

RS_LAYOUT(sizeof(RSHost) == 24);
RS_LAYOUT(offsetof(RSHost, hostVersion) == 4);
RS_LAYOUT(offsetof(RSHost, getInterface) == 12);
RS_LAYOUT(offsetof(RSHost, queryInterface) == 16);
RS_LAYOUT(offsetof(RSHost, getInterfaceSized) == 20);

RS_LAYOUT(sizeof(RSModDesc) == 80);
RS_LAYOUT(offsetof(RSModDesc, id) == 4);
RS_LAYOUT(offsetof(RSModDesc, priority) == 12);
RS_LAYOUT(offsetof(RSModDesc, claims) == 16);
RS_LAYOUT(offsetof(RSModDesc, claimCount) == 20);
RS_LAYOUT(offsetof(RSModDesc, settingsJson) == 24);
RS_LAYOUT(offsetof(RSModDesc, isEnabled) == 32);
RS_LAYOUT(offsetof(RSModDesc, onInitialize) == 36);
RS_LAYOUT(offsetof(RSModDesc, onShutdown) == 40);
RS_LAYOUT(offsetof(RSModDesc, onSettingsChanged) == 44);
RS_LAYOUT(offsetof(RSModDesc, onEnabled) == 48);
RS_LAYOUT(offsetof(RSModDesc, onDisabled) == 52);
RS_LAYOUT(offsetof(RSModDesc, onTick) == 56);
RS_LAYOUT(offsetof(RSModDesc, onMenuTick) == 60);
RS_LAYOUT(offsetof(RSModDesc, onSongEnter) == 64);
RS_LAYOUT(offsetof(RSModDesc, onSongTick) == 68);
RS_LAYOUT(offsetof(RSModDesc, onSongExit) == 72);
RS_LAYOUT(offsetof(RSModDesc, onMainMenu) == 76);

RS_LAYOUT(sizeof(RSModsV1) == 32);
RS_LAYOUT(offsetof(RSModsV1, registerMod) == 8);
RS_LAYOUT(offsetof(RSModsV1, log) == 12);
RS_LAYOUT(offsetof(RSModsV1, phase) == 16);
RS_LAYOUT(offsetof(RSModsV1, requestFastTick) == 20);
RS_LAYOUT(offsetof(RSModsV1, folder) == 24);
RS_LAYOUT(offsetof(RSModsV1, logAt) == 28);

RS_LAYOUT(sizeof(RSSettingsV1) == 24);
RS_LAYOUT(offsetof(RSSettingsV1, isOn) == 8);
RS_LAYOUT(offsetof(RSSettingsV1, getInt) == 12);
RS_LAYOUT(offsetof(RSSettingsV1, getString) == 16);
RS_LAYOUT(offsetof(RSSettingsV1, save) == 20);

RS_LAYOUT(sizeof(RSKeyEvent) == 16);
RS_LAYOUT(offsetof(RSKeyEvent, virtualKey) == 4);
RS_LAYOUT(offsetof(RSKeyEvent, edge) == 8);
RS_LAYOUT(offsetof(RSKeyEvent, control) == 12);
RS_LAYOUT(offsetof(RSKeyEvent, shift) == 13);
RS_LAYOUT(offsetof(RSKeyEvent, alt) == 14);
RS_LAYOUT(offsetof(RSKeyEvent, repeat) == 15);

RS_LAYOUT(sizeof(RSKeyBinding) == 52);
RS_LAYOUT(offsetof(RSKeyBinding, keySetting) == 4);
RS_LAYOUT(offsetof(RSKeyBinding, name) == 12);
RS_LAYOUT(offsetof(RSKeyBinding, virtualKey) == 20);
RS_LAYOUT(offsetof(RSKeyBinding, edge) == 24);
RS_LAYOUT(offsetof(RSKeyBinding, availability) == 28);
RS_LAYOUT(offsetof(RSKeyBinding, action) == 32);
RS_LAYOUT(offsetof(RSKeyBinding, predicate) == 36);
RS_LAYOUT(offsetof(RSKeyBinding, user) == 40);
RS_LAYOUT(offsetof(RSKeyBinding, logMessage) == 44);

RS_LAYOUT(sizeof(RSCommandsV1) == 16);
RS_LAYOUT(offsetof(RSCommandsV1, bindSetting) == 8);
RS_LAYOUT(offsetof(RSCommandsV1, bindKey) == 12);

RS_LAYOUT(sizeof(RSHudText) == 32);
RS_LAYOUT(offsetof(RSHudText, anchor) == 4);
RS_LAYOUT(offsetof(RSHudText, order) == 8);
RS_LAYOUT(offsetof(RSHudText, visible) == 12);
RS_LAYOUT(offsetof(RSHudText, text) == 16);
RS_LAYOUT(offsetof(RSHudText, colorArgb) == 24);
RS_LAYOUT(offsetof(RSHudText, fontHeight) == 28);

RS_LAYOUT(sizeof(RSHudV1) == 12);
RS_LAYOUT(offsetof(RSHudV1, set) == 8);

RS_LAYOUT(sizeof(RSCaptureFormat) == 16);
RS_LAYOUT(offsetof(RSCaptureFormat, sampleRate) == 4);
RS_LAYOUT(offsetof(RSCaptureFormat, channelCount) == 8);
RS_LAYOUT(offsetof(RSCaptureFormat, maxFrames) == 12);

RS_LAYOUT(sizeof(RSInputProcessor) == 16);
RS_LAYOUT(offsetof(RSInputProcessor, prepare) == 4);
RS_LAYOUT(offsetof(RSInputProcessor, process) == 8);
RS_LAYOUT(offsetof(RSInputProcessor, latencyFrames) == 12);

RS_LAYOUT(sizeof(RSAudioV1) == 28);
RS_LAYOUT(offsetof(RSAudioV1, addProcessor) == 8);
RS_LAYOUT(offsetof(RSAudioV1, tapLive) == 12);
RS_LAYOUT(offsetof(RSAudioV1, prepareTap) == 16);
RS_LAYOUT(offsetof(RSAudioV1, processTap) == 20);
RS_LAYOUT(offsetof(RSAudioV1, releaseTap) == 24);

RS_LAYOUT(sizeof(RSMenuDesc) == 40);
RS_LAYOUT(offsetof(RSMenuDesc, id) == 4);
RS_LAYOUT(offsetof(RSMenuDesc, title) == 12);
RS_LAYOUT(offsetof(RSMenuDesc, order) == 20);
RS_LAYOUT(offsetof(RSMenuDesc, draw) == 24);
RS_LAYOUT(offsetof(RSMenuDesc, user) == 28);
RS_LAYOUT(offsetof(RSMenuDesc, availability) == 32);
RS_LAYOUT(offsetof(RSMenuDesc, flags) == 36);

RS_LAYOUT(sizeof(RSImGuiV1) == 52);
RS_LAYOUT(offsetof(RSImGuiV1, imguiVersionNum) == 8);
RS_LAYOUT(offsetof(RSImGuiV1, context) == 12);
RS_LAYOUT(offsetof(RSImGuiV1, allocators) == 16);
RS_LAYOUT(offsetof(RSImGuiV1, registerMenu) == 20);
RS_LAYOUT(offsetof(RSImGuiV1, registerOverlay) == 24);
RS_LAYOUT(offsetof(RSImGuiV1, registerFonts) == 28);
RS_LAYOUT(offsetof(RSImGuiV1, claimInput) == 32);
RS_LAYOUT(offsetof(RSImGuiV1, device) == 36);
RS_LAYOUT(offsetof(RSImGuiV1, contextSize) == 40);
RS_LAYOUT(offsetof(RSImGuiV1, drawVertSize) == 44);
RS_LAYOUT(offsetof(RSImGuiV1, drawIdxSize) == 48);

RS_LAYOUT(sizeof(RSGameState) == 24);
RS_LAYOUT(offsetof(RSGameState, mode) == 4);
RS_LAYOUT(offsetof(RSGameState, paused) == 8);
RS_LAYOUT(offsetof(RSGameState, multiplayer) == 12);
RS_LAYOUT(offsetof(RSGameState, songKey) == 16);

RS_LAYOUT(sizeof(RSSongInfo) == 28);
RS_LAYOUT(offsetof(RSSongInfo, songKey) == 4);
RS_LAYOUT(offsetof(RSSongInfo, path) == 12);
RS_LAYOUT(offsetof(RSSongInfo, tuning) == 16);
RS_LAYOUT(offsetof(RSSongInfo, referenceHz) == 24);

RS_LAYOUT(sizeof(RSGameV1) == 20);
RS_LAYOUT(offsetof(RSGameV1, state) == 8);
RS_LAYOUT(offsetof(RSGameV1, song) == 12);
RS_LAYOUT(offsetof(RSGameV1, build) == 16);

RS_LAYOUT(sizeof(RSHeardNote) == 16);
RS_LAYOUT(offsetof(RSHeardNote, note) == 4);
RS_LAYOUT(offsetof(RSHeardNote, pick) == 8);
RS_LAYOUT(offsetof(RSHeardNote, pickedAgo) == 12);

RS_LAYOUT(sizeof(RSDetectionV1) == 24);
RS_LAYOUT(offsetof(RSDetectionV1, setShift) == 8);
RS_LAYOUT(offsetof(RSDetectionV1, authoredHz) == 12);
RS_LAYOUT(offsetof(RSDetectionV1, heard) == 16);
RS_LAYOUT(offsetof(RSDetectionV1, chordPlayed) == 20);

RS_LAYOUT(sizeof(RSPatchSite) == 20);
RS_LAYOUT(offsetof(RSPatchSite, address) == 0);
RS_LAYOUT(offsetof(RSPatchSite, expected) == 4);
RS_LAYOUT(offsetof(RSPatchSite, replacement) == 12);
RS_LAYOUT(offsetof(RSPatchSite, replacementSize) == 16);

RS_LAYOUT(sizeof(RSPatchGroup) == 28);
RS_LAYOUT(offsetof(RSPatchGroup, name) == 4);
RS_LAYOUT(offsetof(RSPatchGroup, september2022) == 12);
RS_LAYOUT(offsetof(RSPatchGroup, september2022Count) == 16);
RS_LAYOUT(offsetof(RSPatchGroup, learnAndPlayDec2024) == 20);
RS_LAYOUT(offsetof(RSPatchGroup, learnAndPlayDec2024Count) == 24);

RS_LAYOUT(sizeof(RSPatchV1) == 16);
RS_LAYOUT(offsetof(RSPatchV1, apply) == 8);
RS_LAYOUT(offsetof(RSPatchV1, revert) == 12);

RS_LAYOUT(sizeof(RSHookRegisters) == 48);
RS_LAYOUT(offsetof(RSHookRegisters, eax) == 4);
RS_LAYOUT(offsetof(RSHookRegisters, ecx) == 8);
RS_LAYOUT(offsetof(RSHookRegisters, edx) == 12);
RS_LAYOUT(offsetof(RSHookRegisters, ebx) == 16);
RS_LAYOUT(offsetof(RSHookRegisters, ebp) == 20);
RS_LAYOUT(offsetof(RSHookRegisters, esi) == 24);
RS_LAYOUT(offsetof(RSHookRegisters, edi) == 28);
RS_LAYOUT(offsetof(RSHookRegisters, eflags) == 32);
RS_LAYOUT(offsetof(RSHookRegisters, esp) == 36);
RS_LAYOUT(offsetof(RSHookRegisters, exit) == 40);
RS_LAYOUT(offsetof(RSHookRegisters, original) == 44);

RS_LAYOUT(sizeof(RSHookSite) == 32);
RS_LAYOUT(offsetof(RSHookSite, address) == 0);
RS_LAYOUT(offsetof(RSHookSite, expected) == 4);
RS_LAYOUT(offsetof(RSHookSite, callback) == 12);
RS_LAYOUT(offsetof(RSHookSite, user) == 16);
RS_LAYOUT(offsetof(RSHookSite, argumentBytes) == 20);
RS_LAYOUT(offsetof(RSHookSite, exits) == 24);
RS_LAYOUT(offsetof(RSHookSite, exitCount) == 28);

RS_LAYOUT(sizeof(RSHookGroup) == 28);
RS_LAYOUT(offsetof(RSHookGroup, name) == 4);
RS_LAYOUT(offsetof(RSHookGroup, september2022) == 12);
RS_LAYOUT(offsetof(RSHookGroup, september2022Count) == 16);
RS_LAYOUT(offsetof(RSHookGroup, learnAndPlayDec2024) == 20);
RS_LAYOUT(offsetof(RSHookGroup, learnAndPlayDec2024Count) == 24);

RS_LAYOUT(sizeof(RSHooksV1) == 16);
RS_LAYOUT(offsetof(RSHooksV1, place) == 8);
RS_LAYOUT(offsetof(RSHooksV1, remove) == 12);

RS_LAYOUT(sizeof(RSPlaybackBlock) == 36);
RS_LAYOUT(offsetof(RSPlaybackBlock, sampleRate) == 4);
RS_LAYOUT(offsetof(RSPlaybackBlock, channelCount) == 8);
RS_LAYOUT(offsetof(RSPlaybackBlock, frames) == 12);
RS_LAYOUT(offsetof(RSPlaybackBlock, stream) == 16);
RS_LAYOUT(offsetof(RSPlaybackBlock, position) == 20);
RS_LAYOUT(offsetof(RSPlaybackBlock, length) == 24);
RS_LAYOUT(offsetof(RSPlaybackBlock, channelMask) == 28);
RS_LAYOUT(offsetof(RSPlaybackBlock, active) == 32);

RS_LAYOUT(sizeof(RSPlaybackProcessor) == 16);
RS_LAYOUT(offsetof(RSPlaybackProcessor, music) == 4);
RS_LAYOUT(offsetof(RSPlaybackProcessor, mix) == 8);
RS_LAYOUT(offsetof(RSPlaybackProcessor, fadeOutMs) == 12);

RS_LAYOUT(sizeof(RSPlaybackV1) == 28);
RS_LAYOUT(offsetof(RSPlaybackV1, addProcessor) == 8);
RS_LAYOUT(offsetof(RSPlaybackV1, pauseSong) == 12);
RS_LAYOUT(offsetof(RSPlaybackV1, restartSong) == 16);
RS_LAYOUT(offsetof(RSPlaybackV1, songTime) == 20);
RS_LAYOUT(offsetof(RSPlaybackV1, seekSong) == 24);

RS_LAYOUT(sizeof(RSNoteJudged) == 36);
RS_LAYOUT(offsetof(RSNoteJudged, player) == 4);
RS_LAYOUT(offsetof(RSNoteJudged, hit) == 8);
RS_LAYOUT(offsetof(RSNoteJudged, counted) == 12);
RS_LAYOUT(offsetof(RSNoteJudged, noteTime) == 16);
RS_LAYOUT(offsetof(RSNoteJudged, hitTime) == 20);
RS_LAYOUT(offsetof(RSNoteJudged, string) == 24);
RS_LAYOUT(offsetof(RSNoteJudged, fret) == 28);
RS_LAYOUT(offsetof(RSNoteJudged, chord) == 32);

RS_LAYOUT(sizeof(RSNotesV1) == 12);
RS_LAYOUT(offsetof(RSNotesV1, addListener) == 8);

RS_LAYOUT(sizeof(RSObject) == 140);
RS_LAYOUT(offsetof(RSObject, has) == 4);
RS_LAYOUT(offsetof(RSObject, kind) == 8);
RS_LAYOUT(offsetof(RSObject, size) == 72);
RS_LAYOUT(offsetof(RSObject, position) == 76);
RS_LAYOUT(offsetof(RSObject, color) == 88);
RS_LAYOUT(offsetof(RSObject, ambientColor) == 100);
RS_LAYOUT(offsetof(RSObject, rotation) == 112);
RS_LAYOUT(offsetof(RSObject, surfaceColor) == 124);
RS_LAYOUT(offsetof(RSObject, fieldOfView) == 136);

RS_LAYOUT(sizeof(RSObjectsV1) == 20);
RS_LAYOUT(offsetof(RSObjectsV1, change) == 8);
RS_LAYOUT(offsetof(RSObjectsV1, restore) == 12);
RS_LAYOUT(offsetof(RSObjectsV1, list) == 16);

RS_LAYOUT(sizeof(RSScreenFade) == 32);
RS_LAYOUT(offsetof(RSScreenFade, effect) == 4);
RS_LAYOUT(offsetof(RSScreenFade, amount) == 8);
RS_LAYOUT(offsetof(RSScreenFade, in) == 20);
RS_LAYOUT(offsetof(RSScreenFade, hold) == 24);
RS_LAYOUT(offsetof(RSScreenFade, out) == 28);

RS_LAYOUT(sizeof(RSScreenV1) == 12);
RS_LAYOUT(offsetof(RSScreenV1, fade) == 8);

RS_LAYOUT(sizeof(RSMemoryV1) == 20);
RS_LAYOUT(offsetof(RSMemoryV1, locate) == 8);
RS_LAYOUT(offsetof(RSMemoryV1, read) == 12);
RS_LAYOUT(offsetof(RSMemoryV1, follow) == 16);

RS_LAYOUT(sizeof(RSFeaturesV1) == 16);
RS_LAYOUT(offsetof(RSFeaturesV1, hold) == 8);
RS_LAYOUT(offsetof(RSFeaturesV1, release) == 12);

RS_LAYOUT(sizeof(RSSharedV1) == 16);
RS_LAYOUT(offsetof(RSSharedV1, publish) == 8);
RS_LAYOUT(offsetof(RSSharedV1, read) == 12);

RS_LAYOUT(sizeof(RSDrawCall) == 48);
RS_LAYOUT(offsetof(RSDrawCall, primitiveType) == 4);
RS_LAYOUT(offsetof(RSDrawCall, primitiveCount) == 8);
RS_LAYOUT(offsetof(RSDrawCall, baseVertexIndex) == 12);
RS_LAYOUT(offsetof(RSDrawCall, minVertexIndex) == 16);
RS_LAYOUT(offsetof(RSDrawCall, vertexCount) == 20);
RS_LAYOUT(offsetof(RSDrawCall, startIndex) == 24);
RS_LAYOUT(offsetof(RSDrawCall, startVertex) == 28);
RS_LAYOUT(offsetof(RSDrawCall, vertexData) == 32);
RS_LAYOUT(offsetof(RSDrawCall, vertexStride) == 36);
RS_LAYOUT(offsetof(RSDrawCall, indexData) == 40);
RS_LAYOUT(offsetof(RSDrawCall, indexFormat) == 44);

RS_LAYOUT(sizeof(RSDrawContext) == 28);
RS_LAYOUT(offsetof(RSDrawContext, path) == 4);
RS_LAYOUT(offsetof(RSDrawContext, caller) == 8);
RS_LAYOUT(offsetof(RSDrawContext, inSong) == 12);
RS_LAYOUT(offsetof(RSDrawContext, stream0) == 16);
RS_LAYOUT(offsetof(RSDrawContext, stream0Offset) == 20);
RS_LAYOUT(offsetof(RSDrawContext, stream0Stride) == 24);

RS_LAYOUT(sizeof(RSDrawV1) == 16);
RS_LAYOUT(offsetof(RSDrawV1, intercept) == 8);
RS_LAYOUT(offsetof(RSDrawV1, draw) == 12);

RS_LAYOUT(sizeof(RSDevicesV1) == 12);
RS_LAYOUT(offsetof(RSDevicesV1, replace) == 8);

RS_LAYOUT(sizeof(RSChartInfo) == 16);
RS_LAYOUT(offsetof(RSChartInfo, number) == 4);
RS_LAYOUT(offsetof(RSChartInfo, length) == 8);
RS_LAYOUT(offsetof(RSChartInfo, shownNumber) == 12);

RS_LAYOUT(sizeof(RSChartBeat) == 16);
RS_LAYOUT(offsetof(RSChartBeat, time) == 4);
RS_LAYOUT(offsetof(RSChartBeat, measure) == 8);
RS_LAYOUT(offsetof(RSChartBeat, beat) == 12);

RS_LAYOUT(sizeof(RSChartSection) == 52);
RS_LAYOUT(offsetof(RSChartSection, name) == 4);
RS_LAYOUT(offsetof(RSChartSection, number) == 40);
RS_LAYOUT(offsetof(RSChartSection, start) == 44);
RS_LAYOUT(offsetof(RSChartSection, end) == 48);

RS_LAYOUT(sizeof(RSChartPhrase) == 56);
RS_LAYOUT(offsetof(RSChartPhrase, name) == 4);
RS_LAYOUT(offsetof(RSChartPhrase, phrase) == 40);
RS_LAYOUT(offsetof(RSChartPhrase, start) == 44);
RS_LAYOUT(offsetof(RSChartPhrase, end) == 48);
RS_LAYOUT(offsetof(RSChartPhrase, maxDifficulty) == 52);

RS_LAYOUT(sizeof(RSChartNote) == 36);
RS_LAYOUT(offsetof(RSChartNote, time) == 4);
RS_LAYOUT(offsetof(RSChartNote, sustain) == 8);
RS_LAYOUT(offsetof(RSChartNote, string) == 12);
RS_LAYOUT(offsetof(RSChartNote, fret) == 16);
RS_LAYOUT(offsetof(RSChartNote, chord) == 20);
RS_LAYOUT(offsetof(RSChartNote, phrase) == 24);
RS_LAYOUT(offsetof(RSChartNote, techniques) == 28);
RS_LAYOUT(offsetof(RSChartNote, counted) == 32);

RS_LAYOUT(sizeof(RSChartChord) == 64);
RS_LAYOUT(offsetof(RSChartChord, name) == 4);
RS_LAYOUT(offsetof(RSChartChord, frets) == 40);

RS_LAYOUT(sizeof(RSChartV1) == 40);
RS_LAYOUT(offsetof(RSChartV1, info) == 8);
RS_LAYOUT(offsetof(RSChartV1, beats) == 12);
RS_LAYOUT(offsetof(RSChartV1, sections) == 16);
RS_LAYOUT(offsetof(RSChartV1, phrases) == 20);
RS_LAYOUT(offsetof(RSChartV1, notes) == 24);
RS_LAYOUT(offsetof(RSChartV1, chords) == 28);
RS_LAYOUT(offsetof(RSChartV1, levels) == 32);
RS_LAYOUT(offsetof(RSChartV1, shownNotes) == 36);

#endif

#endif
