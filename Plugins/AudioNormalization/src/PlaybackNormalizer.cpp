#include "PlaybackNormalizer.hpp"

namespace AudioNorm {
	namespace {
		// A stream that hasn't been decoded for this long has stopped.
		constexpr std::uint32_t kStoppedMs = 350;

		// How far apart a stream's start and MainThread's notice of it can be, whichever comes first.
		constexpr std::uint32_t kNoticeMs = 500;

		// The last preview's fade-out is still in the mix for this long.
		constexpr double kPreviewHoldSeconds = 0.18;

		constexpr std::uint32_t kPreviewMinBlocks = 2 * PreviewMeter::kBlocksPerSecond;
		constexpr double kPreviewNeededPart = 0.65;

		// Too short to be a song: a menu's or a venue's ambience.
		constexpr std::uint32_t kMinSongSeconds = 20;

		// How fast the mix returns to its own level after a preview, in dB per second.
		constexpr double kPreviewReleaseRate = 30.0;

		constexpr double kLimiterThreshold = 0.8912509381337456;

		double Limit(double sample) {
			const double magnitude = std::abs(sample);
			if (magnitude <= kLimiterThreshold)
				return sample;

			constexpr double headroom = 1.0 - kLimiterThreshold;
			const double limited = kLimiterThreshold + headroom * std::tanh((magnitude - kLimiterThreshold) / headroom);
			return std::copysign(limited, sample);
		}

		std::uint32_t NeededBlocks(const RSPlaybackBlock& block) {
			const double seconds = static_cast<double>(block.length) / block.sampleRate;
			const auto part = static_cast<std::uint32_t>(std::lround(seconds * kPreviewNeededPart * PreviewMeter::kBlocksPerSecond));
			return std::clamp(part, kPreviewMinBlocks, kPreviewCompleteBlocks);
		}
	}

	bool SmoothGain::Apply(double gainDb, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
		std::uint32_t sampleRate) {
		limiterDb_ = 0.0f;
		const double target = DbToLinear(gainDb);
		if (std::abs(target - 1.0) < 0.001 && std::abs(linear_ - 1.0) < 0.001) {
			linear_ = 1.0;
			return false;
		}

		const double glide = 1.0 - std::exp(-1.0 / (glideSeconds_ * sampleRate));
		double leastPassed = 1.0;
		for (std::uint32_t frame = 0; frame < frames; ++frame) {
			linear_ += (target - linear_) * glide;

			for (std::uint32_t channel = 0; channel < channelCount; ++channel) {
				const double wanted = channels[channel][frame] * linear_;
				const double limited = Limit(wanted);
				if (limited != wanted)
					leastPassed = std::min(leastPassed, limited / wanted);
				channels[channel][frame] = static_cast<float>(limited);
			}
		}

		limiterDb_ = static_cast<float>(-LinearToDb(leastPassed));
		return true;
	}

	// --- MainThread ---

	void PlaybackNormalizer::Send() {
		musicOrders_.Write(orders_);
		mixOrders_.Write(orders_);
	}

	void PlaybackNormalizer::SetMode(Mode mode) {
		orders_.mode = mode;
		Send();
	}

	void PlaybackNormalizer::SetSongGain(float gainDb) {
		orders_.songGainDb = gainDb;
		Send();
	}

	std::uint32_t PlaybackNormalizer::MeasureSong(float gainDb, bool rightAfterAnother) {
		++orders_.songRun;
		orders_.songGainDb = gainDb;
		orders_.rightAfterAnother = rightAfterAnother;
		Send();
		return orders_.songRun;
	}

	void PlaybackNormalizer::SetPreviewRange(const GainRange& range) {
		orders_.previewRange = range;
		Send();
	}

	std::uint32_t PlaybackNormalizer::StartPreview(PreviewPlan plan) {
		plan.run = orders_.preview.run + 1;
		orders_.preview = plan;
		Send();
		return plan.run;
	}

	// --- The music's thread ---

	bool PlaybackNormalizer::ProcessMusic(const RSPlaybackBlock& block, float* const* channels) {
		const Orders& orders = musicOrders_.Read();
		Stream& stream = Track(block);

		if (block.active && orders.mode == Mode::Song && IsTheSong(orders, stream, block))
			return LevelSong(orders, stream, block, channels);

		if (block.active && orders.mode == Mode::Previews)
			FollowPreview(orders.preview, stream, block);
		return LevelOther(orders, stream, block, channels);
	}

