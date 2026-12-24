/* rsmods.screen v1: fades of the whole picture. The game runs each one there and back by itself. */
#ifndef RSMODS_SCREEN_H
#define RSMODS_SCREEN_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_SCREEN_INTERFACE "rsmods.screen"
#define RS_SCREEN_VERSION 1

/* Append-only. */
typedef enum RS_INT32 {
	RSScreenSaturation = 0, /* One number: 1 is the usual colours, 0 is grey */
	RSScreenColor = 1       /* Red, green and blue: 1 is as usual, less takes that colour away, more adds it */
} RSScreenEffect;

typedef struct {
	uint32_t structSize; /* Set by the plugin */
	RSScreenEffect effect;
	float amount[3];
	float in;            /* Seconds to get there, to stay, and to come back: 0 or more, 60 at most together */
	float hold;
	float out;
} RSScreenFade;

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, while the mod is Active. RSErr while any mod's earlier fade of the same effect still runs, for numbers
	 * that aren't finite, and on a game whose picture can't be faded. A fade goes on when its mod stops. */
	RSResult (RSCALL *fade)(RSCtx ctx, const RSScreenFade* fade);
} RSScreenV1;

#ifdef __cplusplus
}
#endif

#endif
