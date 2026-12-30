#include "../stdafx.h"
#include "PickupWorker.hpp"

#include "../GameReads/ChartNoteReads.hpp"
#include "../GameReads/SongSessionReads.hpp"
#include "../GameReads/SongTuningReads.hpp"
#include "../MemUtil.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <span>
#include <string>
#include <utility>
#include <vector>

using Framework::GameAddress;

namespace {
	constexpr auto kPoll = std::chrono::milliseconds(5);
	constexpr std::size_t kDrainBlock = 4096;

	constexpr std::uint64_t kConfigValid = 1ull << 39;

	std::uint64_t Pack(const PickupSession::Config& config) noexcept {
		return config.instrument
			| (static_cast<std::uint64_t>(config.pickupSwitch == InstrumentPolicy::SwitchType::ThreeWay) << 32)
			| (static_cast<std::uint64_t>(config.slot & 7u) << 33)
			| (static_cast<std::uint64_t>(config.autoChosen) << 36)
			| (static_cast<std::uint64_t>(config.autoOn) << 37)
			| (static_cast<std::uint64_t>(config.eligible) << 38)
			| kConfigValid;
	}

	PickupSession::Config Unpack(std::uint64_t packed) noexcept {
		PickupSession::Config config{};
		config.instrument = static_cast<std::uint32_t>(packed);
		config.pickupSwitch = (packed >> 32) & 1 ? InstrumentPolicy::SwitchType::ThreeWay : InstrumentPolicy::SwitchType::FiveWay;
		config.slot = static_cast<std::uint8_t>((packed >> 33) & 7u);
		config.autoChosen = (packed >> 36) & 1;
		config.autoOn = (packed >> 37) & 1;
		config.eligible = (packed >> 38) & 1;
		return config;
	}

	GameAddress Player(std::uint64_t song) noexcept { return static_cast<GameAddress>(song); }
	GameAddress Chart(std::uint64_t song) noexcept { return static_cast<GameAddress>(song >> 32); }

	// The song's targets and tuning; false while the chart is still loading.
	bool BeginSong(PickupSession::Session& session, const Framework::GameMemory& memory, GameAddress chart) {
		const auto notes = ChartNoteReads::ReadAllLevels(memory, chart);
		const auto tuning = SongTuningReads::ReadChartTuning(memory, chart);
		if (!notes || notes->empty() || !tuning)
			return false;

		std::array<int, 6> offsets{};
		for (std::size_t s = 0; s < offsets.size(); ++s)
			offsets[s] = static_cast<std::int8_t>((*tuning)[s]);

		auto targets = PickupSongNotes::MergeLevels(*notes);
		const auto plain = std::count_if(targets.begin(), targets.end(), [](const auto& target) { return !target.abstain; });
		const std::size_t count = targets.size();
		session.BeginSong(std::move(targets), PickupSongNotes::OpenStrings(offsets));
		LOG_INFO("(PICKUP) song chart notes=" << notes->size() << " targets=" << count << " plain=" << plain
			<< " auto=" << (session.Configured().autoOn ? "on" : "off")
			<< " available=" << session.CurrentProgress().autoAvailable << std::endl);
		return true;
	}

	// Mono 32-bit float WAV.
	bool WriteWav(const std::filesystem::path& path, std::span<const float> samples, std::uint32_t sampleRate) {
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		const auto put32 = [&](std::uint32_t value) { file.write(reinterpret_cast<const char*>(&value), 4); };
		const auto put16 = [&](std::uint16_t value) { file.write(reinterpret_cast<const char*>(&value), 2); };
		const auto bytes = static_cast<std::uint32_t>(samples.size() * sizeof(float));
		file.write("RIFF", 4);
		put32(36 + bytes);
		file.write("WAVEfmt ", 8);
		put32(16);
		put16(3);
		put16(1);
		put32(sampleRate);
		put32(sampleRate * 4u);
		put16(4);
		put16(32);
		file.write("data", 4);
		put32(bytes);
		file.write(reinterpret_cast<const char*>(samples.data()), bytes);
		return static_cast<bool>(file);
	}

