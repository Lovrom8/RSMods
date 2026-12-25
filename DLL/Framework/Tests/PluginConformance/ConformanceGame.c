/* As ConformancePlugin, for the interfaces that reach into the game: rsmods.game, detection, patch, hooks, playback,
 * notes, objects, screen, memory, features, chart, shared, draw, devices and imgui, with saving a setting, the main menu event and
 * getInterfaceSized. Built once against the frozen v1 headers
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
#include "v1/RSModsMemory.h"
#include "v1/RSModsFeatures.h"
#include "v1/RSModsChart.h"
#include "v1/RSModsShared.h"
#include "v1/RSModsDraw.h"
#include "v1/RSModsDevices.h"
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
static const RSMemoryV1* g_memory;
static const RSFeaturesV1* g_features;
static const RSChartV1* g_chart;
static const RSSharedV1* g_shared;
static const RSDrawV1* g_draw;
static const RSDevicesV1* g_devices;
static const RSImGuiV1* g_imgui;

static RSMod g_mod;
static int g_saveAsked;
static int g_patched;
static int g_hooked;
static int g_hits;
static float g_early;
static int g_deviceSeen;
static int g_held;
static int g_mainMenus;
static int g_draws;
static int g_replaces;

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
	return g_hud->set(ctx, id, &text);
}

/* Halves the music, and takes it to 0.75 while it fades out. Doubles the mix on a stereo device. */
static int32_t Scale(const RSPlaybackBlock* block, float* const* channels, float factor) {
	for (uint32_t channel = 0; channel < block->channelCount; ++channel) {
		for (uint32_t frame = 0; frame < block->frames; ++frame)
			channels[channel][frame] *= factor;
	}
	return 1;
}

static int32_t RSCALL HalveMusic(void* self, const RSPlaybackBlock* block, float* const* channels) {
	(void)self;
	return Scale(block, channels, block->active ? 0.5f : 0.75f);
}

static int32_t RSCALL DoubleMix(void* self, const RSPlaybackBlock* block, float* const* channels) {
	(void)self;
	return Scale(block, channels, block->channelMask == 0x3 ? 2.0f : 1.0f);
}

static const RSPlaybackProcessor kScaler = { sizeof(RSPlaybackProcessor), &HalveMusic, &DoubleMix, 1000 };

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
	const int sizesSeen = g_imgui->contextSize == 11 && g_imgui->drawVertSize == 12 && g_imgui->drawIdxSize == 13;
	g_deviceSeen = sizesSeen && g_imgui->device() != NULL;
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

/* Draws the first four primitives of an indexed draw in place of all of them. */
static RSDrawOutcome RSCALL DrawPart(void* user, void* device, const RSDrawCall* call, const RSDrawContext* context) {
	RSDrawCall part = *call;
	part.primitiveCount = 4;
	const int asExpected = user == &g_draws && device && context->path == RSDrawIndexed && context->caller == 0x200;
	if (!asExpected || g_draw->draw(&part) != RSOk)
		return RSDrawFailed;

	++g_draws;
	return RSDrawHide;
}

/* The test's stand-in for the plugin's list is right behind the one the game would get. */
static RSDevicesAnswer RSCALL GiveDevices(void* user, void* enumerator, void** replacement) {
	(void)user;
	*replacement = (char*)enumerator + 1;
	return RSDevicesReplace;
}

static RSResult RSCALL Initialize(void* self, RSCtx ctx) {
	(void)self;
	if (g_draw->intercept(ctx, RSDrawIndexed, 100, &DrawPart, &g_draws) != RSOk)
		return RSErr;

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

	/* On/off setting of a mod of the test's, which is on. */
	g_held = g_features->hold(ctx, RS_STR("HostShine"), 0) == RSOk;
	g_replaces = g_devices->replace(ctx, &GiveDevices, NULL) == RSOk;
	return g_shared->publish(ctx, RS_STR("answer"), 42.5);
}

static RSResult RSCALL MainMenu(void* self, RSCtx ctx) {
	(void)self;
	(void)ctx;
	++g_mainMenus;
	return RSOk;
}

