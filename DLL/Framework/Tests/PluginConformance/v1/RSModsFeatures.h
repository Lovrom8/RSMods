/* rsmods.features v1: holds RSMods' own features on or off while a plugin's mod runs. The player's settings stay as they
 * are, in RSMods.ini too. */
#ifndef RSMODS_FEATURES_H
#define RSMODS_FEATURES_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_FEATURES_INTERFACE "rsmods.features"
#define RS_FEATURES_VERSION 1

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from onEnabled or while the mod is Active. `key` is one of RSMods' on/off settings, as isOn in
	 * RSModsSettings.h takes it. Everything that reads it gets `on` from here on, and every mod's onSettingsChanged runs on
	 * the next tick. Holding it the same way again does nothing. The host releases it when the mod stops being Active.
	 *
	 * RSErr when another mod holds it the other way, when the player took it back, and for a setting that can't be held:
	 * one of a plugin, one that is read only as the game starts, or one that is there for the player's sake. */
	RSResult (RSCALL *hold)(RSCtx ctx, RSStr key, int32_t on);
	/* MainThread. RSErr when the mod doesn't hold it, as after the player took it back. */
	RSResult (RSCALL *release)(RSCtx ctx, RSStr key);
} RSFeaturesV1;

#ifdef __cplusplus
}
#endif

#endif