	constexpr std::array<const char*, 5> kPhysicalNames{ "neck", "neck-middle", "middle", "bridge-middle", "bridge" };

	void LogSong(const PickupSession::SongSummary& summary) {
		using PickupPositionModel::Abstain;
		const auto abstained = [&](Abstain reason) { return summary.abstains[static_cast<std::size_t>(reason)]; };
		LOG_INFO("(PICKUP) song end segments=" << summary.segments << " charted=" << summary.charted
			<< " votes=" << summary.votes << " switches=" << summary.switches
			<< " chord=" << abstained(Abstain::Chord) << " clipped=" << abstained(Abstain::Clipped)
			<< " nonPeriodic=" << abstained(Abstain::NonPeriodic) << " offPitch=" << abstained(Abstain::OffPitch)
			<< " outOfSet=" << abstained(Abstain::OutOfSet) << " lowConfidence=" << abstained(Abstain::LowConfidence)
			<< " otherFingering=" << abstained(Abstain::AlternateFingering)
			<< " profile=" << static_cast<int>(summary.profile.verdict) << " eligible=" << summary.profile.eligible
			<< " disagreeing=" << summary.profile.disagreeing << " added=" << summary.profile.added << std::endl);
	}
}

PickupWorker::~PickupWorker() {
	Stop();
}

void PickupWorker::Start(PickupTrainingFile::TrainingFile training, std::filesystem::path file, bool writable,
	PickupCapture::Ring& ring, std::atomic<bool>& captureWanted) {
	Stop();
	file_ = std::move(file);
	writable_ = writable;
	ring_ = &ring;
	captureWanted_ = &captureWanted;
	thread_ = std::jthread([this, stored = std::move(training)](std::stop_token stop) mutable {
		Run(std::move(stop), std::move(stored));
	});
	LOG_INFO("(PICKUP) worker started" << std::endl);
}

void PickupWorker::Stop() {
	if (!thread_.joinable())
		return;

	thread_.request_stop();
	thread_.join();
	progressFlags_.store(0, std::memory_order_release);
	LOG_INFO("(PICKUP) worker stopped" << std::endl);
}

void PickupWorker::Publish(const PickupSession::Config& config) noexcept {
	config_.store(Pack(config), std::memory_order_release);
}

std::optional<PickupWorker::Decision> PickupWorker::TakeDecision() noexcept {
	const std::uint64_t packed = decision_.load(std::memory_order_acquire);
	const auto sequence = static_cast<std::uint32_t>(packed >> 40);
	if (sequence == takenSequence_)
		return std::nullopt;

	takenSequence_ = sequence;
	return Decision{ static_cast<std::uint32_t>(packed >> 8), static_cast<std::uint8_t>(packed & 7u) };
}

PickupWorker::ProgressView PickupWorker::Progress() const noexcept {
	ProgressView view{};
	const std::uint32_t flags = progressFlags_.load(std::memory_order_acquire);
	auto& progress = view.progress;
	view.running = flags & 1u;
	progress.trained = flags & 2u;
	progress.autoAvailable = flags & 4u;
	progress.slots = (std::min)(flags >> 4, 5u);
	for (std::size_t s = 0; s < progress.slots; ++s) {
		const std::uint32_t slot = progressSlots_[s].load(std::memory_order_relaxed);
		progress.slot[s] = { static_cast<float>(slot & 0xFFFFu) * 0.5f, (slot >> 16) & 0xFFu, ((slot >> 24) & 1u) != 0 };
	}

	return view;
}

void PickupWorker::PublishSong(std::uint32_t player, std::uint32_t chart) noexcept {
	const std::uint64_t song = player && chart ? player | (static_cast<std::uint64_t>(chart) << 32) : 0;
	song_.store(song, std::memory_order_release);
}

