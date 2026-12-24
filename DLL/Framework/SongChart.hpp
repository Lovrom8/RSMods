#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "../Plugin/include/RSModsChart.h"

namespace Framework {
	// An arrangement as rsmods.chart hands it out. Each element's structSize is that of this build.
	struct SongChart {
		float length = 0.0f;
		std::vector<RSChartBeat> beats;
		std::vector<RSChartSection> sections;
		std::vector<RSChartPhrase> phrases;
		// Every phrase's at its hardest level, by time.
		std::vector<RSChartNote> notes;
		std::vector<RSChartChord> chords;
		// The notes of each level, each of which belongs to one of the phrases.
		std::vector<std::vector<RSChartNote>> levels;
	};

	// The notes when each phrase is played at its level in `phraseLevels`, by time.
	inline std::vector<RSChartNote> NotesAt(const SongChart& chart, std::span<const std::int32_t> phraseLevels) {
		std::vector<RSChartNote> notes;
		for (std::size_t level = 0; level < chart.levels.size(); ++level) {
			for (const RSChartNote& note : chart.levels[level]) {
				const auto phrase = static_cast<std::size_t>(note.phrase);
				if (phrase < phraseLevels.size() && phraseLevels[phrase] == static_cast<std::int32_t>(level))
					notes.push_back(note);
			}
		}

		std::ranges::stable_sort(notes, {}, &RSChartNote::time);
		return notes;
	}
}
