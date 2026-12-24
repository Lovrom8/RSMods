#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "Latest.hpp"
#include "LoudnessMeter.hpp"
#include "RSModsSdk.hpp"

namespace AudioNorm {
	// Blocks of a preview that make a measurement complete.
	inline constexpr std::uint32_t kPreviewCompleteBlocks = PreviewMeter::kMaxBlocks;

	// The target and how far a gain may go to reach it.
	struct GainRange {
		float targetLufs = -16.0f;
		float maxBoostDb = 0.0f;
		float maxCutDb = 0.0f;

		[[nodiscard]] float GainFor(float lufs) const {
			return std::clamp(targetLufs - lufs, -maxCutDb, maxBoostDb);
		}
	};

	enum class Mode { Off, Song, Previews };

	// What is known about a preview before it plays.
	struct PreviewPlan {
		// Which plan this is; 0 is none.
		std::uint32_t run = 0;
		float startGainDb = 0.0f;
		// How much of it earlier visits measured, and what they found.
		std::uint32_t knownBlocks = 0;
		float knownLufs = kSilentLufs;
		// For the preview that is already playing, rather than the next one to start.
		bool alreadyPlaying = false;
	};

	// The song's own stream, before the game's mixer.
	struct SongReading {
		std::uint32_t run = 0;
		std::uint32_t activeBlocks = 0;
		std::uint32_t heardPercent = 0;
		float lufs = kSilentLufs;
		float integratedLufs = kSilentLufs;
		float loudPartsLufs = kSilentLufs;
		// The last second with the gain applied, to compare with the final mix. No blocks until a second is in.
		std::uint32_t secondBlocks = 0;
		float secondLufs = kSilentLufs;
	};

	// The final mix during a song: its last second.
	struct MixReading {
		std::uint32_t run = 0;
		std::uint32_t secondBlocks = 0;
		float secondLufs = kSilentLufs;
	};

	struct PreviewReading {
		std::uint32_t run = 0;
		// The most any one visit has measured; kPreviewCompleteBlocks when complete.
		std::uint32_t blocks = 0;
		// How many this preview needs, which is fewer for a short one.
		std::uint32_t neededBlocks = kPreviewCompleteBlocks;
		float lufs = kSilentLufs;
		// This visit measured more than earlier ones had.
		bool learned = false;
	};

	// For the graph on screen.
	struct LiveLevels {
		bool playing = false;
		float originalLufs = kSilentLufs;
		float outputLufs = kSilentLufs;
		float gainDb = 0.0f;
		float limiterDb = 0.0f;
	};

	// Turns a gain in dB into the samples' level, gliding to each new one and rounding off peaks above -1 dBFS.
	class SmoothGain {
	public:
		explicit SmoothGain(double glideSeconds)
			: glideSeconds_(glideSeconds) {}

		void Snap(double gainDb) {
			linear_ = DbToLinear(gainDb);
		}

		// Returns whether any sample changed.
		bool Apply(double gainDb, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
			std::uint32_t sampleRate);

		[[nodiscard]] float GainDb() const { return static_cast<float>(LinearToDb(linear_)); }

		// How far the last block's highest peak was taken down.
		[[nodiscard]] float LimiterDb() const { return limiterDb_; }

	private:
		double glideSeconds_;
		double linear_ = 1.0;
		float limiterDb_ = 0.0f;
	};

	// Measures and levels what the game plays. A song's gain goes on its decoded music, so the guitar keeps its level;
	// a preview's goes on the final mix, which is the only place the preview's real level shows.
	class PlaybackNormalizer final : public RSModsSdk::PlaybackProcessor {
	public:
		// --- MainThread ---

		void SetMode(Mode mode);

		// `atOnce` skips the glide, for a song that is only just starting.
		void SetSongGain(float gainDb, bool atOnce);

		// Starts a new measurement of the song. Readings from it carry the number this returns.
		std::uint32_t MeasureSong();

		void SetPreviewRange(const GainRange& range);

		// Expects a preview to start about now. Returns its run.
		std::uint32_t StartPreview(PreviewPlan plan);

		const SongReading& ReadSong() { return songReading_.Read(); }
		const MixReading& ReadMix() { return mixReading_.Read(); }
		const PreviewReading& ReadPreview() { return previewReading_.Read(); }

