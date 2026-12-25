/* rsmods.audio v1: guitar input processors. Mirrors Framework::AudioBinder and IInputProcessor. */
#ifndef RSMODS_AUDIO_H
#define RSMODS_AUDIO_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_AUDIO_INTERFACE "rsmods.audio"
#define RS_AUDIO_VERSION 1

/* Capture streams, by player. Each has its own format, latency and audio thread, and one can be prepared while
 * another processes, so a processor keeps its state per input. */
#define RS_MAX_AUDIO_INPUTS 2

typedef struct {
	uint32_t structSize;
	uint32_t sampleRate;
	uint32_t channelCount;
	uint32_t maxFrames; /* Largest buffer process is handed */
} RSCaptureFormat;

typedef struct {
	uint32_t structSize;
	/* Off that input's audio thread, before its first process and again when its format changes. Allocate here. */
	RSResult (RSCALL *prepare)(void* self, uint32_t input, const RSCaptureFormat* fmt);
	/* Audio thread: must not allocate, lock or log. Planar float in [-1, 1], edited in place. `active` is zero while
	 * the mod isn't Active: pass the audio through with the same delay. Returns an RSAudioResult. After RSAudioFailed
	 * the game still gets the buffer as it was left. */
	int32_t (RSCALL *process)(void* self, uint32_t input, float* const* channels, uint32_t channelCount,
		uint32_t frames, int32_t active);
	/* Constant for an input, active or not: Rocksmith calibrates its input latency once per stream. */
	uint32_t (RSCALL *latencyFrames)(void* self, uint32_t input);
} RSInputProcessor;

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. `vt` and `self` must outlive the plugin, which is never unloaded. RSErr once an input is
	 * prepared, since the latency Rocksmith calibrated can't change any more. */
	RSResult (RSCALL *addProcessor)(RSCtx ctx, const RSInputProcessor* vt, void* self, int32_t order);
	/* Any thread. Whether the tap feeds `input`; -1 = any input. */
	int32_t (RSCALL *tapLive)(int32_t input);

	/* The tap feeds each captured buffer through the chain. RSMods has one, so a plugin needs its own only to read the
	 * guitar another way. Only a mod that claims "audio-input-tap" may be one, so no input has two, and it takes over from
	 * RSMods'. `mod` is the handle registerMod returned, since the tap runs on threads that have no RSCtx. A tap serialises
	 * its own prepare and release of one input. */

	/* MainThread, while `mod` is Active. Opens `input`'s stream, or re-prepares an open one for a new format, and
	 * stores the chain's total latency in frames, constant until the stream is released. RSErr when `mod` doesn't
	 * claim "audio-input-tap" or isn't Active, or the input or format is unusable; the input is then closed. */
	RSResult (RSCALL *prepareTap)(RSMod mod, uint32_t input, const RSCaptureFormat* fmt, uint32_t* latencyFrames);
	/* `input`'s audio thread: never allocates, locks, logs or fails. Planar float in [-1, 1], `channelCount` as
	 * prepared, edited in place; `frames` may exceed maxFrames. Returns nonzero if any sample changed; zero, with
	 * the buffer untouched, while `mod` doesn't hold the input or the channel count differs. */
	int32_t (RSCALL *processTap)(RSMod mod, uint32_t input, float* const* channels, uint32_t channelCount,
		uint32_t frames);
	/* Any thread but `input`'s audio thread. Closes `input`'s stream, after any processTap in flight returns.
	 * Nothing happens if `mod` doesn't hold it. The host also releases a mod's inputs when it stops being Active. */
	void (RSCALL *releaseTap)(RSMod mod, uint32_t input);
} RSAudioV1;

#ifdef __cplusplus
}
#endif

#endif
