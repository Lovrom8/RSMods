/* rsmods.draw v1: sees the game's draw calls before Direct3D does, to hide them, change them or draw a part of them. To
 * draw something new, use an overlay of rsmods.imgui. */
#ifndef RSMODS_DRAW_H
#define RSMODS_DRAW_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_DRAW_INTERFACE "rsmods.draw"
#define RS_DRAW_VERSION 1

/* Which IDirect3DDevice9 function the game called. Flags for `intercept`; a call has exactly one. Append-only. */
typedef enum RS_INT32 {
	RSDrawIndexed = 1,     /* DrawIndexedPrimitive: most of the game */
	RSDrawPrimitive = 2,   /* DrawPrimitive */
	RSDrawIndexedUP = 4,   /* DrawIndexedPrimitiveUP */
	RSDrawPrimitiveUP = 8  /* DrawPrimitiveUP */
} RSDrawPath;

/* What happens to the draw. Append-only. */
typedef enum RS_INT32 {
	RSDrawFailed = -1, /* Switches the mod off as faulted. The draw goes on as with RSDrawPass */
	RSDrawPass = 0,    /* The next interceptor decides, and without one it is drawn */
	RSDrawShow = 1,    /* Drawn now, without asking the interceptors after this one */
	RSDrawHide = 2     /* Not drawn */
} RSDrawOutcome;

/* The arguments of the game's call. The first two are on every path; a field of another path is 0. The pointers are the
 * game's and only valid during the callback. */
typedef struct {
	uint32_t structSize;
	uint32_t primitiveType;  /* D3DPRIMITIVETYPE */
	uint32_t primitiveCount;
	int32_t baseVertexIndex; /* Indexed */
	uint32_t minVertexIndex; /* Indexed, IndexedUP */
	uint32_t vertexCount;    /* Indexed, IndexedUP */
	uint32_t startIndex;     /* Indexed */
	uint32_t startVertex;    /* Primitive */
	const void* vertexData;  /* IndexedUP, PrimitiveUP */
	uint32_t vertexStride;   /* IndexedUP, PrimitiveUP */
	const void* indexData;   /* IndexedUP */
	uint32_t indexFormat;    /* IndexedUP: D3DFORMAT */
} RSDrawCall;

/* Where the call comes from and what is bound for it. To draw with something else bound, set it on the device. */
typedef struct {
	uint32_t structSize;
	RSDrawPath path;
	/* Where in the game's executable the call returns to, written as addresses are for the running build in RSHookGroup
	 * (RSModsHooks.h). It tells apart draws whose meshes look the same. 0 when something else made the call. */
	uint32_t caller;
	int32_t inSong;
	/* Indexed, Primitive: the IDirect3DVertexBuffer9 bound to stream 0, or NULL. Not AddRef'd, and only valid during the
	 * callback. */
	void* stream0;
	uint32_t stream0Offset;
	uint32_t stream0Stride;
} RSDrawContext;

/* Render thread, for every draw on the paths asked for, which is thousands of times a frame: decide from `call` and
 * `context` first and return RSDrawPass for everything else. Must not allocate, lock or log, and gets no RSCtx: exchange
 * values with onTick through atomics. `device` is the game's IDirect3DDevice9, not AddRef'd. Put back any state changed on
 * it before returning, unless the change is meant for this draw and everything after it. What the callback draws on `device`
 * itself goes straight to Direct3D, past every interceptor. */
typedef RSDrawOutcome (RSCALL *RSDrawFn)(void* user, void* device, const RSDrawCall* call, const RSDrawContext* context);

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. `paths` is one or more RSDrawPath flags. Interceptors with a lower `priority` run first;
	 * RSMods' own are below 100, so one that draws should use 100 or more to get their textures. It runs while the mod is
	 * Active; a last call may overlap onDisabled. `user` must outlive the plugin, which is never unloaded. RSErr for no
	 * path or an unknown one. */
	RSResult (RSCALL *intercept)(RSCtx ctx, uint32_t paths, int32_t priority, RSDrawFn fn, void* user);
	/* Only inside an RSDrawFn, on its thread. Draws now, past every interceptor: the game's call with NULL, or a changed
	 * copy of it, such as a range of its indices. As often as needed; return RSDrawHide afterwards, or the game's draw
	 * happens too. RSErr when Direct3D refuses it. */
	RSResult (RSCALL *draw)(const RSDrawCall* changed);
} RSDrawV1;

#ifdef __cplusplus
}
#endif

#endif
