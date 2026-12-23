#pragma once

#include "MetronomeClickMixer.hpp"

// Mixes the metronome into the game's final output, through the hooks in GamePlayback.
//
// Wwise's Vorbis decoder tells which song frame goes into each slot of Wwise's output ring, and Wwise's output
// callback, which copies one slot per buffer to the audio device, is where the clicks are added.
namespace Metronome::AudioHook {
	// Must run before the game registers its codecs: early in startup, i.e. from OnInitialize.
	void Install(ClickMixer& mixer);

	// False until both the music decoder and the output callback are hooked.
	bool IsHooked();

	// MainThread: the game's chart timer, while a song plays. Song audio more than a second away from it isn't clicked
	// along to: while a song loads, the game sometimes plays its audio silently from another point, timer still at 0.
	void SetChartTime(float seconds);
	void ClearChartTime();
}
