/* As ConformancePlugin, for the interfaces that reach into the game: rsmods.game, detection, patch, hooks, playback,
 * notes, objects, screen and imgui, with saving a setting and getInterfaceSized. Built once against the frozen v1 headers
 * in v1/. Rebuild it only with Build.ps1, and only when the v1 ABI itself is meant to change. */
#include "v1/RSModsPlugin.h"
#include "v1/RSModsMods.h"
#include "v1/RSModsSettings.h"
#include "v1/RSModsHud.h"
#include "v1/RSModsGame.h"
#include "v1/RSModsDetection.h"
#include "v1/RSModsPatch.h"
#include "v1/RSModsHooks.h"
#include "v1/RSModsPlayback.h"
#include "v1/RSModsNotes.h"
#include "v1/RSModsObjects.h"
#include "v1/RSModsScreen.h"
#include "v1/RSModsImGui.h"

#include <stdio.h>
#include <string.h>

#define CONFORMANCE_SETTINGS \
	"[{\"key\":\"ConformanceGameSaved\",\"type\":\"Int\",\"default\":\"1\",\"label\":\"Saved\",\"min\":0,\"max\":99," \
	"\"ini\":{\"section\":\"Plugin.ConformanceGameMod\",\"name\":\"Saved\"}}]"

/* The table, or NULL when it is smaller than it was when these headers were frozen. */
#define FETCH(host, Type, name, version) \
	((const Type*)(host)->getInterfaceSized(RS_STR(name), (version), (uint32_t)sizeof(Type)))

static const RSModsV1* g_mods;
static const RSSettingsV1* g_settings;
static const RSHudV1* g_hud;
static const RSGameV1* g_game;
static const RSDetectionV1* g_detection;
static const RSPatchV1* g_patch;
static const RSHooksV1* g_hooks;
static const RSPlaybackV1* g_playback;
static const RSNotesV1* g_notes;
static const RSObjectsV1* g_objects;
static const RSScreenV1* g_screen;
static const RSImGuiV1* g_imgui;

static RSMod g_mod;
static int g_saveAsked;
static int g_patched;
static int g_hooked;
static int g_hits;
static float g_early;
static int g_deviceSeen;

/* RS_STR is a compound literal, which C doesn't allow in a static initializer. */
static const RSStr kClaims[] = { { "tuning-controller", sizeof("tuning-controller") - 1 } };

static RSResult ShowLine(RSCtx ctx, RSStr id, const char* line, int length, int capacity) {
	if (length < 0 || length >= capacity)
		return RSErr;

	RSHudText text = { 0 };
	text.structSize = sizeof(text);
	text.anchor = RSHudTopRight;
	text.visible = 1;
	text.text.ptr = line;
	text.text.len = (uint32_t)length;
	text.colorArgb = 0xFFFFFFFF;
	g_hud->set(ctx, id, &text);
	return RSOk;
}

/* Halves the music and doubles the mix. */
static int32_t Scale(const RSPlaybackBlock* block, float* const* channels, float factor) {
	for (uint32_t channel = 0; channel < block->channelCount; ++channel) {
		for (uint32_t frame = 0; frame < block->frames; ++frame)
			channels[channel][frame] *= factor;
	}
	return 1;
}

static int32_t RSCALL HalveMusic(void* self, const RSPlaybackBlock* block, float* const* channels) {
	(void)self;
	return Scale(block, channels, 0.5f);
}

static int32_t RSCALL DoubleMix(void* self, const RSPlaybackBlock* block, float* const* channels) {
	(void)self;
	return Scale(block, channels, 2.0f);
}

static const RSPlaybackProcessor kScaler = { sizeof(RSPlaybackProcessor), &HalveMusic, &DoubleMix };

static RSResult RSCALL CountNote(void* user, RSCtx ctx, const RSNoteJudged* note) {
	(void)user;
	(void)ctx;
	if (note->hit && note->counted) {
		++g_hits;
		g_early = note->noteTime - note->hitTime;
	}
	return RSOk;
}

static RSResult RSCALL DrawOverlay(void* user) {
	(void)user;
	g_deviceSeen = g_imgui->device() != NULL;
	g_imgui->claimInput();
	return RSOk;
}

