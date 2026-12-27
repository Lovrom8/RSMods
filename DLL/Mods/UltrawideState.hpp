#pragma once

#include "../AspectRatio.hpp"

#include <atomic>
#include <unordered_map>
#include <utility>

// Render-side state of the ultrawide correction, shared by UltrawideMod and its draw-path helpers.
namespace UltrawideState {
	inline std::atomic<bool> active = false;   // The backbuffer differs from 16:9: corrections apply.
	inline std::atomic<bool> tall = false;

	// True while a Guitarcade minigame is being played or paused. Evaluated once
	// per frame in UltrawideMod's frame callback because the underlying GameState query is
	// a string comparison and the draw path reads this per draw.
	inline std::atomic<bool> inGuitarcade = false;
	inline std::atomic<bool> inVideoPlayer = false; // The video player composites at its own aspect.
	inline float clipXScale = 1.0f; // (16/9) / display aspect on a wide display.
	inline float clipYScale = 1.0f; // display aspect / (16/9) on a tall display.
	inline std::unordered_map<void*, std::pair<UINT, UINT>> renderTargetTextures; // Render thread only: every texture that has been a render target, with its size. Scene-aspect ones mark post-processing draws; off-aspect ones (text strips) mark 16:9 UI.
	// Render thread only. An empty source means the game renders at native size.
	inline AspectRatio::SceneSource sceneSource;
	inline bool backBufferValid = false;
	// Render thread only. The swap chain's backbuffer surface, kept for pointer comparison; never dereferenced or owned.
	inline const void* backBufferSurface = nullptr;
	inline UINT backBufferWidth = 0;
	inline UINT backBufferHeight = 0;
	inline bool renderTargetIsScene = false;
	inline UINT renderTargetWidth = 0;
	inline UINT renderTargetHeight = 0;
}
