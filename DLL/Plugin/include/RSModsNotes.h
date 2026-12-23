/* rsmods.notes v1: every note the game judges, as a hit or a miss. The host owns the one hook on the game's scoring; a
 * plugin never places it itself. */
#ifndef RSMODS_NOTES_H
#define RSMODS_NOTES_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_NOTES_INTERFACE "rsmods.notes"
#define RS_NOTES_VERSION 1

/* A chord is one note here. */
typedef struct {
	uint32_t structSize; /* Set by the host; fields are only appended */
	uint32_t player;     /* 0, or 1 for player 2 in split screen */
	int32_t hit;
	int32_t counted;     /* 0 for a note the game judges but leaves out of its hit and miss totals */
	float noteTime;      /* Where the chart has the note, in seconds of the song */
	float hitTime;       /* When the game registered a hit, in seconds of the song: below noteTime is early. 0 for a miss */
	int32_t string;      /* 0 is the lowest string; -1 for a chord */
	int32_t fret;        /* -1 for a chord */
	int32_t chord;       /* The chord's number in the arrangement; -1 for a single note */
} RSNoteJudged;

/* MainThread. `note` is valid only during the call. RSErr marks the mod Faulted, as from a hook. */
typedef RSResult (RSCALL *RSNoteJudgedFn)(void* user, RSCtx ctx, const RSNoteJudged* note);

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. While the mod is Active, `listener` gets the notes judged since the last tick, in order,
	 * before the mod's onTick and before its onSongExit. That is up to a tick late, so time a note by its hitTime;
	 * requestFastTick shortens the wait. `user` must outlive the plugin, which is never unloaded. RSErr when the
	 * game's scoring can't be hooked. */
	RSResult (RSCALL *addListener)(RSCtx ctx, RSNoteJudgedFn listener, void* user);
} RSNotesV1;

#ifdef __cplusplus
}
#endif

#endif
