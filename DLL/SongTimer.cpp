#include "stdafx.h"
#include "SongSession.hpp"
#include "SongTimer.hpp"

#include <chrono>
#include <format>

/// <summary>
/// Convert time stored as a float of seconds, to h:m:s
/// </summary>
/// <param name="timeInSeconds"> - Float containing number of seconds elapsed.</param>
/// <returns>std::string of time in "h:m:s" format.</returns>
std::string SongTimer::FormatTime(float timeInSeconds)
{
	using namespace std::chrono;

	const auto dur = duration_cast<seconds>(duration<float>(timeInSeconds));
	const auto h = duration_cast<hours>(dur);
	const auto m = duration_cast<minutes>(dur % hours(1));
	const auto s = duration_cast<seconds>(dur % minutes(1));

	if (h.count() > 0)
	{
		return std::format("{:02}h:{:02}m:{:02}s", h.count(), m.count(), s.count());
	}

	return std::format("{:02}m:{:02}s", m.count(), s.count());
}

void SongTimer::SetGreyNoteTimer(float timeInSeconds) {
	const auto player = SongSession::GetCurrentPlayerPointer();
	constexpr uintptr_t kGreyNoteTimerOffset = 0x3DC;
	if (!player || player > UINTPTR_MAX - kGreyNoteTimerOffset)
		return;

	// In split screen, player two copies this boundary from player one.
	auto* timer = reinterpret_cast<volatile float*>(player + kGreyNoteTimerOffset);
	__try {
		if (*timer != timeInSeconds && SongSession::GetCurrentPlayerPointer() == player)
			*timer = timeInSeconds;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		// The game can release the player between the pointer lookup and the write.
	}
}

/// <summary>
/// Gets how long the countdown will last for from start to end, between songs, in NSP.
/// </summary>
/// <returns>The amount of time it takes to go from song 1 to song 2.</returns>
double SongTimer::GetNonStopPlayTimer()
{
	return *(double*)Offsets::ptr_NonStopPlayPreSongTimer.Get();
}

/// <summary>
/// Sets the amount of time between song 1 and song 2 in NSP.
/// </summary>
/// <param name="NewTimer"> - New time to set</param>
void SongTimer::SetNonStopPlayTimer(double NewTimer)
{
	MemUtil::SetStaticValue(Offsets::ptr_NonStopPlayPreSongTimer, NewTimer, sizeof(NewTimer));
}
