/* A plugin built once against the frozen v1 headers in v1/, whose binaries are committed in Binaries/. Every later
 * host must still load it and run it the same way; PluginConformanceTests reads what it did from the host's side.
 * Rebuild it only with Build.ps1, and only when the v1 ABI itself is meant to change. */
#include "v1/RSModsPlugin.h"
#include "v1/RSModsMods.h"
#include "v1/RSModsSettings.h"
#include "v1/RSModsCommands.h"
#include "v1/RSModsHud.h"
#include "v1/RSModsAudio.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <string.h>

#define CONFORMANCE_SETTINGS \
	"[{\"key\":\"ConformanceEnabled\",\"type\":\"Bool\",\"default\":\"on\",\"label\":\"Conformance\"," \
	"\"ini\":{\"section\":\"Plugin.ConformanceMod\",\"name\":\"Enabled\"}}," \
	"{\"key\":\"ConformanceCount\",\"type\":\"Int\",\"default\":\"7\",\"label\":\"Count\",\"min\":0,\"max\":99," \
	"\"ini\":{\"section\":\"Plugin.ConformanceMod\",\"name\":\"Count\"}}," \
	"{\"key\":\"ConformanceLabel\",\"type\":\"String\",\"default\":\"frozen\",\"label\":\"Label\"," \
	"\"ini\":{\"section\":\"Plugin.ConformanceMod\",\"name\":\"Label\"}}," \
	"{\"key\":\"ConformanceKey\",\"type\":\"Key\",\"default\":\"VK_F9\",\"label\":\"Press\"," \
	"\"ini\":{\"section\":\"Plugin.ConformanceMod\",\"name\":\"Key\"}}]"

static const RSModsV1* g_mods;
static const RSSettingsV1* g_settings;
static const RSCommandsV1* g_commands;
static const RSHudV1* g_hud;
static const RSAudioV1* g_audio;
static int g_imguiOffered;
static int g_presses;
static int g_songsEntered;
static DWORD g_mainThread;
static int g_otherThread;
/* One letter per hook, in the order they ran; a repeat of the last letter isn't added again. */
static char g_order[32];

static void Record(char hook) {
	const size_t length = strlen(g_order);
	if (GetCurrentThreadId() != g_mainThread)
		g_otherThread = 1;
	if (length > 0 && g_order[length - 1] == hook)
		return;
	if (length + 1 < sizeof(g_order))
		g_order[length] = hook;
}

/* RS_STR is a compound literal, which C doesn't allow in a static initializer. */
static const RSStr kClaims[] = { { "ConformanceResource", sizeof("ConformanceResource") - 1 } };

static int32_t RSCALL IsEnabled(void* self, RSCtx ctx) {
	(void)self;
	return g_settings->isOn(ctx, RS_STR("ConformanceEnabled")) ? 1 : 0;
}

static RSResult RSCALL CountPress(void* user, RSCtx ctx, const RSKeyEvent* ev) {
	(void)user;
	(void)ctx;
	(void)ev;
	++g_presses;
	return RSOk;
}

static RSResult RSCALL PrepareHalver(void* self, uint32_t input, const RSCaptureFormat* fmt) {
	(void)self;
	(void)input;
	return fmt && fmt->structSize >= sizeof(RSCaptureFormat) ? RSOk : RSErr;
}

/* Halves every sample, with no delay. */
static int32_t RSCALL ProcessHalf(void* self, uint32_t input, float* const* channels, uint32_t channelCount,
	uint32_t frames, int32_t active) {
	(void)self;
	(void)input;
	if (!active)
		return 0;

	for (uint32_t channel = 0; channel < channelCount; ++channel) {
		for (uint32_t frame = 0; frame < frames; ++frame)
			channels[channel][frame] *= 0.5f;
	}
	return 1;
}

static uint32_t RSCALL NoLatency(void* self, uint32_t input) {
	(void)self;
	(void)input;
	return 0;
}

static const RSInputProcessor kHalver = { sizeof(RSInputProcessor), &PrepareHalver, &ProcessHalf, &NoLatency };

static RSResult RSCALL Initialize(void* self, RSCtx ctx) {
	(void)self;
	Record('I');
	RSKeyBinding binding = { 0 };
	binding.structSize = sizeof(binding);
	binding.keySetting = RS_STR("ConformanceKey");
	binding.action = &CountPress;
	if (g_commands->bindSetting(ctx, &binding) != RSOk)
		return RSErr;

	return g_audio->addProcessor(ctx, &kHalver, NULL, 0);
}

