#pragma once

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
	};
}
