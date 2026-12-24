/* rsmods.chart v1: what the arrangement being played holds, as the game loaded it: its beats, sections, phrases, notes
 * and chords. Read-only. Times are in seconds of the song, as songTime in RSModsPlayback.h gives them. */
#ifndef RSMODS_CHART_H
#define RSMODS_CHART_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_CHART_INTERFACE "rsmods.chart"
#define RS_CHART_VERSION 1

typedef struct {
	uint32_t structSize; /* Set by the plugin; the host fills only what fits */
	uint32_t number;     /* Another one for every chart the host has read, so a plugin knows when to read again. Never 0 */
	float length;        /* Of the song */
	uint32_t shownNumber; /* Another one whenever what the player is shown changes; see `levels`. 0 while it isn't known */
} RSChartInfo;

/* In each list below, structSize is set by the plugin in the first element and is the distance between elements. Names
 * end in 0. */
typedef struct {
	uint32_t structSize;
	float time;
	int32_t measure;
	int32_t beat; /* Within the measure: 0 starts it */
} RSChartBeat;

typedef struct {
	uint32_t structSize;
	char name[36]; /* The game's own, such as "verse" or "chorus" */
	int32_t number; /* Which verse it is, from 1 */
	float start;
	float end;
} RSChartSection;

/* A phrase each time it is played: what Riff Repeater shows as one block. */
typedef struct {
	uint32_t structSize;
	char name[36];
	int32_t phrase; /* The same number for every time the same phrase is played */
	float start;
	float end;
	int32_t maxDifficulty; /* Its hardest level, from 0 */
} RSChartPhrase;

/* Append-only. Bits. */
typedef enum RS_INT32 {
	RSTechniqueHammerOn = 1 << 0,
	RSTechniquePullOff = 1 << 1,
	RSTechniqueSlide = 1 << 2,
	RSTechniqueUnpitchedSlide = 1 << 3,
	RSTechniqueBend = 1 << 4,
	RSTechniqueVibrato = 1 << 5,
	RSTechniqueTremolo = 1 << 6,
	RSTechniquePalmMute = 1 << 7,
	RSTechniqueMute = 1 << 8, /* A dead note, or a chord muted by the fretting hand */
	RSTechniqueHarmonic = 1 << 9,
	RSTechniquePinchHarmonic = 1 << 10,
	RSTechniqueTap = 1 << 11,
	RSTechniqueSlap = 1 << 12,
	RSTechniquePluck = 1 << 13,
	RSTechniqueAccent = 1 << 14
} RSTechnique;

/* A single note, or a chord as one note. */
typedef struct {
	uint32_t structSize;
	float time;
	float sustain;       /* How long it is held; 0 for a short note */
	int32_t string;      /* 0 is the lowest string; -1 for a chord */
	int32_t fret;        /* 0 is the open string; -1 for a chord */
	int32_t chord;       /* Into the chords, as in RSNoteJudged; -1 for a single note */
	int32_t phrase;      /* Into the phrases */
	uint32_t techniques; /* RSTechnique bits. A chord's are the whole chord's, not those of single strings */
	int32_t counted;     /* 0 for a note the game leaves out of its hit and miss totals */
} RSChartNote;

typedef struct {
	uint32_t structSize;
	char name[36];     /* Such as "Em7"; may be empty */
	int32_t frets[6];  /* Low string first; -1 for a string that isn't played */
} RSChartChord;

/* MainThread, during a song. `player` is 0, or 1 for player 2 in split screen. RSErr while there is no chart: outside a
 * song, until about a tick after it has loaded, and for a second player who isn't there. The host starts reading charts
 * when a plugin first asks for one, so that first time fails too: ask again on the next tick.
 *
 * A list fills up to `capacity` elements in order of time, the chords in order of their number, and sets `count` to how
 * many there are. */
typedef struct {
	RSInterfaceHeader hdr;
	RSResult (RSCALL *info)(RSCtx ctx, uint32_t player, RSChartInfo* out);
	RSResult (RSCALL *beats)(RSCtx ctx, uint32_t player, RSChartBeat* beats, uint32_t capacity, uint32_t* count);
	RSResult (RSCALL *sections)(RSCtx ctx, uint32_t player, RSChartSection* sections, uint32_t capacity, uint32_t* count);
	RSResult (RSCALL *phrases)(RSCtx ctx, uint32_t player, RSChartPhrase* phrases, uint32_t capacity, uint32_t* count);
	/* Every phrase at its hardest level. A player on a lower one is shown fewer. */
	RSResult (RSCALL *notes)(RSCtx ctx, uint32_t player, RSChartNote* notes, uint32_t capacity, uint32_t* count);
	RSResult (RSCALL *chords)(RSCtx ctx, uint32_t player, RSChartChord* chords, uint32_t capacity, uint32_t* count);
	/* The level the player has each phrase at now, in the order of the phrases; -1 for one the game shows nothing of. The
	 * game moves them during a song: dynamic difficulty and Riff Repeater do. RSErr while they aren't known. */
	RSResult (RSCALL *levels)(RSCtx ctx, uint32_t player, int32_t* levels, uint32_t capacity, uint32_t* count);
	/* The notes the player is shown: every phrase at its level now. RSErr as in `levels`. */
	RSResult (RSCALL *shownNotes)(RSCtx ctx, uint32_t player, RSChartNote* notes, uint32_t capacity, uint32_t* count);
} RSChartV1;

#ifdef __cplusplus
}
#endif

#endif
