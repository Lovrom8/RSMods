#pragma once

// The pickup worker's state for player one, without the thread, the capture or the game: the selected instrument's
// model fitted from its training, Auto switching on charted notes in a song, and the song's notes profiled into
// the session pool when it ends. Labels only ever come from a position the player chose, or, in an armed ghost song,
// from its cell table. Portable; it allocates, so it runs on the worker, never on a game thread.

#include "InstrumentPolicy.hpp"
#include "PickupAutoSwitch.hpp"
#include "PickupGhostChart.hpp"
#include "PickupNoteSegmenter.hpp"
#include "PickupPositionModel.hpp"
#include "PickupSessionProfile.hpp"
#include "PickupSongNotes.hpp"
#include "PickupTrainingFile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace PickupSession {
	using InstrumentPolicy::SwitchType;
	using PickupPositionModel::Abstain;

	// The chart does not say which guitar plays it.
	inline constexpr float kScaleLengthMm = 648.0f;
	inline constexpr int kHighestFret = 24;

	// What the render thread publishes about player one's instrument.
	struct Config {
		std::uint32_t instrument = 0;
		SwitchType pickupSwitch = SwitchType::FiveWay;
		std::uint8_t slot = 0;
		// The slot was set by Auto, so notes played on it label no rows.
		bool autoChosen = false;
		bool autoOn = false;
		// A guitar with magnetic pickups, on the game the model runs on.
		bool eligible = false;

		bool operator==(const Config&) const = default;
	};

	struct SlotProgress {
		float weight = 0.0f;
		std::size_t songs = 0;
		bool ready = false;
	};

	struct Progress {
		bool trained = false;
		bool autoAvailable = false;
		std::size_t slots = 0;
		std::array<SlotProgress, PickupPositionModel::kMaxPositions> slot{};
	};

	// One ghost cell as it was played: its label, the segment as captured and whether its features were clean.
	struct GhostNote {
		PickupGhostChart::Label label{};
		std::vector<float> samples;
		Abstain reason = Abstain::None;
	};

	// What a ghost song recorded, for the worker to save: rows per physical position, each position's noise clip.
	struct GhostResult {
		std::uint32_t instrument = 0;
		std::uint32_t sampleRate = 48000;
		std::array<std::size_t, PickupPositionModel::kMaxPositions> rows{};
		std::array<bool, PickupPositionModel::kMaxPositions> stored{};
		std::vector<GhostNote> notes;
		std::array<std::vector<float>, PickupGhostChart::kBlocks.size()> noise{};
	};

	// The chip's status line: what still stands between the player and Auto.
	inline std::string StatusLine(const Progress& progress, SwitchType pickupSwitch) {
		if (!progress.trained)
			return "Not trained yet";
		if (progress.autoAvailable)
			return "Auto ready";

		for (std::size_t slot = 0; slot < progress.slots; ++slot) {
			const auto& shown = progress.slot[slot];
			if (shown.weight <= 0.0f || shown.ready)
				continue;

			return std::string(InstrumentPolicy::PositionName(pickupSwitch, slot)) + ": " + std::to_string(shown.songs)
				+ " of " + std::to_string(PickupSessionProfile::kSongsForAuto) + " songs";
		}

		return "Not trained yet";
	}

	struct SongSummary {
		std::size_t segments = 0;
		std::size_t charted = 0;
		std::size_t votes = 0;
		std::size_t switches = 0;
		std::array<std::size_t, static_cast<std::size_t>(Abstain::AlternateFingering) + 1> abstains{};
		PickupSessionProfile::SongResult profile{};
	};

	class Session {
	public:
		explicit Session(PickupTrainingFile::TrainingFile training) : training_(std::move(training)) {}

		// A new instrument or switch type refits the model; a manual position change restarts Auto's evidence.
		void Configure(const Config& config) {
			const bool refit = !configured_ || config.instrument != config_.instrument
				|| config.pickupSwitch != config_.pickupSwitch || config.eligible != config_.eligible;
			const bool manualMove = config.slot != config_.slot && !config.autoChosen;
			const bool autoTurnedOn = config.autoOn && !config_.autoOn;
			config_ = config;
			configured_ = true;
			if (refit) {
				songNotes_.clear();
				Refit();
			}
			else if ((manualMove || autoTurnedOn) && auto_)
				auto_->Reset(config_.slot);
		}

		const Config& Configured() const noexcept { return config_; }

		// The next ghost chart trains the configured instrument's prompted rows instead of switching.
		void ArmGhost() noexcept { ghostArmed_ = true; }
		bool GhostArmed() const noexcept { return ghostArmed_; }

		void BeginSong(std::vector<PickupSongNotes::Target> targets, const std::array<int, 6>& openStrings) {
			ghost_ = ghostArmed_ && config_.eligible && PickupGhostChart::IsGhostChart(targets);
			if (ghost_) {
				ghostArmed_ = false;
				ghostResult_ = GhostResult{ config_.instrument };
				ghostRows_ = {};
				ghostSeen_ = {};
			}
			targets_ = std::move(targets);
			for (std::size_t s = 0; s < openStrings.size(); ++s)
				openHz_[s] = PickupSongNotes::MidiHz(static_cast<float>(openStrings[s]));
			openMidi_ = openStrings;
			songNotes_.clear();
			songNotes_.reserve(targets_.size());
			summary_ = {};
			inSong_ = true;
		}

		bool InSong() const noexcept { return inSong_; }
		bool Ghost() const noexcept { return ghost_; }

		// The capture is worth reading: a song with a model to run, or a ghost song to record.
		bool WantsCapture() const noexcept { return inSong_ && (model_.trained || ghost_); }

		// Every drained block of a ghost song, for the noise clip of the block being counted in.
		void OnSamples(std::span<const float> samples, double songTimeAtEnd, std::uint32_t sampleRate) {
			if (!ghost_)
				return;

			const auto block = PickupGhostChart::NoiseBlockAt(songTimeAtEnd);
			if (!block)
				return;

			const double seconds = PickupGhostChart::kNoiseFromBeforeFirstNote - PickupGhostChart::kNoiseUntilBeforeFirstNote;
			const auto capacity = static_cast<std::size_t>(seconds * sampleRate);
			auto& noise = ghostResult_.noise[*block];
			const std::size_t take = (std::min)(samples.size(), capacity - (std::min)(noise.size(), capacity));
			noise.insert(noise.end(), samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(take));
			ghostResult_.sampleRate = sampleRate;
		}

		// One note segment of the song. The new position when Auto switched on it.
		std::optional<std::uint8_t> OnSegment(const PickupNotes::Segment& segment, std::uint32_t sampleRate) {
			++summary_.segments;
			if (ghost_) {
				RecordGhostNote(segment, sampleRate);
				return std::nullopt;
			}

			const auto* target = PickupSongNotes::TargetFor(targets_, segment.onsetSongTime);
			const auto window = PickupNotes::ClassifierWindow(segment, sampleRate);
			if (!inSong_ || !config_.eligible || !model_.trained || !target || window.empty())
				return std::nullopt;

			++summary_.charted;
			auto [features, vote] = Measure(*target, window, sampleRate);
			++summary_.abstains[static_cast<std::size_t>(vote.reason)];
			const bool paused = auto_->Status() == PickupAutoSwitch::State::InputChanged;
			songNotes_.push_back({ features, true, !config_.autoChosen, config_.slot, paused,
				vote.reason == Abstain::AlternateFingering });
			if (vote.reason == Abstain::None)
				++summary_.votes;

			if (!AutoMayAct() || !auto_->Add(vote))
				return std::nullopt;

			++summary_.switches;
			return auto_->Position();
		}

		// Profiles the song's hand-labelled notes into the session pool and refits when the song was accepted. A ghost
		// song instead replaces the prompted rows of every position it recorded enough clean notes on.
		SongSummary EndSong() {
			inSong_ = false;
			targets_.clear();
			if (ghost_) {
				ghost_ = false;
				StoreGhostRows();
				return std::exchange(summary_, {});
			}

			auto* training = Training(config_.instrument);
			if (model_.trained && training && !songNotes_.empty()) {
				auto pool = PickupTrainingFile::SongPool(*training, config_.pickupSwitch);
				summary_.profile = PickupSessionProfile::CollectSong(model_, songNotes_, pool);
				if (summary_.profile.verdict == PickupSessionProfile::Verdict::Added) {
					PickupTrainingFile::StoreSongPool(*training, config_.pickupSwitch, pool);
					trainingChanged_ = true;
					Refit();
				}
			}

			songNotes_.clear();
			return std::exchange(summary_, {});
		}

		const Progress& CurrentProgress() const noexcept { return progress_; }
		const PickupPositionModel::Model& FittedModel() const noexcept { return model_; }
		const PickupTrainingFile::TrainingFile& Stored() const noexcept { return training_; }

		// True once after the training changed, so the caller saves it.
		bool TakeTrainingChanged() noexcept { return std::exchange(trainingChanged_, false); }

		// The last ghost song's recordings, once.
		std::optional<GhostResult> TakeGhostResult() { return std::exchange(ghostDone_, std::nullopt); }

	private:
		PickupTrainingFile::InstrumentTraining* Training(std::uint32_t instrument) noexcept {
			for (auto& training : training_.instruments) {
				if (training.instrument == instrument)
					return &training;
			}

			return nullptr;
		}

		void Refit() {
			model_ = {};
			progress_ = {};
			progress_.slots = InstrumentPolicy::PositionCount(config_.pickupSwitch);
			const auto* training = Training(config_.instrument);
			if (config_.eligible && training)
				model_ = PickupPositionModel::Fit(PickupTrainingFile::ModelRows(*training, config_.pickupSwitch));

			auto_.emplace(model_, config_.slot);
			if (!model_.trained)
				return;

			const auto prompted = PickupTrainingFile::PromptedRows(*training, config_.pickupSwitch);
			const auto pool = PickupTrainingFile::SongPool(*training, config_.pickupSwitch);
			progress_.trained = true;
			progress_.autoAvailable = PickupSessionProfile::AutoAvailable(model_, prompted, pool);
			for (std::size_t slot = 0; slot < progress_.slots; ++slot) {
				const auto position = static_cast<std::uint8_t>(slot);
				auto& shown = progress_.slot[slot];
				shown.weight = PickupSessionProfile::TrainingWeight(prompted, pool, position);
				shown.songs = pool.acceptedSongs[slot];
				shown.ready = PickupSessionProfile::PositionReady(shown.weight, shown.songs);
			}
		}

		// Auto acts only when the player turned it on, every trained position is ready, and the current position is
		// one the model knows: on an untrained position every vote would be against it.
		bool AutoMayAct() const noexcept {
			if (!config_.autoOn || !progress_.autoAvailable || !auto_)
				return false;

			for (std::size_t c = 0; c < model_.classes; ++c) {
				if (model_.positions[c] == auto_->Position())
					return true;
			}

			return false;
		}

		std::pair<PickupPositionModel::NoteFeatures, PickupPositionModel::Vote> Measure(const PickupSongNotes::Target& target,
			std::span<const float> window, std::uint32_t sampleRate) {
			PickupPositionModel::NoteInput input{};
			input.samples = window;
			input.sampleRate = static_cast<float>(sampleRate);
			input.chord = target.abstain || target.string >= static_cast<int>(openMidi_.size());
			const int string = input.chord ? 0 : target.string;
			input.expectedF0 = PickupSongNotes::MidiHz(static_cast<float>(openMidi_[static_cast<std::size_t>(string)] + target.fret));
			input.vibratingLengthMm = PickupPositionModel::VibratingLengthMm(kScaleLengthMm, target.fret);

			const auto features = extractor_.Extract(input);
			auto vote = PickupPositionModel::Classify(model_, features);
			const PickupAutoSwitch::Fretboard board{ openHz_, kScaleLengthMm, 0, kHighestFret };
			PickupAutoSwitch::GuardAlternateFingering(model_, extractor_, features, board, { string, target.fret },
				auto_->Position(), vote);
			return { features, vote };
		}

		// The cell table labels the note; the features use the cell's string and fret in E standard.
		void RecordGhostNote(const PickupNotes::Segment& segment, std::uint32_t sampleRate) {
			const auto label = PickupGhostChart::LabelAt(segment.onsetSongTime);
			const auto window = PickupNotes::ClassifierWindow(segment, sampleRate);
			if (!label || window.empty() || ghostSeen_[label->block][label->cell])
				return;

			ghostSeen_[label->block][label->cell] = true;
			PickupPositionModel::NoteInput input{};
			input.samples = window;
			input.sampleRate = static_cast<float>(sampleRate);
			input.expectedF0 = PickupSongNotes::MidiHz(static_cast<float>(openMidi_[static_cast<std::size_t>(label->string)] + label->fret));
			input.vibratingLengthMm = PickupPositionModel::VibratingLengthMm(kScaleLengthMm, label->fret);
			const auto features = extractor_.Extract(input);

			auto& rows = ghostRows_[label->physicalPosition];
			if (features.reason == Abstain::None && rows.size() < PickupTrainingFile::kMaximumPromptedRows)
				rows.push_back(features.values);
			ghostResult_.notes.push_back({ *label, std::vector<float>(segment.samples.begin(), segment.samples.end()),
				features.reason });
			ghostResult_.sampleRate = sampleRate;
		}

		void StoreGhostRows() {
			auto& training = PickupTrainingFile::FindOrAdd(training_, ghostResult_.instrument);
			for (std::size_t position = 0; position < ghostRows_.size(); ++position) {
				ghostResult_.rows[position] = ghostRows_[position].size();
				if (ghostRows_[position].size() < PickupPositionModel::kMinimumRowsPerPosition)
					continue;

				training.positions[position].prompted = std::move(ghostRows_[position]);
				ghostResult_.stored[position] = true;
				trainingChanged_ = true;
			}

			ghostDone_ = std::move(ghostResult_);
			ghostResult_ = {};
			if (trainingChanged_)
				Refit();
		}

		PickupTrainingFile::TrainingFile training_;
		bool trainingChanged_ = false;
		Config config_{};
		bool configured_ = false;
		PickupPositionModel::Model model_{};
		std::optional<PickupAutoSwitch::AutoSwitch> auto_;
		Progress progress_{};
		PickupPositionModel::Extractor extractor_{};

		bool inSong_ = false;
		std::vector<PickupSongNotes::Target> targets_;
		std::array<int, 6> openMidi_{ 40, 45, 50, 55, 59, 64 };
		std::array<float, 6> openHz_{};
		std::vector<PickupSessionProfile::SongNote> songNotes_;
		SongSummary summary_{};

		bool ghostArmed_ = false;
		bool ghost_ = false;
		std::array<std::vector<PickupPositionModel::FeatureVector>, PickupPositionModel::kMaxPositions> ghostRows_{};
		std::array<std::array<bool, PickupGhostChart::kCells.size()>, PickupGhostChart::kBlocks.size()> ghostSeen_{};
		GhostResult ghostResult_{};
		std::optional<GhostResult> ghostDone_;
	};
}
