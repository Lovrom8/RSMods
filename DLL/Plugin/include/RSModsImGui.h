/* rsmods.imgui v1, optional: menus and overlays. Mirrors Framework::MenuBinder.
 *
 * getInterface returns NULL unless the host was built with ImGui. A plugin then also compares imguiVersionNum with
 * its own and runs IMGUI_CHECKVERSION() before using it. On NULL or a mismatch it skips its windows and still
 * loads. An ImGui upgrade in the host is a new major of this interface only. */
#ifndef RSMODS_IMGUI_H
#define RSMODS_IMGUI_H

#include "RSModsCommands.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_IMGUI_INTERFACE "rsmods.imgui"
#define RS_IMGUI_VERSION 1

/* Render thread, inside the host's ImGui frame. Draws contents only. */
typedef RSResult (RSCALL *RSMenuDrawFn)(void* user);
/* Render thread, outside a frame: add fonts to ImGui::GetIO().Fonts and keep the ImFont pointers. */
typedef RSResult (RSCALL *RSFontLoadFn)(void* user);

enum {
	RSMenuStandalone = 1u << 0,  /* Its own window rather than a section of the RS Mods window */
	RSMenuPlayerFacing = 1u << 1 /* Standalone only: shown in release builds too */
};

typedef struct {
	uint32_t structSize;
	RSStr id;
	RSStr title;                 /* registerMenu only */
	int32_t order;
	RSMenuDrawFn draw;
	void* user;
	RSAvailability availability; /* registerMenu only; zero = RSAvailActive */
	uint32_t flags;              /* registerMenu only; RSMenu* bits, zero = a section of the RS Mods window */
} RSMenuDesc;

typedef struct {
	RSInterfaceHeader hdr;
	int32_t imguiVersionNum; /* IMGUI_VERSION_NUM the host was built with */
	/* For ImGui::SetCurrentContext. */
	void* (RSCALL *context)(void);
	/* For ImGui::SetAllocatorFunctions, so memory ImGui hands across is freed by the side that allocated it. */
	void (RSCALL *allocators)(void** allocFn, void** freeFn, void** user);
	/* From onInitialize only. */
	RSResult (RSCALL *registerMenu)(RSCtx ctx, const RSMenuDesc* menu);
	/* From onInitialize only. Drawn every frame while the mod is Active, menu open or not. */
	RSResult (RSCALL *registerOverlay)(RSCtx ctx, const RSMenuDesc* overlay);
	/* From onInitialize only. Runs once for the game's lifetime. */
	RSResult (RSCALL *registerFonts)(RSCtx ctx, RSFontLoadFn addFonts, void* user);
} RSImGuiV1;

#ifdef __cplusplus
}
#endif

#endif
