/* rsmods.detection v1: what the game's note detection hears, and moving its reference, so the player plays a chart in a
 * tuning other than its own. The host owns the one hook on the game's reference builder; a plugin never patches it
 * itself. */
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
	uint32_t structSize; /* Set by the plugin; the host fills only what fits */
	/* The MIDI note that sounds: 40 is the low E of a guitar in E Standard, 28 that of a bass. In a song it is the open
	 * string plus its tuning plus the fret, whatever the song's referenceHz. -1 while nothing sounds or detection isn't
	 * sure, as it may be for a moment after a pick. It follows single notes: a chord may give any of its notes, or none. */
	int32_t note;
	/* Another number every time a string is picked, which tells the same note played twice from one that rings on. 0 before
	 * the first. */
	uint32_t pick;
	float pickedAgo;     /* Seconds since that pick; 0 before the first */
} RSHeardNote;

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
	/* MainThread, in a song or outside one. What `player` plays now. It looks back half a second, so ask on every tick and
	 * request fast ticks: of several picks between two calls it counts the last. RSErr for an unknown player and while the
	 * game isn't listening to that one, as in Disconnected mode. */
	RSResult (RSCALL *heard)(RSCtx ctx, uint32_t player, RSHeardNote* out);
} RSDetectionV1;

#ifdef __cplusplus
}
#endif

#endif
