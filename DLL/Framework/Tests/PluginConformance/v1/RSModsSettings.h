/* rsmods.settings v1: reading setting values, as ModContext::IsOn, Int and Value do, and saving a mod's own. */
#ifndef RSMODS_SETTINGS_H
#define RSMODS_SETTINGS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_SETTINGS_INTERFACE "rsmods.settings"
#define RS_SETTINGS_VERSION 1

typedef struct {
	RSInterfaceHeader hdr;
	/* The reads are for MainThread and take any declared key. Only the plugin's own are stable: a release may rename or
	 * drop one of core's, and a key nobody declares reads as 0 or an empty string. */
	int32_t (RSCALL *isOn)(RSCtx ctx, RSStr key);
	int32_t (RSCALL *getInt)(RSCtx ctx, RSStr key);
	/* The value as text, whatever its type. Copies at most cap bytes into buf and returns the full length, so a caller
	 * can size buf and ask again. */
	uint32_t (RSCALL *getString)(RSCtx ctx, RSStr key, char* buf, uint32_t cap);
	/* Any thread. Saves a setting `mod` itself declared, in its own section [Plugin.<mod's id>], to RSMods.ini in the
	 * background. `value` is what the file stores: "on" or "off", a whole number in the setting's range, one of its
	 * choices, a key's name, or one line of text without spaces at its ends. Reads return it from the next tick on, and
	 * the mods get onSettingsChanged then. Every call writes the file, so save when the player is done changing
	 * something, not on each frame of a drag. RSErr, with the reason in the log, when the host refuses. */
	RSResult (RSCALL *save)(RSMod mod, RSStr key, RSStr value);
} RSSettingsV1;

#ifdef __cplusplus
}
#endif

#endif
