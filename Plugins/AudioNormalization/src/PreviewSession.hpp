#pragma once

#include <string>

#include "PlaybackNormalizer.hpp"
#include "SongLibrary.hpp"

namespace AudioNorm {
	// The preview a song list is playing. MainThread only.
	class PreviewSession {
	public:
		PreviewSession(PlaybackNormalizer& playback, SongLibrary& library)
			: playback_(playback), library_(library) {}

		// Every tick in the menus, with the song whose preview the game played last. A preview starts when that changes.
		// True when this tick completes the preview's measurement.
		bool Update(const std::string& songKey, const GainRange& range);

		// The menus are gone, or the mod stops. Saves what was learned.
		void Leave();

		// Forgets the preview's level and measures it again.
		void Forget(const GainRange& range);

		// Whether there is one to tell about.
		[[nodiscard]] bool Any() const { return reading_.run != 0; }
		[[nodiscard]] bool Complete() const { return reading_.blocks >= kPreviewCompleteBlocks; }
		[[nodiscard]] const PreviewReading& Reading() const { return reading_; }

	private:
		void Start(const GainRange& range, bool alreadyPlaying);
		// Returns whether it completes the measurement.
		bool TakeReading(const PreviewReading& reading);
		void Save();

		PlaybackNormalizer& playback_;
		SongLibrary& library_;

		std::string songKey_;
		bool watching_ = false;
		std::uint32_t run_ = 0;
		PreviewReading reading_;
		bool unsaved_ = false;
	};
}