		// Milliseconds of sound the game has played.
		[[nodiscard]] std::uint32_t PlayedMs() const { return playedMs_.load(std::memory_order_acquire); }

		// --- The thread that draws ---

		const LiveLevels& ReadLevels() { return levels_.Read(); }

		// --- The audio threads ---

		bool ProcessMusic(const RSPlaybackBlock& block, float* const* channels) override;
		bool ProcessMix(const RSPlaybackBlock& block, float* const* channels) override;

	private:
		// What MainThread asks for. Both audio threads get a copy.
		struct Orders {
			Mode mode = Mode::Off;
			std::uint32_t songRun = 0;
			float songGainDb = 0.0f;
			std::uint32_t songSnap = 0;
			PreviewPlan preview;
			GainRange previewRange;
		};

		struct Stream {
			std::uint32_t id = 0;
			std::uint32_t length = 0;
			std::uint32_t position = 0;
			std::uint32_t startedMs = 0;
			std::uint32_t lastMs = 0;
			bool inUse = false;
		};

		void Send();

		// The music's thread.
		const Stream& Track(const RSPlaybackBlock& block);
		bool LevelSong(const Orders& orders, const RSPlaybackBlock& block, float* const* channels);
		bool IsTheSong(const Orders& orders, const RSPlaybackBlock& block);
		void PublishSong();
		void FollowPreview(const PreviewPlan& plan, const Stream& stream, const RSPlaybackBlock& block);
		bool IsPlannedPreview(const PreviewPlan& plan, const Stream& stream, const RSPlaybackBlock& block) const;

		// The device's thread.
		void MeasureMix(const Orders& orders, const RSPlaybackBlock& block, const float* left, const float* right);
		bool LevelPreview(const Orders& orders, const RSPlaybackBlock& block, const float* left, const float* right);
		void BeginPreview(const PreviewPlan& plan);
		void MeasurePreview(const RSPlaybackBlock& block, const float* left, const float* right);
		void MovePreviewGain(const PreviewPlan& plan, const GainRange& range, double seconds);
		void MovePreviewGainTowards(double gainDb, double downPerSecond, double upPerSecond, double seconds);
		void PublishLevels(Mode mode, bool previewPlaying, float heardLufs);

		// --- MainThread ---
		Orders orders_;

		Latest<Orders> musicOrders_;
		Latest<Orders> mixOrders_;
		Latest<SongReading> songReading_;
		Latest<MixReading> mixReading_;
		Latest<PreviewReading> previewReading_;
		Latest<LiveLevels> levels_;

		// The time base: sound played, counted by the device's thread.
		std::atomic<std::uint32_t> playedMs_{ 0 };

		// The music's thread tells the device's which preview it last decoded, when, and how long it is.
		std::atomic<std::uint32_t> previewRunHeard_{ 0 };
		std::atomic<std::uint32_t> previewHeardMs_{ 0 };
		std::atomic<std::uint32_t> previewNeededBlocks_{ kPreviewCompleteBlocks };

		// And what it did to the song.
		std::atomic<float> songGainDb_{ 0.0f };
		std::atomic<float> songLimiterDb_{ 0.0f };

		// --- The music's thread ---
		std::array<Stream, 8> streams_{};
		SongMeter songMeter_;
		SecondMeter songSecond_;
		SmoothGain songGain_{ 0.06 };
		std::uint32_t songRun_ = 0;
		std::uint32_t songLength_ = 0;
		std::uint32_t songSnap_ = 0;
		std::uint32_t planSeen_ = 0;
		std::uint32_t planSeenMs_ = 0;
		std::uint32_t previewStartedMs_ = 0;
		std::uint32_t previewLength_ = 0;

		// --- The device's thread ---
		double playedSeconds_ = 0.0;
		LiveMeter liveMeter_;
		SecondMeter mixSecond_;
		std::uint32_t mixRun_ = 0;
		PreviewMeter previewMeter_;
		SmoothGain previewGain_{ 0.015 };
		std::uint32_t previewRun_ = 0;
		double previewGainDb_ = 0.0;
		double previewHoldSeconds_ = 0.0;
		float previewLufs_ = kSilentLufs;
		bool previewComplete_ = false;
	};
}
