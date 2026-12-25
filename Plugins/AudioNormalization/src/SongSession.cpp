#include "SongSession.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace AudioNorm {
	namespace {
		// In 100 ms blocks of music.
		constexpr std::uint32_t kBlocksToGuide = 12;
		constexpr std::uint32_t kBlocksToKeep = 80;
		constexpr std::uint32_t kBlocksBetweenSamples = 5;

		constexpr std::uint32_t kCompletePercent = 90;
		constexpr std::uint32_t kKeepEveryPercent = 10;

		// Until half the song is heard its loud parts may still be to come, so boosts stay small.
		constexpr std::uint32_t kFullBoostPercent = 50;
		constexpr float kEarlyBoostDb = 5.0f;

		constexpr float kCutPerSecond = 5.0f;
		constexpr float kBoostPerSecond = 1.5f;

		// How much louder than its saved level a song may turn out before that level stops counting.
		constexpr float kLouderThanKnownDb = 2.5f;

		constexpr float kQuietestComparedLufs = -45.0f;
	}

	void MixerGain::Add(float gainDb) {
		const bool plausible = gainDb >= -30.0f && gainDb <= 20.0f;
		if (plausible && samples_.size() < 40)
			samples_.push_back(gainDb);
	}

	float MixerGain::Db() const {
		if (samples_.empty())
			return 0.0f;

		std::vector<float> sorted = samples_;
		const std::size_t low = sorted.size() / 5;
		std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(low), sorted.end());
		return sorted[low];
	}

	void SongSession::Enter() {
		songKey_.clear();
		levels_ = {};
		gainDb_ = 0.0f;
		playback_.SetMode(Mode::Song);
		Measure(false);
	}

	void SongSession::Measure(bool rightAfterAnother) {
		run_ = playback_.MeasureSong(gainDb_, rightAfterAnother);
		activeBlocks_ = 0;
		heardPercent_ = 0;
		comparedBlocks_ = 0;
		mixer_ = {};
		updatedMs_ = playback_.PlayedMs();
	}

	void SongSession::Start(const std::string& songKey, const GainRange& range) {
		const bool rightAfterAnother = Playing();
		Leave();

		songKey_ = songKey;
		levels_ = library_.Find(songKey);
		knownPercent_ = levels_.songPercent;
		knownLufs_ = levels_.songLufs;
		keptPercent_ = levels_.songPercent;

		if (knownPercent_ > 0) {
			gainDb_ = GainFor(range);
		}
		else {
			// A loud preview says the song is loud as well, so it starts turned down rather than at full level.
			const bool loudPreview = levels_.previewBlocks >= 25 && levels_.previewLufs > -22.0f;
			gainDb_ = loudPreview ? std::min(range.GainFor(levels_.previewLufs + 5.0f), 0.0f) : 0.0f;
			levels_.songLufs = range.targetLufs;
		}

		playback_.SetMode(Mode::Song);
		Measure(rightAfterAnother);
	}

	float SongSession::GainFor(const GainRange& range) const {
		GainRange allowed = range;
		if (levels_.songPercent < kFullBoostPercent)
			allowed.maxBoostDb = std::min(allowed.maxBoostDb, kEarlyBoostDb);

		return allowed.GainFor(levels_.songLufs - levels_.trimDb);
	}

	void SongSession::CompareWithMix(const SongReading& reading) {
		const MixReading& mix = playback_.ReadMix();
		const bool bothReady = mix.run == run_ && reading.hasSecond;
		const bool bothAudible = mix.secondLufs > kQuietestComparedLufs && reading.secondLufs > kQuietestComparedLufs;
		if (!bothReady || !bothAudible || reading.activeBlocks < comparedBlocks_ + kBlocksBetweenSamples)
			return;

		mixer_.Add(mix.secondLufs - reading.secondLufs);
		comparedBlocks_ = reading.activeBlocks;
	}

	float SongSession::MeasuredLufs(const SongReading& reading) const {
		return std::clamp(reading.lufs + mixer_.Db(), -50.0f, 0.0f);
	}

	bool SongSession::TakeReading(const SongReading& reading) {
		const float measured = MeasuredLufs(reading);
		const bool complete = reading.heardPercent >= kCompletePercent && mixer_.Reliable();
		const bool heardMore = reading.heardPercent > knownPercent_ && mixer_.Reliable();
		const bool nothingKnown = knownPercent_ == 0;

		if (complete || heardMore || (nothingKnown && mixer_.Known())) {
			levels_.songLufs = measured;
			levels_.songPercent = complete ? 100 : std::clamp(reading.heardPercent, 1u, 99u);
			return true;
		}
		if (nothingKnown)
			return false;

		const bool farLouder = mixer_.Reliable() && measured > knownLufs_ + kLouderThanKnownDb;
		levels_.songLufs = farLouder ? measured : knownLufs_;
		return true;
	}

	bool SongSession::Update(const GainRange& range) {
		const std::uint32_t now = playback_.PlayedMs();
		const float seconds = std::min(static_cast<float>(now - updatedMs_) / 1000.0f, 0.5f);
		updatedMs_ = now;

		const SongReading& reading = playback_.ReadSong();
		const bool goesOn = reading.activeBlocks > activeBlocks_ || reading.heardPercent > heardPercent_;
		const bool enough = reading.run == run_ && reading.activeBlocks >= kBlocksToGuide;
		if (!Playing() || Complete() || !goesOn || !enough)
			return false;

		activeBlocks_ = reading.activeBlocks;
		heardPercent_ = reading.heardPercent;
		CompareWithMix(reading);
		if (!TakeReading(reading))
			return false;

		const float wanted = GainFor(range);
		gainDb_ += std::clamp(wanted - gainDb_, -kCutPerSecond * seconds, kBoostPerSecond * seconds);
		if (Complete())
			gainDb_ = wanted;
		playback_.SetSongGain(gainDb_);

		const bool worthKeeping = levels_.songPercent >= keptPercent_ + kKeepEveryPercent && mixer_.Reliable()
			&& reading.activeBlocks >= kBlocksToKeep;
		if (Complete() || worthKeeping)
			Keep();

		return Complete();
	}

	void SongSession::SetRange(const GainRange& range) {
		if (!Playing() || Percent() == 0)
			return;

		gainDb_ = GainFor(range);
		playback_.SetSongGain(gainDb_);
	}

	// The preview's level belongs to the library's entry, which may have moved on since the song started.
	void SongSession::Keep() {
		SongLevels kept = library_.Find(songKey_);
		kept.songPercent = levels_.songPercent;
		kept.songLufs = levels_.songLufs;
		kept.trimDb = levels_.trimDb;
		library_.Set(songKey_, kept);
		library_.Save();
		keptPercent_ = levels_.songPercent;
	}

	void SongSession::Leave() {
		const bool worthKeeping = levels_.songPercent > keptPercent_ && mixer_.Reliable() && activeBlocks_ >= kBlocksToKeep;
		if (Playing() && worthKeeping)
			Keep();

		songKey_.clear();
		levels_ = {};
		gainDb_ = 0.0f;
	}

	bool SongSession::Nudge(float db, const GainRange& range) {
		const float before = gainDb_;
		gainDb_ = std::clamp(gainDb_ + db, -range.maxCutDb, range.maxBoostDb);
		levels_.trimDb = std::clamp(gainDb_ - (range.targetLufs - levels_.songLufs), -36.0f, 36.0f);
		levels_.songPercent = 100;

		playback_.SetSongGain(gainDb_);
		Keep();
		return std::abs(gainDb_ - before) > 0.01f;
	}

	void SongSession::Forget() {
		SongLevels kept = library_.Find(songKey_);
		kept.songPercent = 0;
		kept.trimDb = 0.0f;
		library_.Set(songKey_, kept);
		library_.Save();

		levels_ = kept;
		knownPercent_ = 0;
		keptPercent_ = 0;
		gainDb_ = 0.0f;
		Measure(false);
	}

	std::string SongSession::Sources() const {
		const SongReading& song = playback_.ReadSong();
		if (song.run != run_)
			return "no song stream heard";

		const MixReading& mix = playback_.ReadMix();
		return std::format("song stream of {} s at {} Hz, longest other {} s, played at {} Hz on {} channels ({:#x}) in blocks of {}",
			song.seconds, song.sampleRate, song.otherSeconds, mix.sampleRate, mix.channelCount, mix.channelMask, mix.frames);
	}
}
