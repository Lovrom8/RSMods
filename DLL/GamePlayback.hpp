#pragma once

#include <cstdint>
#include <optional>

#include "Framework/PlaybackChain.hpp"

// The one set of hooks on what the game plays: Wwise's Vorbis decoder, which every music stream comes out of, and
// Wwise's output callback, which copies the final mix to the audio device. Plugins' playback processors run in both
// (rsmods.playback), and then the metronome does.
//
// The decoder path (Vorbis file-source factory, the decoder's output function and its output layout) was found by
// Cheesewizard for RSModsPlus' Speaker Mode (DLL/Audio/SongShift/WwiseMusicHook.cpp,
// https://github.com/Cheesewizard/RSModsPlus); this is a separate implementation. Menu sound effects come through
// Wwise's bank-source factory instead and are never touched.
namespace GamePlayback {
	// A stereo block a music stream's decoder just filled.
	struct DecodedBlock {
		std::uint32_t positionStart = 0; // Absolute frame of the block in the stream.
		std::uint32_t totalFrames = 0;
		std::uint32_t sampleRate = 0;
		std::optional<std::uint32_t> ringSlot; // The slot of Wwise's output ring it is being rendered into.
	};

	// A buffer of the final mix, about to go to the audio device.
	struct OutputBlock {
		void* samples = nullptr; // Interleaved.
		std::optional<Framework::SampleFormat> format; // Empty for one no mod can edit.
		std::uint32_t channels = 0;
		std::uint32_t frameCount = 0;
		std::uint32_t sampleRate = 0;
		std::uint32_t ringSlot = 0; // The slot it was copied from.
	};

	// Both run on audio threads: no locks, allocations or logging.
	struct Listener {
		void (*decoded)(const DecodedBlock& block) = nullptr;
		void (*output)(const OutputBlock& block) = nullptr;
	};

	// MainThread. Must first run before the game registers its codecs: early in startup, i.e. from OnInitialize.
	// Returns whether the game's codec registration and output callback are hooked.
	bool Install();

	// MainThread. RSMods' own listener, the metronome; plugins go through Framework::Playback().
	void Listen(const Listener& listener);

	// False until the music decoder is hooked too, which happens when the game creates its first one.
	bool IsHooked();

	// MainThread. The song that is playing. Each returns whether the game took it.
	bool PauseSong(bool paused);
	bool RestartSong();

	// MainThread. Seconds into the song; nullopt while it can't be read.
	std::optional<float> SongTime();

	// MainThread. Moves the song to `seconds`, in Learn a Song only: a run in another mode is scored as one pass.
	bool SeekSong(float seconds);

	// MainThread. Logs what the hooks reported since the last call; the audio threads can't log.
	void LogStatus();
}
