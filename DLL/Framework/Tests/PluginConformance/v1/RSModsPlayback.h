/* rsmods.playback v1: what the game plays. A processor hears and edits the decoded music and the final mix, and the
 * song can be paused, restarted and wound back. The guitar input is rsmods.audio's.
 *
 * Nothing in a block says whether it is the song's. Its stream is as long as the chart (RSChartInfo) and stays within a
 * second of songTime, but both are only known about a tick after the song has started. To act on its first samples, take
 * the longest stream of the song so far, which is a guess. */
#ifndef RSMODS_PLAYBACK_H
#define RSMODS_PLAYBACK_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_PLAYBACK_INTERFACE "rsmods.playback"
#define RS_PLAYBACK_VERSION 1

typedef struct {
	uint32_t structSize;
	uint32_t sampleRate;
	uint32_t channelCount; /* 2 in the music; the audio device's in the mix, at most 8 */
	uint32_t frames;       /* At most 1024: the host splits a longer buffer into several calls */
	/* The music only; zero in the mix. */
	uint32_t stream;       /* Which stream the block is from. A later stream may reuse the number of one that ended */
	uint32_t position;     /* The block's first frame in the stream */
	uint32_t length;       /* The stream's length in frames */
	/* Which speaker each channel is for: Windows' SPEAKER_ bits, the lowest one first. 0 when the device doesn't say. */
	uint32_t channelMask;
	int32_t active;        /* 0 during the fade-out the processor asked for */
} RSPlaybackBlock;

/* Either function may be NULL. They run on two different audio threads and must not allocate, lock or log. Samples are
 * planar float with full scale at 1.0, edited in place. Each returns an RSAudioResult; after RSAudioFailed the game plays
 * its own block. Called while the mod is Active, and then for fadeOutMs; a last call may overlap onDisabled. */
typedef struct {
	uint32_t structSize;
	/* Wwise's render thread. Every stereo music stream as it is decoded, before the game's mixer: songs, their
	 * previews and ambience loops, never the guitar or menu sounds. */
	int32_t (RSCALL *music)(void* self, const RSPlaybackBlock* block, float* const* channels);
	/* The audio device's thread. Everything the player hears, guitar included, on its way to the device. */
	int32_t (RSCALL *mix)(void* self, const RSPlaybackBlock* block, float* const* channels);
	/* How long the calls go on once the mod has stopped being Active, with the block's `active` at 0, so that the sound can
	 * glide back to the game's own instead of jumping there with a click. At most 5000; 0 for none. What the functions use
	 * must then last beyond onDisabled. A song that is paused longer than this gets no fade-out, and neither does a mod that
	 * faulted. */
	uint32_t fadeOutMs;
} RSPlaybackProcessor;

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. `self` must outlive the plugin, which is never unloaded; `vt` is copied. Processors run in
	 * the order they were added. RSErr when the game's playback can't be hooked. */
	RSResult (RSCALL *addProcessor)(RSCtx ctx, const RSPlaybackProcessor* vt, void* self);
	/* MainThread, during a song. Pauses the song's audio, or resumes it. Pausing is for onEnabled and while the mod is
	 * Active: the host resumes the song when the mod that paused it stops being Active, and when the song ends, before
	 * onSongExit. RSErr otherwise, outside a song and when the game refuses. */
	RSResult (RSCALL *pauseSong)(RSCtx ctx, int32_t paused);
	/* MainThread, during a song. Plays it from the start. RSErr outside a song or when the game refuses. */
	RSResult (RSCALL *restartSong)(RSCtx ctx);
	/* MainThread, during a song. Where the song is, in seconds. For a moment after a seek it may still be the old place.
	 * RSErr outside a song or while it can't be read. */
	RSResult (RSCALL *songTime)(RSCtx ctx, float* seconds);
	/* MainThread, during a song in Learn a Song, while it isn't paused. Jumps back to `seconds`; below 0 is the start. RSErr
	 * for a place ahead of the song, in any other mode, or when the game refuses. */
	RSResult (RSCALL *seekSong)(RSCtx ctx, float seconds);
} RSPlaybackV1;

#ifdef __cplusplus
}
#endif

#endif