/* Answers for the hooked function: its one argument plus one. */
static RSHookNext RSCALL AnswerPlusOne(void* user, RSHookRegisters* regs) {
	(void)user;
	const uint32_t* arguments = (const uint32_t*)(uintptr_t)regs->esp + 1;
	regs->eax = arguments[0] + 1;
	return RSHookReturn;
}

static RSResult RSCALL Initialize(void* self, RSCtx ctx) {
	(void)self;
	const int added = g_playback->addProcessor(ctx, &kScaler, NULL) == RSOk && g_notes->addListener(ctx, &CountNote, NULL) == RSOk;
	if (!added)
		return RSErr;
	if (!g_imgui)
		return RSOk;

	RSMenuDesc overlay = { 0 };
	overlay.structSize = sizeof(overlay);
	overlay.id = RS_STR("overlay");
	overlay.draw = &DrawOverlay;
	return g_imgui->registerOverlay(ctx, &overlay);
}

/* The test's stand-in for the game has 74 10 at 0x100 and a function at 0x200, on Learn & Play. */
static RSResult RSCALL Enabled(void* self, RSCtx ctx) {
	(void)self;
	static const uint8_t kReplacement[] = { 0xEB, 0x10 };
	RSPatchSite patchSite = { 0 };
	patchSite.address = 0x100;
	patchSite.expected = RS_STR("74 10");
	patchSite.replacement = kReplacement;
	patchSite.replacementSize = sizeof(kReplacement);

	RSPatchGroup patch = { 0 };
	patch.structSize = sizeof(patch);
	patch.name = RS_STR("jump");
	patch.learnAndPlayDec2024 = &patchSite;
	patch.learnAndPlayDec2024Count = 1;
	g_patched = g_patch->apply(ctx, &patch) == RSOk;

	RSHookSite hookSite = { 0 };
	hookSite.address = 0x200;
	hookSite.expected = RS_STR("55 8B EC 8B 45 08");
	hookSite.callback = &AnswerPlusOne;
	hookSite.argumentBytes = 4;

	RSHookGroup hooks = { 0 };
	hooks.structSize = sizeof(hooks);
	hooks.name = RS_STR("answer");
	hooks.learnAndPlayDec2024 = &hookSite;
	hooks.learnAndPlayDec2024Count = 1;
	g_hooked = g_hooks->place(ctx, &hooks) == RSOk;
	return RSOk;
}

static RSResult RSCALL Tick(void* self, RSCtx ctx) {
	(void)self;
	if (!g_saveAsked) {
		g_saveAsked = 1;
		g_settings->save(g_mod, RS_STR("ConformanceGameSaved"), RS_STR("42"));
	}

	char line[160];
	const int length = snprintf(line, sizeof(line), "saved=%d build=%d patched=%d hooked=%d hits=%d early=%.2f device=%d",
		(int)g_settings->getInt(ctx, RS_STR("ConformanceGameSaved")), (int)g_game->build(), g_patched, g_hooked, g_hits,
		g_early, g_deviceSeen);
	return ShowLine(ctx, RS_STR("host"), line, length, sizeof(line));
}

/* What the plugin reads about the song. */
static RSResult ShowSong(RSCtx ctx) {
	RSGameState state = { 0 };
	state.structSize = sizeof(state);
	RSSongInfo song = { 0 };
	song.structSize = sizeof(song);
	float seconds = 0;
	const int read = g_game->state(ctx, &state) == RSOk && g_game->song(ctx, &song) == RSOk
		&& g_playback->songTime(ctx, &seconds) == RSOk;
	if (!read)
		return RSErr;

	char line[160];
	const int length = snprintf(line, sizeof(line), "mode=%d paused=%d key=%.*s path=%d tuning=%d,%d a=%.1f time=%.1f",
		(int)state.mode, (int)state.paused, (int)song.songKey.len, song.songKey.ptr, (int)song.path, song.tuning[0],
		song.tuning[5], song.referenceHz, seconds);
	return ShowLine(ctx, RS_STR("song"), line, length, sizeof(line));
}