/* The test's stand-in for the game has a pointer at 0x300, and 1234 four bytes into what it points at. */
static RSResult ShowReads(RSCtx ctx) {
	static const uint32_t kOffsets[] = { 4 };
	uint32_t pointer = 0;
	uint32_t place = 0;
	int32_t value = 0;
	const int followed = g_memory->locate(0, 0x300, &pointer) == RSOk
		&& g_memory->follow(pointer, kOffsets, 1, &place) == RSOk && g_memory->read(place, &value, sizeof(value)) == RSOk;
	int32_t nothing = 0;
	const int refused = g_memory->read(0x1000, &nothing, sizeof(nothing)) == RSErr;

	char line[160];
	const int length = snprintf(line, sizeof(line), "followed=%d value=%d refused=%d menus=%d held=%d on=%d", followed,
		(int)value, refused, g_mainMenus, g_held, (int)g_settings->isOn(ctx, RS_STR("HostShine")));
	return ShowLine(ctx, RS_STR("reads"), line, length, sizeof(line));
}

static RSResult ShowOthers(RSCtx ctx) {
	double answer = 0;
	double nothing = 0;
	const int read = g_shared->read(ctx, RS_STR("ConformanceGameMod"), RS_STR("answer"), &answer) == RSOk;
	const int refused = g_shared->read(ctx, RS_STR("ConformanceGameMod"), RS_STR("question"), &nothing) == RSErr;

	char line[160];
	const int length = snprintf(line, sizeof(line), "shared=%d:%.1f refused=%d draws=%d replaces=%d", read, answer, refused,
		g_draws, g_replaces);
	return ShowLine(ctx, RS_STR("others"), line, length, sizeof(line));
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
	const int shown = ShowLine(ctx, RS_STR("host"), line, length, sizeof(line)) == RSOk && ShowOthers(ctx) == RSOk;
	return shown ? ShowReads(ctx) : RSErr;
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

/* The last element of each part of the chart, so the distance between elements counts too. */
static RSResult ShowChart(RSCtx ctx) {
	RSChartInfo info = { 0 };
	info.structSize = sizeof(info);
	RSChartBeat beats[2] = { 0 };
	beats[0].structSize = sizeof(beats[0]);
	RSChartSection sections[2] = { 0 };
	sections[0].structSize = sizeof(sections[0]);
	RSChartPhrase phrases[2] = { 0 };
	phrases[0].structSize = sizeof(phrases[0]);
	RSChartNote notes[2] = { 0 };
	notes[0].structSize = sizeof(notes[0]);
	RSChartChord chords[2] = { 0 };
	chords[0].structSize = sizeof(chords[0]);

	uint32_t counts[5] = { 0 };
	const int whole = g_chart->info(ctx, 0, &info) == RSOk && g_chart->beats(ctx, 0, beats, 2, &counts[0]) == RSOk
		&& g_chart->sections(ctx, 0, sections, 2, &counts[1]) == RSOk && g_chart->phrases(ctx, 0, phrases, 2, &counts[2]) == RSOk
		&& g_chart->notes(ctx, 0, notes, 2, &counts[3]) == RSOk && g_chart->chords(ctx, 0, chords, 2, &counts[4]) == RSOk;
	if (!whole)
		return RSErr;

	for (int part = 0; part < 5; ++part) {
		if (counts[part] != 2)
			return RSErr;
	}

	char line[160];
	const int length = snprintf(line, sizeof(line), "length=%.1f number=%d beat=%.1f:%d section=%s:%d phrase=%s:%d note=%.1f:%d:%d chord=%s:%d",
		info.length, info.number != 0, beats[1].time, (int)beats[1].beat, sections[1].name, (int)sections[1].number,
		phrases[1].name, (int)phrases[1].maxDifficulty, notes[1].time, (int)notes[1].string, (int)notes[1].fret,
		chords[1].name, (int)chords[1].frets[5]);
	return ShowLine(ctx, RS_STR("chart"), line, length, sizeof(line));
}

/* What the player has in front of them, and what they play. */
static RSResult ShowPlayer(RSCtx ctx) {
	RSChartInfo info = { 0 };
	info.structSize = sizeof(info);
	int32_t levels[2] = { 0 };
	RSChartNote shown[2] = { 0 };
	shown[0].structSize = sizeof(shown[0]);
	uint32_t levelCount = 0;
	uint32_t shownCount = 0;
	RSHeardNote heard = { 0 };
	heard.structSize = sizeof(heard);
	const int read = g_chart->info(ctx, 0, &info) == RSOk && g_chart->levels(ctx, 0, levels, 2, &levelCount) == RSOk
		&& g_chart->shownNotes(ctx, 0, shown, 2, &shownCount) == RSOk && g_detection->heard(ctx, 0, &heard) == RSOk;
	if (!read)
		return RSErr;

	static const int32_t kPlayed[] = { 40, 47 };
	static const int32_t kNotPlayed[] = { 40, 48 };
	int32_t right = -1;
	int32_t wrong = -1;
	const int asked = g_detection->chordPlayed(ctx, 0, kPlayed, 2, &right) == RSOk
		&& g_detection->chordPlayed(ctx, 0, kNotPlayed, 2, &wrong) == RSOk;

	char line[160];
	const int length = snprintf(line, sizeof(line), "number=%d levels=%u:%d,%d shown=%u:%.1f heard=%d:%u:%.2f chord=%d:%d,%d",
		info.shownNumber != 0, (unsigned)levelCount, (int)levels[0], (int)levels[1], (unsigned)shownCount, shown[0].time,
		(int)heard.note, (unsigned)heard.pick, heard.pickedAgo, asked, (int)right, (int)wrong);
	return ShowLine(ctx, RS_STR("player"), line, length, sizeof(line));
}

static RSResult RSCALL SongTick(void* self, RSCtx ctx) {
	(void)self;
	const int shown = ShowSong(ctx) == RSOk && ShowChart(ctx) == RSOk && ShowPlayer(ctx) == RSOk;
	return shown ? ShowChanges(ctx) : RSErr;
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
	g_memory = FETCH(host, RSMemoryV1, RS_MEMORY_INTERFACE, RS_MEMORY_VERSION);
	g_features = FETCH(host, RSFeaturesV1, RS_FEATURES_INTERFACE, RS_FEATURES_VERSION);
	g_chart = FETCH(host, RSChartV1, RS_CHART_INTERFACE, RS_CHART_VERSION);
	g_shared = FETCH(host, RSSharedV1, RS_SHARED_INTERFACE, RS_SHARED_VERSION);
	g_draw = FETCH(host, RSDrawV1, RS_DRAW_INTERFACE, RS_DRAW_VERSION);
	g_devices = FETCH(host, RSDevicesV1, RS_DEVICES_INTERFACE, RS_DEVICES_VERSION);

	const int complete = g_mods && g_settings && g_hud && g_game && g_detection && g_patch && g_hooks && g_playback
		&& g_notes && g_objects && g_screen && g_memory && g_features && g_chart && g_shared && g_draw && g_devices;
	if (!complete)
		return 0;

	/* Optional, so only queried. */
	g_imgui = (const RSImGuiV1*)host->queryInterface(RS_STR(RS_IMGUI_INTERFACE), RS_IMGUI_VERSION);
	if (!RS_HAS_FIELD(RSImGuiV1, g_imgui, drawIdxSize))
		g_imgui = NULL;

	RSModDesc desc = { 0 };
	desc.structSize = sizeof(desc);
	desc.id = RS_STR("ConformanceGameMod");
	desc.claims = kClaims;
	desc.claimCount = 1;
	desc.settingsJson = RS_STR(CONFORMANCE_SETTINGS);
	desc.onInitialize = &Initialize;
	desc.onEnabled = &Enabled;
	desc.onMainMenu = &MainMenu;
	desc.onTick = &Tick;
	desc.onSongTick = &SongTick;
	g_mod = g_mods->registerMod(&desc, NULL);
	return g_mod ? 1 : 0;
}
