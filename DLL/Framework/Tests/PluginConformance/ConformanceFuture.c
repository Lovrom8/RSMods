/* A plugin built against invented headers newer than the host's: a rsmods.hud v2 the host doesn't have, and later
 * minors of rsmods.mods, RSModDesc and RSHudText with one field appended to each. Nothing in it is a real ABI. The
 * host must return NULL for the unknown major and accept the larger structs; the plugin must skip the field the
 * host's table doesn't have. Rebuild it only with Build.ps1. */
#include "v1/RSModsPlugin.h"
#include "v1/RSModsMods.h"
#include "v1/RSModsHud.h"

#define RS_HUD_V2_VERSION 2

/* rsmods.mods v1 as a later minor would declare it. The gap leaves room for the functions the host really gains, so
 * that logWarning stays one it doesn't have. */
typedef struct {
	RSInterfaceHeader hdr;
	RSMod (RSCALL *registerMod)(const RSModDesc* desc, void* self);
	void (RSCALL *log)(RSMod mod, RSStr message);
	RSGamePhase (RSCALL *phase)(RSCtx ctx);
	void (RSCALL *requestFastTick)(RSCtx ctx);
	void* gap[32];
	void (RSCALL *logWarning)(RSMod mod, RSStr message);
} RSModsV1Later;

typedef struct {
	RSModDesc v1;
	uint32_t futureFlags;
} RSModDescLater;

typedef struct {
	RSHudText v1;
	uint32_t outlineArgb;
} RSHudTextLater;

static const RSModsV1Later* g_mods;
static const RSHudV1* g_hud;
static int g_hudV2Missing;
static int g_logWarningSkipped;

static RSResult RSCALL MenuTick(void* self, RSCtx ctx) {
	(void)self;
	RSHudTextLater text = { 0 };
	text.v1.structSize = sizeof(text);
	text.v1.anchor = RSHudTopLeft;
	text.v1.visible = 1;
	text.v1.colorArgb = 0xFFFFFFFF;
	text.outlineArgb = 0xFF000000;

	if (g_hudV2Missing && g_logWarningSkipped)
		text.v1.text = RS_STR("hud v2 missing, logWarning skipped");
	else
		text.v1.text = RS_STR("the host offered what it doesn't have");

	g_hud->set(ctx, RS_STR("future"), &text.v1);
	return RSOk;
}

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	g_hudV2Missing = host->getInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_V2_VERSION) == NULL;

	/* Without v2 a plugin falls back to the major it also knows. */
	g_hud = (const RSHudV1*)host->getInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION);
	g_mods = (const RSModsV1Later*)host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION);
	if (!g_mods || !g_hud)
		return 0;

	g_logWarningSkipped = !RS_HAS_FIELD(RSModsV1Later, g_mods, logWarning);

	RSModDescLater desc = { 0 };
	desc.v1.structSize = sizeof(desc);
	desc.v1.id = RS_STR("ConformanceFutureMod");
	desc.v1.onMenuTick = &MenuTick;
	desc.futureFlags = 1;
	return g_mods->registerMod(&desc.v1, NULL) ? 1 : 0;
}