/* What the plugin does to the song, each as the host answered it. */
static RSResult ShowChanges(RSCtx ctx) {
	const int shifted = g_detection->setShift(ctx, 0, -100) == RSOk;
	float authored = 0;
	const int authoredRead = g_detection->authoredHz(ctx, 0, &authored) == RSOk;

	const float twice[3] = { 2.0f, 0.0f, 0.0f };
	const int changed = g_objects->change(ctx, RS_STR("Number*"), RSObjectSize, twice) == RSOk;
	RSObject objects[2] = { 0 };
	objects[0].structSize = sizeof(objects[0]);
	uint32_t count = 0;
	const int listed = g_objects->list(ctx, RS_STR("Number*"), objects, 2, &count) == RSOk;

	RSScreenFade fade = { 0 };
	fade.structSize = sizeof(fade);
	fade.effect = RSScreenSaturation;
	fade.out = 60.0f;
	const int faded = g_screen->fade(ctx, &fade) == RSOk;
	const int sought = g_playback->seekSong(ctx, 3.0f) == RSOk;

	char line[160];
	const int length = snprintf(line, sizeof(line), "shift=%d authored=%d:%.1f changed=%d listed=%d:%u:%s fade=%d seek=%d",
		shifted, authoredRead, authored, changed, listed, (unsigned)count, listed && count > 0 ? objects[0].kind : "-", faded, sought);
	return ShowLine(ctx, RS_STR("changes"), line, length, sizeof(line));
}

static RSResult RSCALL SongTick(void* self, RSCtx ctx) {
	(void)self;
	return ShowSong(ctx) == RSOk ? ShowChanges(ctx) : RSErr;
}

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	g_mods = FETCH(host, RSModsV1, RS_MODS_INTERFACE, RS_MODS_VERSION);
	g_settings = FETCH(host, RSSettingsV1, RS_SETTINGS_INTERFACE, RS_SETTINGS_VERSION);
	g_hud = FETCH(host, RSHudV1, RS_HUD_INTERFACE, RS_HUD_VERSION);
	g_game = FETCH(host, RSGameV1, RS_GAME_INTERFACE, RS_GAME_VERSION);
	g_detection = FETCH(host, RSDetectionV1, RS_DETECTION_INTERFACE, RS_DETECTION_VERSION);
	g_patch = FETCH(host, RSPatchV1, RS_PATCH_INTERFACE, RS_PATCH_VERSION);
	g_hooks = FETCH(host, RSHooksV1, RS_HOOKS_INTERFACE, RS_HOOKS_VERSION);
	g_playback = FETCH(host, RSPlaybackV1, RS_PLAYBACK_INTERFACE, RS_PLAYBACK_VERSION);
	g_notes = FETCH(host, RSNotesV1, RS_NOTES_INTERFACE, RS_NOTES_VERSION);
	g_objects = FETCH(host, RSObjectsV1, RS_OBJECTS_INTERFACE, RS_OBJECTS_VERSION);
	g_screen = FETCH(host, RSScreenV1, RS_SCREEN_INTERFACE, RS_SCREEN_VERSION);

	const int complete = g_mods && g_settings && g_hud && g_game && g_detection && g_patch && g_hooks && g_playback
		&& g_notes && g_objects && g_screen;
	if (!complete)
		return 0;

	/* Optional, so only queried. */
	g_imgui = (const RSImGuiV1*)host->queryInterface(RS_STR(RS_IMGUI_INTERFACE), RS_IMGUI_VERSION);
	if (!RS_HAS_FIELD(RSImGuiV1, g_imgui, device))
		g_imgui = NULL;

	RSModDesc desc = { 0 };
	desc.structSize = sizeof(desc);
	desc.id = RS_STR("ConformanceGameMod");
	desc.claims = kClaims;
	desc.claimCount = 1;
	desc.settingsJson = RS_STR(CONFORMANCE_SETTINGS);
	desc.onInitialize = &Initialize;
	desc.onEnabled = &Enabled;
	desc.onTick = &Tick;
	desc.onSongTick = &SongTick;
	g_mod = g_mods->registerMod(&desc, NULL);
	return g_mod ? 1 : 0;
}
