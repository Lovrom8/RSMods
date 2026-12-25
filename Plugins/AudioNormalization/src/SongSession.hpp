#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "PlaybackNormalizer.hpp"
#include "SongLibrary.hpp"

namespace AudioNorm {
	// How much the game's mixer turns this song up or down. Its volume in the song's sound bank and the player's mixer
	// settings both count, and neither shows in the decoded music. The final mix has the guitar in it too, so of all the
	// differences between the two it goes by one of the smallest.
	class MixerGain {
	public:
		void Add(float gainDb);

		[[nodiscard]] bool Known() const { return !samples_.empty(); }

		// Enough samples to save a measurement by.
		[[nodiscard]] bool Reliable() const { return samples_.size() >= 4; }

		[[nodiscard]] float Db() const;

	private:
		std::vector<float> samples_;
	};

	// One song being played: its measured loudness and the gain that follows from it. MainThread only.
	class SongSession {
	public:
		SongSession(PlaybackNormalizer& playback, SongLibrary& library)
			: playback_(playback), library_(library) {}

		// A song is loading; Start follows once its key is known.
		void Enter();
		// Ends the last song first, when there is one: Nonstop Play goes on without a menu between.
		void Start(const std::string& songKey, const GainRange& range);

		// Every tick of the song. True when this one completes the measurement.
		bool Update(const GainRange& range);

		// The settings changed.
		void SetRange(const GainRange& range);

		// Saves what was learned since the last time.
		void Leave();

		// Moves the gain by `db` and keeps it there for this song. False when the range allows no more.
		bool Nudge(float db, const GainRange& range);

		// Forgets the song's level, to measure it from the start.
		void Forget();

		[[nodiscard]] bool Playing() const { return !songKey_.empty(); }
		[[nodiscard]] const std::string& SongKey() const { return songKey_; }

		// Nothing left to measure.
		[[nodiscard]] bool Complete() const { return levels_.songPercent >= 100; }
		[[nodiscard]] std::uint32_t Percent() const { return levels_.songPercent; }
		[[nodiscard]] float Lufs() const { return levels_.songLufs; }
		[[nodiscard]] float GainDb() const { return gainDb_; }
		[[nodiscard]] const MixerGain& Mixer() const { return mixer_; }

		// Which streams the measurement comes from, for the log.
		[[nodiscard]] std::string Sources() const;

	private:
		void Measure(bool rightAfterAnother);
		void CompareWithMix(const SongReading& reading);
		[[nodiscard]] float MeasuredLufs(const SongReading& reading) const;
		// Takes in what this playthrough measured. False while there is nothing to go by.
		bool TakeReading(const SongReading& reading);
		void Keep();
		[[nodiscard]] float GainFor(const GainRange& range) const;

		PlaybackNormalizer& playback_;
		SongLibrary& library_;

		std::string songKey_;
		SongLevels levels_;
		float gainDb_ = 0.0f;
		std::uint32_t updatedMs_ = 0;

		// What was known when the song started: a playthrough counts once it has heard more.
		std::uint32_t knownPercent_ = 0;
		float knownLufs_ = 0.0f;
		std::uint32_t keptPercent_ = 0;

		// The measurement of this playthrough.
		std::uint32_t run_ = 0;
		std::uint32_t activeBlocks_ = 0;
		std::uint32_t heardPercent_ = 0;
		std::uint32_t comparedBlocks_ = 0;
		MixerGain mixer_;
	};
}
