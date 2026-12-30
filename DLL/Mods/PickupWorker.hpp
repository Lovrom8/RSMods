#pragma once

#include "../PickupCaptureRing.hpp"
#include "../PickupSession.hpp"
#include "../PickupTrainingFile.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <thread>

// CalibrationMod's pickup worker: drains player one's capture ring, cuts note segments, classifies the charted ones
// and keeps the training file. It owns PickupSession and everything that allocates, logs or touches files. The game
// threads only reach it through atomics: the render thread publishes the instrument and takes Auto's decisions,
// MainThread publishes the song.
class PickupWorker {
public:
	struct Decision {
		std::uint32_t instrument = 0;
		std::uint8_t slot = 0;
	};

	struct SlotView {
		float weight = 0.0f;
		std::uint32_t songs = 0;
		bool ready = false;
	};

	struct ProgressView {
		bool running = false;
		bool trained = false;
		bool autoAvailable = false;
		std::uint32_t slots = 0;
		std::array<SlotView, 5> slot{};
	};

	~PickupWorker();

	// Takes the loaded training. writable is false when the file was refused at boot: it is then never written.
	void Start(PickupTrainingFile::TrainingFile training, std::filesystem::path file, bool writable,
		PickupCapture::Ring& ring, std::atomic<bool>& captureWanted);
	// Joins the thread; waits out at most one poll.
	void Stop();
	bool Running() const noexcept { return thread_.joinable(); }

	// Render thread: no allocation, logging or locks.
	void Publish(const PickupSession::Config& config) noexcept;
	std::optional<Decision> TakeDecision() noexcept;
	ProgressView Progress() const noexcept;
	// Counts training file saves, so the render thread can save the instruments file with the ids the training uses.
	std::uint32_t TrainingSaves() const noexcept { return trainingSaves_.load(std::memory_order_acquire); }

	// MainThread: the song player and its chart, both 0 outside a song.
	void PublishSong(std::uint32_t player, std::uint32_t chart) noexcept;

	// The next ghost song trains the selected instrument: its notes are labelled from the cell table, saved as rows
	// per position, and recorded with one noise clip per position under RSMods.pickup-recordings.
	void ArmGhostTraining() noexcept { ghostArmRequests_.fetch_add(1, std::memory_order_release); }

private:
	struct Loop;
	void Run(std::stop_token stop, PickupTrainingFile::TrainingFile training);
	void FollowConfig(Loop& loop);
	void FollowSong(Loop& loop);
	void DrainCapture(Loop& loop);
	void OnSegment(Loop& loop, const PickupNotes::Segment& segment, std::uint32_t rate);
	void PublishProgress(const PickupSession::Session& session) noexcept;
	void PublishDecision(std::uint32_t instrument, std::uint8_t slot) noexcept;
	void SaveTraining(const PickupTrainingFile::TrainingFile& training);
	void SaveRecordings(const PickupSession::GhostResult& ghost);

	std::jthread thread_;
	std::filesystem::path file_;
	bool writable_ = false;
	PickupCapture::Ring* ring_ = nullptr;
	std::atomic<bool>* captureWanted_ = nullptr;

	std::atomic<std::uint64_t> config_{ 0 };
	std::atomic<std::uint64_t> song_{ 0 };
	std::atomic<std::uint64_t> decision_{ 0 };
	std::uint32_t decisionSequence_ = 0;
	// Render thread: the last decision it took.
	std::uint32_t takenSequence_ = 0;
	std::atomic<std::uint32_t> progressFlags_{ 0 };
	std::array<std::atomic<std::uint32_t>, 5> progressSlots_{};
	std::atomic<std::uint32_t> trainingSaves_{ 0 };
	std::atomic<std::uint32_t> ghostArmRequests_{ 0 };
};
