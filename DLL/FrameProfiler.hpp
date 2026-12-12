#pragma once

// Finds what the game is doing during FPS dips. Samples the render thread about every millisecond and
// remembers which frame each sample landed in; a frame much longer than the recent average is a dip, and its
// samples get their own histograms. Writes RSMods_profile_frames.txt next to the game every 10 seconds, with
// Rocksmith2014+0xRVA addresses.
//
// Debug builds only, and only when RSMods_frame_profiling.txt exists next to the game: the sampler suspends the
// render thread a thousand times a second.
namespace FrameProfiler {
#ifdef _DEBUG
	// Call once per EndScene from the render thread. Starts the sampler on the first call.
	void OnFrame();
#else
	inline void OnFrame() {}
#endif
}
