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
	/* Audio thread: must not allocate, lock, log or fail. Planar float in [-1, 1], edited in place. `active` is
	 * zero while the mod isn't Active: pass the audio through with the same delay. Returns nonzero if any sample
	 * changed. */
	int32_t (RSCALL *process)(void* self, uint32_t input, float* const* channels, uint32_t channelCount,
		uint32_t frames, int32_t active);
	/* Constant for an input, active or not: Rocksmith calibrates its input latency once per stream. */
	uint32_t (RSCALL *latencyFrames)(void* self, uint32_t input);
} RSInputProcessor;

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. `vt` and `self` must outlive the plugin, which is never unloaded. */
	RSResult (RSCALL *addProcessor)(RSCtx ctx, const RSInputProcessor* vt, void* self, int32_t order);
	/* Any thread. Whether the tap feeds `input`; -1 = any input. */
	int32_t (RSCALL *tapLive)(int32_t input);
} RSAudioV1;

#ifdef __cplusplus
}
#endif

#endif
