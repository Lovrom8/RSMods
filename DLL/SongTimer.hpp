#pragma once

#include <string>

namespace SongTimer {
	std::string FormatTime(float timeInSeconds);
	// Sets the song time before which notes are greyed out.
	void SetGreyNoteTimer(float timeInSeconds);
	double GetNonStopPlayTimer();
	void SetNonStopPlayTimer(double NewTimer);
}
