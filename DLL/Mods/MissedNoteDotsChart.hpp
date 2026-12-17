#pragma once

#include "../SongSession.hpp"
#include <cmath>
#include <vector>

namespace MissedNoteDots {
	// The game's phrase iteration record, read straight out of the arrangement.
	struct PhraseTiming {
		int32_t phraseId;
		float start;
		float next;
		int32_t difficulty[3];
	};
	static_assert(sizeof(PhraseTiming) == 24);

	inline constexpr size_t kMaxPhraseTimings = 4096;

	// Both split-screen skylines share the same textures. Only draw when ownership is unambiguous.
	inline uintptr_t GetSoloChart() {
		const auto player = SongSession::GetActiveGamePointer();
		if (!SongSession::IsSongPlayer(SongSession::ReadPointer(player, 0)))
			return 0;

		return SongSession::ReadPointer(player, 0x78);
	}

	// September 2022 and Learn & Play use the same chart offsets.
	// Keep a usable length for linear placement if the optional phrase map is invalid.
	inline bool ReadChart(uintptr_t chart, float& length, std::vector<PhraseTiming>& phrases) {
		constexpr uintptr_t kSongLength = 0x148;
		constexpr uintptr_t kPhraseTimings = 0x64;
		phrases.clear();
		length = 0.f;
		if (!chart || chart > UINTPTR_MAX - kSongLength)
			return false;

		float seconds;
		if (!MemUtil::TryRead(chart + kSongLength, seconds))
			return false;

		if (!std::isfinite(seconds) || seconds <= 0.f || seconds > 7200.f)
			return false;

		length = seconds;
		struct Range { uintptr_t begin, end, capacity; } range{};
		if (!MemUtil::TryRead(chart + kPhraseTimings, range))
			return true;

		const bool validRange = range.begin >= 0x10000 && range.end > range.begin && range.end <= range.capacity;
		if (!validRange)
			return true;

		const size_t bytes = range.end - range.begin;
		if (bytes % sizeof(PhraseTiming) || bytes / sizeof(PhraseTiming) > kMaxPhraseTimings)
			return true;

		phrases.resize(bytes / sizeof(PhraseTiming));
		if (!MemUtil::TryReadBytes(range.begin, phrases.data(), bytes)) {
			phrases.clear();
			return true;
		}

		for (const auto& phrase : phrases) {
			if (!std::isfinite(phrase.start) || !std::isfinite(phrase.next) || phrase.next < phrase.start) {
				phrases.clear();
				break;
			}
		}
		return true;
	}
}
