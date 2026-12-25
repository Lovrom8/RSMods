/* rsmods.devices v1: lets a plugin stand between the game and Windows' sound devices, for a sound engine of its own. To
 * change what is heard, use rsmods.audio or rsmods.playback instead. */
#ifndef RSMODS_DEVICES_H
#define RSMODS_DEVICES_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_DEVICES_INTERFACE "rsmods.devices"
#define RS_DEVICES_VERSION 1

/* Append-only. */
typedef enum RS_INT32 {
	RSDevicesFailed = -1, /* Switches the mod off as faulted. The game gets `enumerator` */
	RSDevicesKeep = 0,    /* The game gets `enumerator` */
	RSDevicesReplace = 1  /* The game gets `*replacement` */
} RSDevicesAnswer;

/* The game's thread, each time the game asks Windows for its list of sound devices, which it does while it starts and may
 * do again. `enumerator` is the IMMDeviceEnumerator it would get: Windows' own, or RS_ASIO's when that is installed. It
 * isn't AddRef'd: AddRef it to keep it. For RSDevicesReplace, set `*replacement` to an IMMDeviceEnumerator holding one
 * reference for the game. The game goes on using it after the mod stops, so it has to keep working. May allocate, lock and
 * block; the game waits. Gets no RSCtx. */
typedef RSDevicesAnswer (RSCALL *RSDevicesFn)(void* user, void* enumerator, void** replacement);

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from onEnabled or while the mod is Active. `fn` is asked from here on, until the mod stops being Active.
	 * Call it from onEnabled, which is well before the game asks for the first time. `user` must outlive the plugin, which
	 * is never unloaded. Again from the same mod replaces its function. RSErr, with the reason in the log, when another mod
	 * replaces the devices already or when the game can't be hooked. */
	RSResult (RSCALL *replace)(RSCtx ctx, RSDevicesFn fn, void* user);
} RSDevicesV1;

#ifdef __cplusplus
}
#endif

#endif