void PickupWorker::PublishProgress(const PickupSession::Session& session) noexcept {
	const auto& progress = session.CurrentProgress();
	for (std::size_t s = 0; s < progressSlots_.size(); ++s) {
		const auto& slot = progress.slot[s];
		const auto halves = static_cast<std::uint32_t>((std::min)(slot.weight * 2.0f, 65535.0f));
		const auto songs = static_cast<std::uint32_t>((std::min<std::size_t>)(slot.songs, 255));
		progressSlots_[s].store(halves | (songs << 16) | (slot.ready ? 1u << 24 : 0u), std::memory_order_relaxed);
	}

	const std::uint32_t flags = 1u | (progress.trained ? 2u : 0u) | (progress.autoAvailable ? 4u : 0u)
		| (static_cast<std::uint32_t>(progress.slots) << 4);
	progressFlags_.store(flags, std::memory_order_release);
}

void PickupWorker::PublishDecision(std::uint32_t instrument, std::uint8_t slot) noexcept {
	++decisionSequence_;
	const std::uint64_t packed = (static_cast<std::uint64_t>(decisionSequence_ & 0xFFFFFFu) << 40)
		| (static_cast<std::uint64_t>(instrument) << 8) | (slot & 7u);
	decision_.store(packed, std::memory_order_release);
}

// The worker's own state; only Run's thread touches it.
struct PickupWorker::Loop {
	explicit Loop(PickupTrainingFile::TrainingFile training) : session(std::move(training)) {}

	PickupSession::Session session;
	std::optional<PickupNotes::Segmenter> segmenter;
	std::vector<float> block = std::vector<float>(kDrainBlock);
	std::uint64_t seenConfig = 0;
	std::uint64_t seenSong = 0;
	std::uint32_t seenGhostArms = 0;
	bool chartPending = false;
	bool listening = false;
	std::uint32_t dropped = 0;
};

void PickupWorker::Run(std::stop_token stop, PickupTrainingFile::TrainingFile training) {
	Loop loop(std::move(training));
	loop.dropped = ring_->Dropped();
	PublishProgress(loop.session);

	while (!stop.stop_requested()) {
		FollowConfig(loop);
		FollowSong(loop);
		DrainCapture(loop);
		std::this_thread::sleep_for(kPoll);
	}

	captureWanted_->store(false, std::memory_order_relaxed);
}

void PickupWorker::FollowConfig(Loop& loop) {
	const std::uint32_t arms = ghostArmRequests_.load(std::memory_order_acquire);
	if (arms != loop.seenGhostArms) {
		loop.seenGhostArms = arms;
		loop.session.ArmGhost();
		LOG_INFO("(PICKUP) ghost training armed for instrument " << loop.session.Configured().instrument << std::endl);
	}

	const std::uint64_t config = config_.load(std::memory_order_acquire);
	if (config == loop.seenConfig || !(config & kConfigValid))
		return;

	loop.seenConfig = config;
	loop.session.Configure(Unpack(config));
	PublishProgress(loop.session);
}

// A song that ends is profiled and its training saved; a new one starts once its chart has loaded.
void PickupWorker::FollowSong(Loop& loop) {
	const std::uint64_t song = song_.load(std::memory_order_acquire);
	if (song != loop.seenSong) {
		if (loop.session.InSong()) {
			LogSong(loop.session.EndSong());
			if (loop.session.TakeTrainingChanged())
				SaveTraining(loop.session.Stored());
			if (const auto ghost = loop.session.TakeGhostResult())
				SaveRecordings(*ghost);
			PublishProgress(loop.session);
		}
		loop.seenSong = song;
		loop.chartPending = song != 0;
	}

	if (loop.chartPending)
		loop.chartPending = !BeginSong(loop.session, MemUtil::LiveMemory(), Chart(song));
}

// Outside a trained song the capture is not wanted, and whatever the ring still holds is stale.
void PickupWorker::DrainCapture(Loop& loop) {
	const bool wanted = loop.session.WantsCapture();
	captureWanted_->store(wanted, std::memory_order_relaxed);
	const std::uint32_t rate = ring_->SampleRate();
	if (!loop.segmenter || loop.segmenter->SampleRate() != rate)
		loop.segmenter.emplace(rate);
	if (wanted && !loop.listening)
		loop.segmenter->Reset();
	loop.listening = wanted;

	for (std::size_t count = ring_->Drain(loop.block); count; count = ring_->Drain(loop.block)) {
		const std::uint32_t dropped = ring_->Dropped();
		if (dropped != loop.dropped) {
			loop.dropped = dropped;
			loop.segmenter->Reset();
		}
		if (!loop.listening)
			continue;

		const auto clock = SongSessionReads::SongTime(MemUtil::LiveMemory(), Player(loop.seenSong));
		const double songTime = clock ? *clock : PickupNotes::kNoSongTime;
		const std::span<const float> samples(loop.block.data(), count);
		loop.session.OnSamples(samples, songTime, rate);
		loop.segmenter->Append(samples, songTime, [&](const PickupNotes::Segment& segment) { OnSegment(loop, segment, rate); });
	}
}