	// The entry for the block's stream. It starts when that stream wasn't playing a moment ago, or goes back: the next
	// stream may get the number, and even the length, of one that just ended. The game may also give a stream another
	// number after a jump, so one of the same length passes on its gain.
	PlaybackNormalizer::Stream& PlaybackNormalizer::Track(const RSPlaybackBlock& block) {
		const std::uint32_t now = PlayedMs();
		Stream* entry = nullptr;
		Stream* oldest = &streams_[0];
		const Stream* sameLength = nullptr;
		for (Stream& stream : streams_) {
			if (stream.inUse && stream.length == block.length) {
				if (stream.id == block.stream)
					entry = &stream;
				if (!sameLength || now - stream.lastMs < now - sameLength->lastMs)
					sameLength = &stream;
			}

			const bool older = oldest->inUse && (!stream.inUse || now - stream.lastMs > now - oldest->lastMs);
			if (older)
				oldest = &stream;
		}

		if (!entry) {
			const Stream before = sameLength ? *sameLength : Stream{};
			entry = oldest;
			*entry = before;
			entry->inUse = false;
		}

		const bool goesOn = entry->inUse && now - entry->lastMs < kStoppedMs && block.position >= entry->position;
		entry->id = block.stream;
		entry->length = block.length;
		entry->position = block.position;
		entry->lastMs = now;
		entry->inUse = true;
		entry->starts = !goesOn;
		if (entry->starts)
			entry->startedMs = now;
		return *entry;
	}

	// Ambience comes through the same decoder, so the song is the longest stream since the measurement began.
	bool PlaybackNormalizer::IsTheSong(const Orders& orders, const Stream& stream, const RSPlaybackBlock& block) {
		if (orders.songRun != songRun_) {
			songRun_ = orders.songRun;
			songRunMs_ = PlayedMs();
			songLength_ = 0;
			otherSeconds_ = 0;
		}

		const std::uint32_t streamAge = PlayedMs() - stream.startedMs;
		const std::uint32_t runAge = PlayedMs() - songRunMs_;
		const bool lastSong = orders.rightAfterAnother && streamAge > runAge + kNoticeMs;
		if (lastSong || block.length / block.sampleRate < kMinSongSeconds)
			return false;

		if (block.length > songLength_) {
			songLength_ = block.length;
			songMeter_.Reset();
			songSecond_.Reset();
		}

		return block.length == songLength_;
	}

	bool PlaybackNormalizer::LevelSong(const Orders& orders, Stream& stream, const RSPlaybackBlock& block, float* const* channels) {
		songMeter_.Feed(channels[0], channels[1], block.frames, block.sampleRate, block.position, block.length);

		stream.songRun = songRun_;
		stream.gainDb = orders.songGainDb;
		const bool changed = ApplyGain(stream, block, channels);
		songGainDb_.store(stream.gain.GainDb(), std::memory_order_relaxed);
		songLimiterDb_.store(stream.gain.LimiterDb(), std::memory_order_relaxed);

		// The mix was silent during a pause, so a second from both sides of it would compare different sound.
		if (stream.starts)
			songSecond_.Reset();
		songSecond_.Feed(channels[0], channels[1], block.frames, block.sampleRate);
		PublishSong(block);
		return changed;
	}

	// The last song keeps its gain while the game fades it out. Ambience that was taken for the song, until the song
	// itself started, gets its own volume back, and so does everything once the mod is off.
	bool PlaybackNormalizer::LevelOther(const Orders& orders, Stream& stream, const RSPlaybackBlock& block, float* const* channels) {
		const bool wasMistaken = orders.mode == Mode::Song && stream.songRun == songRun_;
		if (!block.active || wasMistaken)
			stream.gainDb = 0.0f;
		if (orders.mode == Mode::Song)
			otherSeconds_ = std::max(otherSeconds_, block.length / block.sampleRate);

		return ApplyGain(stream, block, channels);
	}

	// Glides to the stream's gain, except from its very beginning. Later it may have been playing without the gain.
	bool PlaybackNormalizer::ApplyGain(Stream& stream, const RSPlaybackBlock& block, float* const* channels) {
		const bool begins = stream.starts && block.position < block.sampleRate;
		if (begins)
			stream.gain.Snap(stream.gainDb);

		return stream.gain.Apply(stream.gainDb, channels, 2, block.frames, block.sampleRate);
	}

