/* rsmods.hud v1: on-screen text. Mirrors Framework::HudBinder. */
#ifndef RSMODS_HUD_H
#define RSMODS_HUD_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_HUD_INTERFACE "rsmods.hud"
#define RS_HUD_VERSION 1

/* Append-only, in Framework::HudAnchor's order. */
typedef enum RS_INT32 {
	RSHudTopLeft = 0,
	RSHudTopCenter = 1,
	RSHudTopRight = 2,
	RSHudTopTuning = 3,
	RSHudHighwayLeft = 4,
	RSHudMenuBanner = 5,
	RSHudBottomRight = 6 /* Stacks upward from the bottom edge */
} RSHudAnchor;

typedef struct {
	uint32_t structSize;
	RSHudAnchor anchor;
	int32_t order;      /* Lower sits nearer the anchor's edge */
	int32_t visible;
	RSStr text;
	uint32_t colorArgb;
	int32_t fontHeight; /* 0 = the shared default font */
} RSHudText;

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread. Publishes or updates the element `id`; it is cleared when the mod stops being Active. RSErr, with nothing
	 * shown or changed, for an incomplete snapshot and for an anchor this host doesn't know: use another one then. */
	RSResult (RSCALL *set)(RSCtx ctx, RSStr id, const RSHudText* snapshot);
} RSHudV1;

#ifdef __cplusplus
}
#endif

#endif
