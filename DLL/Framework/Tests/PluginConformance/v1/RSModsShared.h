/* rsmods.shared v1: numbers one mod publishes for others to read, such as how far a pedal shifts the guitar. */
#ifndef RSMODS_SHARED_H
#define RSMODS_SHARED_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_SHARED_INTERFACE "rsmods.shared"
#define RS_SHARED_VERSION 1

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from onEnabled or while the mod is Active. Publishes `value` as `name` of this mod, in place of what it
	 * published under that name before. The host withdraws a mod's values when it stops being Active. RSErr for an empty
	 * name. What a value means and its unit are for its mod to document, and to keep. */
	RSResult (RSCALL *publish)(RSCtx ctx, RSStr name, double value);
	/* MainThread. What the mod with the id `mod` publishes as `name`; the reader needn't be Active. RSErr, with `*value`
	 * unchanged, while it publishes nothing by that name, as when the mod is off or not installed. Read it on every tick
	 * rather than once: mods start in no particular order. */
	RSResult (RSCALL *read)(RSCtx ctx, RSStr mod, RSStr name, double* value);
} RSSharedV1;

#ifdef __cplusplus
}
#endif

#endif