	void PlaybackNormalizer::PublishSong(const RSPlaybackBlock& block) {
		SongReading reading;
		reading.run = songRun_;
		reading.activeBlocks = songMeter_.ActiveBlocks();
		reading.heardPercent = songMeter_.HeardPercent();
		reading.lufs = songMeter_.Lufs();
		reading.integratedLufs = songMeter_.IntegratedLufs();
		reading.loudPartsLufs = songMeter_.LoudPartsLufs();
		reading.hasSecond = songSecond_.Ready();
		reading.secondLufs = songSecond_.Lufs();
		reading.sampleRate = block.sampleRate;
		reading.seconds = block.length / block.sampleRate;
		reading.otherSeconds = otherSeconds_;
		songReading_.Write(reading);
	}

	// A preview is the stream that starts when a song list moves to another song. Its length tells it from other music
	// afterwards, so playing it again carries on where it left off.
	void PlaybackNormalizer::FollowPreview(const PreviewPlan& plan, const Stream& stream, const RSPlaybackBlock& block) {
		if (plan.run != planSeen_) {
			planSeen_ = plan.run;
			planSeenMs_ = PlayedMs();
		}

		const bool starts = IsPlannedPreview(plan, stream, block);
		if (starts) {
			previewLength_ = block.length;
			previewStartedMs_ = stream.startedMs;
			previewNeededBlocks_.store(NeededBlocks(block), std::memory_order_relaxed);
			previewNoticedAfterMs_.store(std::max(stream.startedMs, planSeenMs_) - stream.startedMs, std::memory_order_relaxed);
		}

		if (block.length != previewLength_)
			return;

		previewHeardMs_.store(PlayedMs(), std::memory_order_relaxed);
		if (starts)
			previewRunHeard_.store(plan.run, std::memory_order_release);
	}

	bool PlaybackNormalizer::IsPlannedPreview(const PreviewPlan& plan, const Stream& stream, const RSPlaybackBlock& block) const {
		const bool waiting = previewRunHeard_.load(std::memory_order_relaxed) != plan.run;
		if (plan.run == 0)
			return false;
		if (plan.alreadyPlaying)
			return waiting && block.length == previewLength_;

		const std::uint32_t seconds = block.length / block.sampleRate;
		if (seconds < 2 || seconds > 120)
			return false;

		const std::uint32_t planAge = PlayedMs() - planSeenMs_;
		const std::uint32_t streamAge = PlayedMs() - stream.startedMs;
		if (waiting)
			return streamAge <= planAge + kNoticeMs;

		// The first stream may have been the last preview, if the player moved on quickly.
		const bool newer = streamAge < PlayedMs() - previewStartedMs_;
		return newer && planAge < kNoticeMs;
	}

	// --- The device's thread ---

	bool PlaybackNormalizer::ProcessMix(const RSPlaybackBlock& block, float* const* channels) {
		const double seconds = static_cast<double>(block.frames) / block.sampleRate;
		playedSeconds_ += seconds;
		playedMs_.store(static_cast<std::uint32_t>(static_cast<std::uint64_t>(playedSeconds_ * 1000.0)), std::memory_order_release);

		const Orders& orders = mixOrders_.Read();
		const float* left = channels[0];
		const float* right = channels[block.channelCount > 1 ? 1 : 0];
		const float heardLufs = liveMeter_.Feed(left, right, block.frames, block.sampleRate);
		if (orders.mode == Mode::Song)
			MeasureMix(orders, block, left, right);

		const bool previewPlaying = LevelPreview(orders, block, left, right);
		if (!previewPlaying)
			MovePreviewGainTowards(0.0, kPreviewReleaseRate, kPreviewReleaseRate, seconds);

		const bool changed = previewGain_.Apply(previewGainDb_, channels, block.channelCount, block.frames, block.sampleRate);
		PublishLevels(orders.mode, previewPlaying, heardLufs);
		return changed;
	}

	void PlaybackNormalizer::MeasureMix(const Orders& orders, const RSPlaybackBlock& block, const float* left, const float* right) {
		if (orders.songRun != mixRun_) {
			mixRun_ = orders.songRun;
			mixSecond_.Reset();
		}

		if (mixSecond_.Feed(left, right, block.frames, block.sampleRate) && mixSecond_.Ready())
			mixReading_.Write(MixReading{ mixRun_, mixSecond_.Lufs(), block.sampleRate, block.channelCount, block.channelMask, block.frames });
	}