/* One HUD line that shows every value the plugin read through the ABI. */
static RSResult Publish(RSCtx ctx) {
	char probe[2];
	char label[32];
	const uint32_t labelLength = g_settings->getString(ctx, RS_STR("ConformanceLabel"), probe, sizeof(probe));
	const uint32_t copied = g_settings->getString(ctx, RS_STR("ConformanceLabel"), label, sizeof(label) - 1);
	label[copied < sizeof(label) - 1 ? copied : sizeof(label) - 1] = '\0';

	char line[160];
	const int written = snprintf(line, sizeof(line), "%s count=%d length=%u presses=%d phase=%d songs=%d imgui=%d",
		label, (int)g_settings->getInt(ctx, RS_STR("ConformanceCount")), (unsigned)labelLength, g_presses,
		(int)g_mods->phase(ctx), g_songsEntered, g_imguiOffered);
	if (written < 0 || written >= (int)sizeof(line))
		return RSErr;

	RSHudText text = { 0 };
	text.structSize = sizeof(text);
	text.anchor = RSHudTopRight;
	text.visible = 1;
	text.text.ptr = line;
	text.text.len = (uint32_t)written;
	text.colorArgb = 0xFFFFFFFF;
	if (g_hud->set(ctx, RS_STR("state"), &text) != RSOk)
		return RSErr;

	char order[64];
	const int orderWritten = snprintf(order, sizeof(order), "order=%s threads=%s", g_order, g_otherThread ? "several" : "one");
	if (orderWritten < 0 || orderWritten >= (int)sizeof(order))
		return RSErr;

	text.anchor = RSHudTopLeft;
	text.text.ptr = order;
	text.text.len = (uint32_t)orderWritten;
	return g_hud->set(ctx, RS_STR("order"), &text);
}

static RSResult RSCALL Enabled(void* self, RSCtx ctx) {
	(void)self;
	(void)ctx;
	Record('E');
	return RSOk;
}

static RSResult RSCALL MenuTick(void* self, RSCtx ctx) {
	(void)self;
	Record('m');
	return Publish(ctx);
}

static RSResult RSCALL SongEnter(void* self, RSCtx ctx) {
	(void)self;
	(void)ctx;
	Record('S');
	++g_songsEntered;
	return RSOk;
}

static RSResult RSCALL SongTick(void* self, RSCtx ctx) {
	(void)self;
	Record('s');
	return Publish(ctx);
}

/* Fails on purpose: RSErr from a hook must fault the mod, as a throw does in-tree. */
static RSResult RSCALL SongExit(void* self, RSCtx ctx) {
	(void)self;
	(void)ctx;
	Record('X');
	return RSErr;
}

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	g_mods = (const RSModsV1*)host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION);
	g_settings = (const RSSettingsV1*)host->getInterface(RS_STR(RS_SETTINGS_INTERFACE), RS_SETTINGS_VERSION);
	g_commands = (const RSCommandsV1*)host->getInterface(RS_STR(RS_COMMANDS_INTERFACE), RS_COMMANDS_VERSION);
	g_hud = (const RSHudV1*)host->getInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION);
	g_audio = (const RSAudioV1*)host->getInterface(RS_STR(RS_AUDIO_INTERFACE), RS_AUDIO_VERSION);
	if (!g_mods || !g_settings || !g_commands || !g_hud || !g_audio)
		return 0;

	/* A host may only have grown each table since these headers were frozen. */
	const int shrunk = g_mods->hdr.structSize < sizeof(RSModsV1) || g_settings->hdr.structSize < sizeof(RSSettingsV1)
		|| g_commands->hdr.structSize < sizeof(RSCommandsV1) || g_hud->hdr.structSize < sizeof(RSHudV1)
		|| g_audio->hdr.structSize < sizeof(RSAudioV1);
	if (shrunk)
		return 0;
	g_mainThread = GetCurrentThreadId();

	/* rsmods.imgui is optional, and a plugin loads without it. */
	g_imguiOffered = host->getInterface(RS_STR("rsmods.imgui"), 1) != NULL;

	RSModDesc desc = { 0 };
	desc.structSize = sizeof(desc);
	desc.id = RS_STR("ConformanceMod");
	desc.claims = kClaims;
	desc.claimCount = 1;
	desc.settingsJson = RS_STR(CONFORMANCE_SETTINGS);
	desc.isEnabled = &IsEnabled;
	desc.onInitialize = &Initialize;
	desc.onEnabled = &Enabled;
	desc.onMenuTick = &MenuTick;
	desc.onSongEnter = &SongEnter;
	desc.onSongTick = &SongTick;
	desc.onSongExit = &SongExit;
	const RSMod mod = g_mods->registerMod(&desc, NULL);
	if (!mod)
		return 0;

	g_mods->log(mod, RS_STR("conformance plugin registered"));
	return 1;
}
