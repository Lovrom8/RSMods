/* RSMods plugin ABI: the bootstrap. Everything else hangs off getInterface.
 *
 * Rules every interface follows (DLL/Framework/docs/plugin-abi-sketch.md):
 * - C types only, every function pointer RSCALL. No C++ type, reference or exception crosses.
 * - An interface's major is the version passed to getInterface; the host returns exactly it or NULL.
 *   Its minor is hdr.structSize: fields are only appended, so check RS_HAS_FIELD before using one appended after
 *   v1 was released, or ask for the interface with getInterfaceSized.
 * - Zero is the old behaviour: a field an older side doesn't have reads as zero. The exception is a struct the host
 *   passes to a plugin's function, such as RSNoteJudged: it ends at its structSize, so compare that with
 *   RS_SIZE_THROUGH(Type, field) before reading a field appended after v1 was released.
 * - Set structSize to sizeof(Type) before passing a struct that has one. In one the host fills, or the first of a list
 *   it fills, more than 64 KiB counts as never set, and the call returns RSErr.
 * - Strings are borrowed for one call. Handles (RSMod, RSCtx) are opaque, and an RSCtx is valid only during
 *   the call that received it.
 * - Every function states the thread it runs on. One that takes an RSCtx is MainThread's, as are registerMod and
 *   prepareTap: on any other thread it does nothing, returns RSErr, 0 or NULL, and the log names it and the plugin.
 */
#ifndef RSMODS_PLUGIN_H
#define RSMODS_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

/* The calling convention is part of the ABI on Win32, so every function pointer names it. */
#ifdef _WIN32
#define RSCALL __cdecl
#else
#define RSCALL
#endif

#ifdef _WIN32
#define RS_EXPORT __declspec(dllexport)
#else
#define RS_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
#define RS_PLUGIN_EXPORT extern "C" RS_EXPORT
extern "C" {
#else
#define RS_PLUGIN_EXPORT RS_EXPORT
#endif

typedef struct RSMod_* RSMod; /* A mod the plugin registered */
typedef struct RSCtx_* RSCtx; /* Per-hook context, valid only during the call that received it */

/* UTF-8, not null-terminated. Frozen for good, so arrays of it are safe. */
typedef struct {
	const char* ptr;
	uint32_t len;
} RSStr;

/* String literals only. C++ can't use C's compound literals, so each language gets its own form. */
#ifdef __cplusplus
#define RS_STR(lit) (RSStr{ (lit), (uint32_t)(sizeof(lit) - 1) })
#else
#define RS_STR(lit) ((RSStr){ (lit), (uint32_t)(sizeof(lit) - 1) })
#endif

/* An enum may hold a value from newer headers that this side doesn't know. C++ only allows that with a fixed type. */
#ifdef __cplusplus
#define RS_INT32 : int32_t
#else
#define RS_INT32
#endif

typedef enum RS_INT32 {
	RSOk = 0,
	RSErr = 1
} RSResult;

/* What a plugin's function on an audio thread did with its buffer. */
typedef enum RS_INT32 {
	RSAudioFailed = -1,   /* Switches the mod off as faulted, as a crash there does */
	RSAudioUnchanged = 0,
	RSAudioChanged = 1
} RSAudioResult;

/* Every interface table starts with this. */
typedef struct {
	uint32_t structSize; /* Minor: grows as fields are appended */
	uint32_t version;    /* Major: the one requested */
} RSInterfaceHeader;

/* True when `table` (a pointer to interface table Type) is new enough to have `field`. */
#define RS_HAS_FIELD(Type, table, field) \
	((table) != NULL && (table)->hdr.structSize >= RS_SIZE_THROUGH(Type, field))

/* How large a Type has to be to hold `field`. */
#define RS_SIZE_THROUGH(Type, field) ((uint32_t)(offsetof(Type, field) + sizeof(((Type*)0)->field)))

typedef struct {
	uint32_t structSize;
	RSStr hostVersion; /* "RSMods 2.0.0.0", for logs only; never branch on it */
	/* Exactly this major of the named interface, or NULL. Any thread, from RSModsPluginMain on. One returned during
	 * RSModsPluginMain is recorded as required, so a host without it skips the plugin before loading it. */
	const RSInterfaceHeader* (RSCALL *getInterface)(RSStr name, uint32_t version);
	/* As getInterface, but never recorded: for an interface the plugin copes without, or a newer major it falls
	 * back from. Ask for the major it can't do without through getInterface. */
	const RSInterfaceHeader* (RSCALL *queryInterface)(RSStr name, uint32_t version);
	/* As getInterface, for a plugin that can't do without a field appended to the interface after its release: NULL
	 * when the host's table is smaller than minSize, RS_SIZE_THROUGH(Type, field). The size is recorded too. */
	const RSInterfaceHeader* (RSCALL *getInterfaceSized)(RSStr name, uint32_t version, uint32_t minSize);
} RSHost;

/* The plugin's single export, defined as:
 *     RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) { ... }
 * Fetch interfaces, register mods, return 1; return 0 to refuse loading, after logging why. Runs on MainThread
 * before any mod initializes, and may also run outside the game to dump settings, so it touches no game memory.
 */
#define RS_PLUGIN_MAIN_NAME "RSModsPluginMain"
typedef int32_t (RSCALL *RSPluginMainFn)(const RSHost* host);

#ifdef __cplusplus
}
#endif

#endif