	// Moves previewGainDb_ to where the preview needs it. False while none is playing.
	bool PlaybackNormalizer::LevelPreview(const Orders& orders, const RSPlaybackBlock& block, const float* left, const float* right) {
		const std::uint32_t heard = previewRunHeard_.load(std::memory_order_acquire);
		const bool stopped = PlayedMs() - previewHeardMs_.load(std::memory_order_relaxed) >= kStoppedMs;
		if (!block.active || orders.mode != Mode::Previews || heard == 0 || stopped)
			return false;

		// The last preview is fading out before the next one starts, so its gain holds.
		if (heard != orders.preview.run)
			return true;

		if (previewRun_ != heard)
			BeginPreview(orders.preview);

		const double seconds = static_cast<double>(block.frames) / block.sampleRate;
		previewHoldSeconds_ -= seconds;
		if (previewHoldSeconds_ <= 0.0 && !previewComplete_)
			MeasurePreview(block, left, right);

		MovePreviewGain(orders.preview, orders.previewRange, seconds);
		return true;
	}

	void PlaybackNormalizer::BeginPreview(const PreviewPlan& plan) {
		previewRun_ = plan.run;
		previewMeter_.Reset();
		previewGainDb_ = plan.startGainDb;
		previewHoldSeconds_ = kPreviewHoldSeconds;
		previewLufs_ = plan.knownLufs;
		previewComplete_ = plan.knownBlocks >= kPreviewCompleteBlocks;
	}

	void PlaybackNormalizer::MeasurePreview(const RSPlaybackBlock& block, const float* left, const float* right) {
		previewMeter_.Feed(left, right, block.frames, block.sampleRate);
		previewComplete_ = previewMeter_.Blocks() >= previewNeededBlocks_.load(std::memory_order_relaxed);
	}

	// Goes by what earlier visits found until this one has heard more.
	void PlaybackNormalizer::MovePreviewGain(const PreviewPlan& plan, const GainRange& range, double seconds) {
		const bool known = plan.knownBlocks > 0;
		const bool measured = previewMeter_.Ready() && (previewComplete_ || previewMeter_.Blocks() > plan.knownBlocks);
		if (measured)
			previewLufs_ = previewMeter_.Lufs();

		if (measured || known) {
			const double gainDb = range.GainFor(previewLufs_);
			if (previewComplete_)
				MovePreviewGainTowards(gainDb, 36.0, 36.0, seconds);
			else if (!known)
				MovePreviewGainTowards(gainDb, 36.0, 20.0, seconds);
			else if (!measured)
				MovePreviewGainTowards(gainDb, 24.0, 24.0, seconds);
			else
				MovePreviewGainTowards(gainDb, 8.0, 5.0, seconds);
		}

		constexpr std::uint32_t worthKeeping = PreviewMeter::kBlocksPerSecond / 2;
		PreviewReading reading;
		reading.run = previewRun_;
		reading.blocks = previewComplete_ ? kPreviewCompleteBlocks : std::max(plan.knownBlocks, previewMeter_.Blocks());
		reading.neededBlocks = previewNeededBlocks_.load(std::memory_order_relaxed);
		reading.lufs = previewLufs_;
		reading.noticedAfterMs = previewNoticedAfterMs_.load(std::memory_order_relaxed);
		reading.learned = measured && (previewComplete_ || previewMeter_.Blocks() >= worthKeeping);
		previewReading_.Write(reading);
	}

	void PlaybackNormalizer::MovePreviewGainTowards(double gainDb, double downPerSecond, double upPerSecond, double seconds) {
		previewGainDb_ += std::clamp(gainDb - previewGainDb_, -downPerSecond * seconds, upPerSecond * seconds);
	}

	// A song's gain is already in the mix and a preview's isn't yet, so each works out the other level from it.
	void PlaybackNormalizer::PublishLevels(Mode mode, bool previewPlaying, float heardLufs) {
		LiveLevels levels;
		levels.playing = mode == Mode::Song || previewPlaying;
		if (!levels.playing) {
			levels_.Write(levels);
			return;
		}

		const bool song = mode == Mode::Song;
		levels.gainDb = song ? songGainDb_.load(std::memory_order_relaxed) : previewGain_.GainDb();
		levels.limiterDb = song ? songLimiterDb_.load(std::memory_order_relaxed) : previewGain_.LimiterDb();
		const float changeDb = levels.gainDb - levels.limiterDb;
		levels.outputLufs = song ? heardLufs : heardLufs + changeDb;
		levels.originalLufs = song ? heardLufs - changeDb : heardLufs;
		levels_.Write(levels);
	}
}
