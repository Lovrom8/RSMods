#pragma once

// The ghost song's calibration chart (GHOST_CHART_2026-12-30.md, rsmodsghost_cells.csv): three blocks of the same 36
// single notes, one block per pickup position, E standard. The cell table, not the measured pitch, labels each note
// with its position, string and fret. Portable.

#include "PickupSongNotes.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace PickupGhostChart {
	struct Cell {
		// Seconds after the block's first note.
		float offset = 0.0f;
		// 0 is the low E string.
		int string = 0;
		int fret = 0;
	};

	struct Block {
		float firstNote = 0.0f;
		// The five-way position the block is played on (InstrumentPolicy::PhysicalPosition).
		std::size_t physicalPosition = 0;
	};

	inline constexpr std::array<Cell, 36> kCells{ {
		{ 0.0f, 0, 0 }, { 1.4f, 0, 3 }, { 2.8f, 1, 0 }, { 4.2f, 1, 3 }, { 5.6f, 2, 0 }, { 7.0f, 2, 3 },
		{ 8.4f, 3, 0 }, { 9.8f, 3, 3 }, { 11.2f, 4, 0 }, { 12.6f, 4, 3 }, { 14.0f, 5, 0 }, { 15.4f, 5, 3 },
		{ 18.2f, 0, 6 }, { 19.6f, 0, 9 }, { 21.0f, 1, 6 }, { 22.4f, 1, 9 }, { 23.8f, 2, 6 }, { 25.2f, 2, 9 },
		{ 26.6f, 3, 6 }, { 28.0f, 3, 9 }, { 29.4f, 4, 6 }, { 30.8f, 4, 9 }, { 32.2f, 5, 6 }, { 33.6f, 5, 9 },
		{ 36.4f, 0, 12 }, { 37.8f, 1, 12 }, { 39.2f, 2, 12 }, { 40.6f, 3, 12 }, { 42.0f, 4, 12 }, { 43.4f, 5, 12 },
		{ 46.2f, 3, 15 }, { 47.6f, 3, 17 }, { 49.0f, 4, 15 }, { 50.4f, 4, 17 }, { 51.8f, 5, 15 }, { 53.2f, 5, 17 },
	} };

	// NECK, MIDDLE and BRIDGE. A three-way guitar's middle is both pickups, its five-way middle position.
	inline constexpr std::array<Block, 3> kBlocks{ { { 11.2f, 0 }, { 71.4f, 2 }, { 131.6f, 4 } } };

	// Cells are 1.4 s apart or more, so an onset this close to one is that note.
	inline constexpr float kCellReachSeconds = 0.3f;
	// The quiet stretch of each block's count-in, before its first note: the noise clip of that position.
	inline constexpr float kNoiseFromBeforeFirstNote = 1.4f;
	inline constexpr float kNoiseUntilBeforeFirstNote = 0.2f;

	struct Label {
		std::size_t block = 0;
		std::size_t cell = 0;
		std::size_t physicalPosition = 0;
		int string = 0;
		int fret = 0;
	};

	inline std::optional<Label> LabelAt(double songTime) noexcept {
		if (!std::isfinite(songTime))
			return std::nullopt;

		for (std::size_t b = 0; b < kBlocks.size(); ++b) {
			for (std::size_t c = 0; c < kCells.size(); ++c) {
				const double time = kBlocks[b].firstNote + kCells[c].offset;
				if (std::fabs(songTime - time) <= kCellReachSeconds)
					return Label{ b, c, kBlocks[b].physicalPosition, kCells[c].string, kCells[c].fret };
			}
		}

		return std::nullopt;
	}

	// The block whose noise clip is being played at this song time.
	inline std::optional<std::size_t> NoiseBlockAt(double songTime) noexcept {
		for (std::size_t b = 0; b < kBlocks.size(); ++b) {
			const double from = kBlocks[b].firstNote - kNoiseFromBeforeFirstNote;
			const double until = kBlocks[b].firstNote - kNoiseUntilBeforeFirstNote;
			if (songTime >= from && songTime < until)
				return b;
		}

		return std::nullopt;
	}

	// The loaded chart is the ghost chart: every calibration cell is a plain target at its time, string and fret.
	inline bool IsGhostChart(std::span<const PickupSongNotes::Target> targets) noexcept {
		for (const Block& block : kBlocks) {
			for (const Cell& cell : kCells) {
				const double time = block.firstNote + cell.offset;
				const auto* target = PickupSongNotes::TargetFor(targets, time + 0.05);
				const bool matches = target && std::fabs(target->time - time) < 0.01f && !target->abstain
					&& target->string == cell.string && target->fret == cell.fret;
				if (!matches)
					return false;
			}
		}

		return true;
	}
}