void PickupWorker::OnSegment(Loop& loop, const PickupNotes::Segment& segment, std::uint32_t rate) {
	const auto switched = loop.session.OnSegment(segment, rate);
	if (!switched)
		return;

	PublishDecision(loop.session.Configured().instrument, *switched);
	LOG_INFO("(PICKUP) Auto switch to slot " << static_cast<int>(*switched) << " at song time "
		<< segment.onsetSongTime << std::endl);
}

// One WAV per recorded cell and one noise clip per position, per instrument; a new ghost song writes over the last.
void PickupWorker::SaveRecordings(const PickupSession::GhostResult& ghost) {
	const auto folder = file_.parent_path() / L"RSMods.pickup-recordings" / ("instrument-" + std::to_string(ghost.instrument));
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	if (error) {
		LOG_WARNING("(PICKUP) recordings not saved: " << error.message() << std::endl);
		return;
	}

	std::size_t written = 0;
	for (const auto& note : ghost.notes) {
		const std::string name = std::string(kPhysicalNames[note.label.physicalPosition]) + "-cell"
			+ std::to_string(note.label.cell) + "-s" + std::to_string(note.label.string) + "f" + std::to_string(note.label.fret)
			+ (note.reason == PickupPositionModel::Abstain::None ? "" : "-abstained") + ".wav";
		if (WriteWav(folder / name, note.samples, ghost.sampleRate))
			++written;
	}

	for (std::size_t block = 0; block < ghost.noise.size(); ++block) {
		const auto physical = PickupGhostChart::kBlocks[block].physicalPosition;
		if (WriteWav(folder / (std::string(kPhysicalNames[physical]) + "-noise.wav"), ghost.noise[block], ghost.sampleRate))
			++written;
	}

	LOG_INFO("(PICKUP) ghost training instrument=" << ghost.instrument << " rows neck=" << ghost.rows[0]
		<< " middle=" << ghost.rows[2] << " bridge=" << ghost.rows[4] << " stored=" << ghost.stored[0] << ghost.stored[2]
		<< ghost.stored[4] << " recordings=" << written << std::endl);
}

void PickupWorker::SaveTraining(const PickupTrainingFile::TrainingFile& training) {
	if (!writable_) {
		LOG_WARNING("(PICKUP) training not saved: the file was refused at boot and is kept as it is" << std::endl);
		return;
	}

	const auto text = PickupTrainingFile::Serialize(training);
	if (!text) {
		LOG_WARNING("(PICKUP) training not saved: it would pass the file's size limit; previous file kept" << std::endl);
		return;
	}

	const auto temporary = std::filesystem::path(file_.wstring() + L".tmp");
	HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE) {
		LOG_WARNING("(PICKUP) training save failed error=" << GetLastError() << std::endl);
		return;
	}

	DWORD written = 0;
	const bool wrote = WriteFile(handle, text->data(), static_cast<DWORD>(text->size()), &written, nullptr)
		&& written == text->size() && FlushFileBuffers(handle);
	const bool closed = CloseHandle(handle) != 0;
	const bool moved = wrote && closed
		&& MoveFileExW(temporary.c_str(), file_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	if (!moved) {
		LOG_WARNING("(PICKUP) training save failed error=" << GetLastError() << "; previous file kept" << std::endl);
		DeleteFileW(temporary.c_str());
		return;
	}

	trainingSaves_.fetch_add(1, std::memory_order_release);
	LOG_INFO("(PICKUP) training saved bytes=" << text->size() << std::endl);
}
