/* rsmods.mods v1: registering mods and logging. Mirrors Framework::IMod. */
#ifndef RSMODS_MODS_H
#define RSMODS_MODS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_MODS_INTERFACE "rsmods.mods"
#define RS_MODS_VERSION 1

typedef enum RS_INT32 {
	RSPhaseLoading = 0, /* Still booting toward the main menu: game memory isn't safe to read freely */
	RSPhaseMenu = 1,
	RSPhaseSong = 2
} RSGamePhase;

typedef enum RS_INT32 {
	RSLogInfo = 0,
	RSLogWarning = 1,
	RSLogError = 2
} RSLogLevel;

/* RSErr marks the mod Faulted, under the same rules as in-tree mods. */
typedef RSResult (RSCALL *RSHookFn)(void* self, RSCtx ctx);

typedef struct {
	uint32_t structSize;
	/* Unique, 1 to 64 letters, digits, _ and -: logs, duplicate detection, the conflict tie-break and its ini section */
	RSStr id;
	int32_t priority;          /* Higher wins a claimed resource; ties go to the smaller id */
	const RSStr* claims;       /* ClaimsExclusive: losing any of these suppresses the mod */
	uint32_t claimCount;
	/* JSON array of setting declarations, each kept in the ini section Plugin.<id>; empty for none */
	RSStr settingsJson;

	/* Cheap and side-effect free; NULL = always enabled. 1 = enabled, 0 = disabled, -1 = failed, which faults the
	 * mod as RSErr from a hook does. */
	int32_t (RSCALL *isEnabled)(void* self, RSCtx ctx);

	/* Any may be NULL. All on MainThread. */
	RSHookFn onInitialize;
	RSHookFn onShutdown;
	RSHookFn onSettingsChanged;
	RSHookFn onEnabled;
	RSHookFn onDisabled;
	RSHookFn onTick;
	RSHookFn onMenuTick;
	RSHookFn onSongEnter;
	RSHookFn onSongTick;
	RSHookFn onSongExit;
	/* Once each time the mod becomes Active, just before its onTick: the game has reached its main menu. Later than
	 * the first RSPhaseMenu, which the dialogs before the main menu already have. A mod switched on after that gets it on
	 * its first tick, whichever screen is up. */
	RSHookFn onMainMenu;
} RSModDesc;

typedef struct {
	RSInterfaceHeader hdr;
	/* From RSModsPluginMain only. Copies `desc` and what it points to; `self` goes back to every hook.
	 * NULL when the id is taken or isn't a valid one, or the settings JSON is rejected; the host logs why. */
	RSMod (RSCALL *registerMod)(const RSModDesc* desc, void* self);
	/* Any thread, as information. A NULL mod logs for the plugin as a whole. */
	void (RSCALL *log)(RSMod mod, RSStr message);
	/* MainThread. */
	RSGamePhase (RSCALL *phase)(RSCtx ctx);
	/* MainThread: asks for a shorter wait before the next tick. */
	void (RSCALL *requestFastTick)(RSCtx ctx);
	/* Any thread, the same for the whole run. The plugin's own folder, where it may save data: an absolute UTF-8 path
	 * without a separator at its end. Copies at most cap bytes into buf and returns the full length, 0 for a NULL mod. */
	uint32_t (RSCALL *folder)(RSMod mod, char* buf, uint32_t cap);
	/* As log, at a level. One the host doesn't know is logged as information. */
	void (RSCALL *logAt)(RSMod mod, RSLogLevel level, RSStr message);
} RSModsV1;

#ifdef __cplusplus
}
#endif

#endif
