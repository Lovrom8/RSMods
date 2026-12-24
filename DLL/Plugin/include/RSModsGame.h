/* rsmods.game v1: which game build runs, which screen is up and what is playing. Read-only: the host reads the game
 * once per tick on MainThread and these return that reading, so a plugin may ask on every tick. */
#ifndef RSMODS_GAME_H
#define RSMODS_GAME_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_GAME_INTERFACE "rsmods.game"
#define RS_GAME_VERSION 1

/* Append-only. The exact executables RSMods knows; one build's game addresses mean nothing in another. */
typedef enum RS_INT32 {
	RSBuildUnknown = 0,
	RSBuildSeptember2022 = 1,      /* Rocksmith 2014 Remastered on Steam */
	RSBuildLearnAndPlayDec2024 = 2 /* The Learn & Play edition, relocated at load */
} RSGameBuild;

/* Append-only. Groups of screens, never the game's own menu names. */
typedef enum RS_INT32 {
	RSModeOther = 0,       /* Main menus, settings, the store: anything below */
	RSModeLearnASong = 1,  /* Riff Repeater included */
	RSModeScoreAttack = 2,
	RSModeNonstopPlay = 3,
	RSModeLessons = 4,
	RSModeGuitarcade = 5,
	RSModeSession = 6,
	RSModeTuner = 7,       /* A tuner that isn't a song's own */
	RSModeSongTuner = 8,   /* The tuner before a song, whose targets are the song's tuning */
	RSModeScoreScreen = 9,
	RSModeCalibration = 10
} RSGameMode;

typedef enum RS_INT32 {
	RSPathUnknown = 0,
	RSPathLead = 1,
	RSPathRhythm = 2,
	RSPathBass = 3
} RSPath;

typedef struct {
	uint32_t structSize;   /* Set by the plugin; the host fills only what fits */
	RSGameMode mode;
	int32_t paused;        /* A pause menu or Riff Repeater's settings are up over a song */
	int32_t multiplayer;
	RSStr songKey;         /* The song that is playing, or the one whose preview a song list played last. Empty before
	                        * the first. Borrowed until the next tick */
} RSGameState;

typedef struct {
	uint32_t structSize;   /* Set by the plugin; the host fills only what fits */
	RSStr songKey;         /* Borrowed until the next tick */
	RSPath path;
	int8_t tuning[6];      /* Semitones from E Standard, low string first; bass uses the first four */
	float referenceHz;     /* What note detection takes for A: 440 at concert pitch, about 220 on a bass an octave down.
	                        * 0 while unknown: until detection starts, and throughout Disconnected mode */
} RSSongInfo;

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread. RSErr while the game is still loading. */
	RSResult (RSCALL *state)(RSCtx ctx, RSGameState* out);
	/* MainThread. A song is loaded, its tuner is up, or it is loading after its tuner, which still gives the tuner's
	 * reading. RSErr otherwise, or while the song can't be read yet: ask again next tick. */
	RSResult (RSCALL *song)(RSCtx ctx, RSSongInfo* out);
	/* Any thread, from RSModsPluginMain on. The same answer for the whole run. RSBuildUnknown for any other
	 * executable, and outside the game, when the settings are dumped: a plugin with game addresses of its own must
	 * leave the game alone then. */
	RSGameBuild (RSCALL *build)(void);
} RSGameV1;

#ifdef __cplusplus
}
#endif

#endif
