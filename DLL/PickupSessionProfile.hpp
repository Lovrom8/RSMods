#pragma once

// Session-end profiling: after a song, picks the notes that may refine the pickup model. Only notes the chart
// labels with string and fret, played on a position the player chose by hand, that pass the abstain rules and sit
// inside the calibration distribution qualify. They go to a capped pool kept apart from the prompted training and
// fitted at a lower weight. A song whose notes disagree with the model is rejected whole: the player probably
// switched without saying. So is a song during which Auto paused for changed input: the model no longer describes
// what the player hears. Pure policy, portable.

#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace PickupSessionProfile {
	inline constexpr std::size_t kMaximumRowsPerPosition = 24;
	inline constexpr float kPoolWeight = 0.5f;
	inline constexpr std::size_t kMinimumJudgedNotes = 8;
	// More than this share of confident votes against the selected position rejects the song.
	inline constexpr float kMaximumDisagreement = 0.25f;

	// Auto stays unavailable until every position the model knows has enough confirmed training: this many
	// accepted songs played on it by hand, or this much row weight (a prompted row weighs 1, a pool row kPoolWeight).
	inline constexpr std::size_t kSongsForAuto = 3;
	inline constexpr float kWeightForAuto = 30.0f;
	// An accepted song counts towards a position once it added this many rows there.
	inline constexpr std::size_t kRowsForSongCount = kMinimumJudgedNotes;

	// One note of a finished song, as the recorder saw it.
	struct SongNote {
		PickupPositionModel::NoteFeatures features{};
		// The chart supplied string and fret, so the features used the right vibrating length.
		bool charted = false;
		// The position was set by the player; a position Auto chose never labels a row.
		bool manualPosition = false;
		std::uint8_t position = 0;
		// Auto was paused for changed input (PickupAutoSwitch::State::InputChanged) when this note was played.
		bool inputChanged = false;
		// The live alternate-fingering guard abstained: the note was probably fretted on another string.
		bool alternateFingering = false;
	};

	// Oldest rows are replaced first once a position is full, so the pool follows the current setup.
	struct Pool {
		std::array<std::vector<PickupPositionModel::FeatureVector>, PickupPositionModel::kMaxPositions> rows{};
		std::array<std::size_t, PickupPositionModel::kMaxPositions> next{};
		std::array<std::size_t, PickupPositionModel::kMaxPositions> acceptedSongs{};
	};

	enum class Verdict : std::uint8_t { Added, Untrained, TooFewNotes, Disagreed, InputChanged };

	struct SongResult {
		Verdict verdict = Verdict::Untrained;
		std::size_t eligible = 0;
		std::size_t disagreeing = 0;
		std::size_t added = 0;
		std::array<std::size_t, PickupPositionModel::kMaxPositions> addedPerPosition{};
	};

	inline bool Eligible(const SongNote& note, const PickupPositionModel::Vote& vote) noexcept {
		using PickupPositionModel::Abstain;
		const bool labelled = note.charted && note.manualPosition && note.position < PickupPositionModel::kMaxPositions;
		const bool clean = note.features.reason == Abstain::None && !note.alternateFingering;
		const bool inCalibration = vote.reason == Abstain::None || vote.reason == Abstain::LowConfidence;
		return labelled && clean && inCalibration;
	}

	inline void AddToPool(Pool& pool, std::uint8_t position, const PickupPositionModel::FeatureVector& values) {
		auto& rows = pool.rows[position];
		if (rows.size() < kMaximumRowsPerPosition) {
			rows.push_back(values);
			return;
		}

		rows[pool.next[position]] = values;
		pool.next[position] = (pool.next[position] + 1) % kMaximumRowsPerPosition;
	}

	// Judges the song as a whole first and touches the pool only when it is accepted.
	inline SongResult CollectSong(const PickupPositionModel::Model& model, std::span<const SongNote> notes, Pool& pool) {
		SongResult result{};
		if (!model.trained)
			return result;

		const bool inputChanged = std::any_of(notes.begin(), notes.end(),
			[](const SongNote& note) { return note.inputChanged; });
		if (inputChanged) {
			result.verdict = Verdict::InputChanged;
			return result;
		}

		std::vector<const SongNote*> eligible;
		for (const SongNote& note : notes) {
			const PickupPositionModel::Vote vote = PickupPositionModel::Classify(model, note.features);
			if (!Eligible(note, vote))
				continue;

			eligible.push_back(&note);
			const bool confidentAgainst = vote.reason == PickupPositionModel::Abstain::None && vote.position != note.position;
			if (confidentAgainst)
				++result.disagreeing;
		}
		result.eligible = eligible.size();

		if (result.eligible < kMinimumJudgedNotes) {
			result.verdict = Verdict::TooFewNotes;
			return result;
		}

		const float disagreement = static_cast<float>(result.disagreeing) / static_cast<float>(result.eligible);
		if (disagreement > kMaximumDisagreement) {
			result.verdict = Verdict::Disagreed;
			return result;
		}

		for (const SongNote* note : eligible) {
			AddToPool(pool, note->position, note->features.values);
			++result.addedPerPosition[note->position];
		}

		for (std::size_t position = 0; position < pool.acceptedSongs.size(); ++position) {
			if (result.addedPerPosition[position] >= kRowsForSongCount)
				++pool.acceptedSongs[position];
		}

		result.added = eligible.size();
		result.verdict = Verdict::Added;
		return result;
	}

	inline bool PositionReady(float trainingWeight, std::size_t acceptedSongs) noexcept {
		return trainingWeight >= kWeightForAuto || acceptedSongs >= kSongsForAuto;
	}

	inline float TrainingWeight(std::span<const PickupPositionModel::Row> prompted, const Pool& pool, std::uint8_t position) {
		float weight = kPoolWeight * static_cast<float>(pool.rows[position].size());
		for (const auto& row : prompted) {
			if (row.position == position)
				weight += row.weight;
		}

		return weight;
	}

	// Auto may switch only on a trained model whose every position has enough confirmed training.
	inline bool AutoAvailable(const PickupPositionModel::Model& model, std::span<const PickupPositionModel::Row> prompted,
		const Pool& pool) {
		if (!model.trained)
			return false;

		for (std::size_t c = 0; c < model.classes; ++c) {
			const std::uint8_t position = model.positions[c];
			if (!PositionReady(TrainingWeight(prompted, pool, position), pool.acceptedSongs[position]))
				return false;
		}

		return true;
	}

	// The fit's input: prompted rows at full weight, then the pool at kPoolWeight.
	inline std::vector<PickupPositionModel::Row> WithPool(std::vector<PickupPositionModel::Row> rows, const Pool& pool) {
		for (std::size_t position = 0; position < pool.rows.size(); ++position) {
			for (const auto& values : pool.rows[position])
				rows.push_back({ values, static_cast<std::uint8_t>(position), kPoolWeight });
		}

		return rows;
	}
}
