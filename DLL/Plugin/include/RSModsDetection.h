/* rsmods.detection v1: moves note detection's reference, so the player plays a chart in a tuning other than its own.
 * The host owns the one hook on the game's reference builder; a plugin never patches it itself. */
#ifndef RSMODS_DETECTION_H
#define RSMODS_DETECTION_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_DETECTION_INTERFACE "rsmods.detection"
#define RS_DETECTION_VERSION 1

/* Player 1 and player 2. */
#define RS_DETECTION_PLAYERS 2

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from a mod that claims "tuning-controller" and is Active. Detection expects every note `cents`
	 * higher than the chart (negative: lower) for `player`, until set again. Applies to the arrangement already
	 * loaded within a tick and to every one after. The pre-song tuner takes its targets once, as it opens, so set
	 * the shift before then; an open tuner keeps its targets until it reopens. Player 2 follows player 1's shift
	 * until an arrangement load tells the two apart. The shifts go back to 0 when the mod stops being Active. RSErr
	 * for an unknown player, a mod without the claim or not Active, or a game build whose reference builder doesn't
	 * match. */
	RSResult (RSCALL *setShift)(RSCtx ctx, uint32_t player, int32_t cents);
	/* MainThread. The reference `player`'s current arrangement was built with, in Hz, before any shift: 440 at
	 * concert pitch. RSErr until a shift has been set and that player's reference read. Before then, rsmods.game's
	 * referenceHz is the authored one. */
	RSResult (RSCALL *authoredHz)(RSCtx ctx, uint32_t player, float* hz);
} RSDetectionV1;

#ifdef __cplusplus
}
#endif

#endif
