/* rsmods.imgui v1, optional: menus and overlays. Mirrors Framework::MenuBinder.
 *
 * getInterface returns NULL unless the host was built with ImGui. A plugin compiles in an ImGui of its own, which works on
 * the host's data, so the two have to be the same version built with the same imconfig.h, as the SDK's is. Before using
 * the interface it compares imguiVersionNum, contextSize, drawVertSize and drawIdxSize with its own. IMGUI_CHECKVERSION()
 * can't tell: it compares the plugin with itself. On NULL or a mismatch the plugin skips its windows and still loads. In
 * C++, RSModsSdkImGui.hpp does this. An ImGui upgrade in the host is a new major of this interface only. */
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
	/* For ImGui::SetCurrentContext. Render thread, from a draw or font callback: the host makes the context on the game's
	 * first frame, so this is NULL before, as in onInitialize. */
	void* (RSCALL *context)(void);
	/* For ImGui::SetAllocatorFunctions, so memory ImGui hands across is freed by the side that allocated it. Called where
	 * context is. */
	void (RSCALL *allocators)(void** allocFn, void** freeFn, void** user);
	/* From onInitialize only. */
	RSResult (RSCALL *registerMenu)(RSCtx ctx, const RSMenuDesc* menu);
	/* From onInitialize only. Drawn every frame while the mod is Active, menu open or not; a last call may overlap
	 * onDisabled. */
	RSResult (RSCALL *registerOverlay)(RSCtx ctx, const RSMenuDesc* overlay);
	/* From onInitialize only. Runs once for the game's lifetime. */
	RSResult (RSCALL *registerFonts)(RSCtx ctx, RSFontLoadFn addFonts, void* user);
	/* Render thread, from an overlay's draw. Gives ImGui the mouse and keyboard while the settings menu is closed; an
	 * overlay gets neither without it. It lasts one frame, so call it in every frame a window that takes input is up.
	 * While claimed, the game gets no mouse input ImGui wants and no keys typed into a text field; it still gets every
	 * other key. */
	void (RSCALL *claimInput)(void);
	/* Render thread, from a draw or font callback; NULL anywhere else. The game's IDirect3DDevice9, not AddRef'd, for
	 * creating textures to draw with ImGui: a texture's ImTextureID is (ImTextureID)(intptr_t)texture. Create them in
	 * D3DPOOL_MANAGED, since a D3DPOOL_DEFAULT one makes the game's device reset fail. ImGui draws after the callbacks
	 * return, so release a texture only from a later frame's callback. Don't draw with the device or change its
	 * state. */
	void* (RSCALL *device)(void);
	/* sizeof(ImGuiContext), sizeof(ImDrawVert) and sizeof(ImDrawIdx) in the host. */
	uint32_t contextSize;
	uint32_t drawVertSize;
	uint32_t drawIdxSize;
} RSImGuiV1;

#ifdef __cplusplus
}
#endif

#endif
