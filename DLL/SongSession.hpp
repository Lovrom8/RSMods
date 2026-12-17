#pragma once

#include "GameState.hpp"
#include "MemUtil.hpp"
#include "Offsets.hpp"
#include <Windows.h>
#include <cstdint>
#include <cmath>

namespace SongSession {
	inline uintptr_t ReadPointer(uintptr_t object, uintptr_t offset) {
		if (object < 0x10000 || object > UINTPTR_MAX - offset)
			return 0;

		uintptr_t result;
		if (!MemUtil::TryRead(object + offset, result) || result < 0x10000)
			return 0;

		return result;
	}

	// Check the vtable without calling into an object the game thread can release.
	inline bool IsSplitScreen(uintptr_t vtable) {
		return vtable && (vtable == Offsets::ptr_multiplayerSessionVTable ||
			vtable == Offsets::ptr_multiplayerLearnASongVTable ||
			vtable == Offsets::ptr_multiplayerHeadToHeadVTable ||
			vtable == Offsets::ptr_multiplayerDuetVTable);
	}

	inline bool IsSongPlayer(uintptr_t vtable) {
		return vtable && (vtable == Offsets::ptr_songPlayerVTable ||
			vtable == Offsets::ptr_learnASongPlayerVTable ||
			vtable == Offsets::ptr_scoreAttackPlayerVTable ||
			vtable == Offsets::ptr_lessonPlayerVTable);
	}

	inline uintptr_t GetActiveGamePointer() {
		const auto service = ReadPointer(Offsets::ptr_sessionRoot, 0);
		const auto session = ReadPointer(service, 0x10);
		return ReadPointer(session, 0x50);
	}

	// Player indices are zero-based, with player one as the default.
	inline uintptr_t GetCurrentPlayerPointer(unsigned playerIndex = 0) {
		if (playerIndex > 1)
			return 0;

		auto player = GetActiveGamePointer();
		auto vtable = ReadPointer(player, 0);
		if (IsSplitScreen(vtable)) {
			player = ReadPointer(player, playerIndex == 0 ? 0x30 : 0x34);
			vtable = ReadPointer(player, 0);
		}
		else if (playerIndex != 0) {
			return 0;
		}

		return IsSongPlayer(vtable) ? player : 0;
	}

	inline uintptr_t GetChart(unsigned playerIndex = 0) {
		return ReadPointer(GetCurrentPlayerPointer(playerIndex), 0x78);
	}

	// Read the player's clock directly. The beat display receives a copy each frame.
	inline bool TryGetSongTimeForPlayer(uintptr_t player, float& seconds) {
		float current;
		if (!player || player > UINTPTR_MAX - 0x3B4)
			return false;

		if (!MemUtil::TryRead(player + 0x3B4, current) || !std::isfinite(current))
			return false;

		seconds = current;
		return true;
	}

	inline bool TryGetSongTime(float& seconds, unsigned playerIndex = 0) {
		if (GameState::Menus::IsInPreSongTuner())
			return false;

		return TryGetSongTimeForPlayer(GetCurrentPlayerPointer(playerIndex), seconds);
	}

	inline float GetSongTime(unsigned playerIndex = 0) {
		float seconds = 0.f;
		TryGetSongTime(seconds, playerIndex);
		return seconds;
	}

	inline bool IsScoreAttackPlayer(uintptr_t player) {
		const auto vtable = ReadPointer(player, 0);
		return vtable && vtable == Offsets::ptr_scoreAttackPlayerVTable;
	}

	inline uintptr_t GetNoteDataForPlayer(uintptr_t player, bool scoreAttack) {
		const uintptr_t playerType = scoreAttack ? Offsets::ptr_scoreAttackPlayerVTable : Offsets::ptr_learnASongPlayerVTable;
		const uintptr_t componentType = scoreAttack
			? Offsets::ptr_scoreAttackCountersVTable
			: Offsets::ptr_learnASongCountersVTable;
		const bool hasExpectedTypes = playerType && componentType;
		if (!hasExpectedTypes || ReadPointer(player, 0) != playerType)
			return 0;

		struct ComponentRange {
			uintptr_t begin;
			uintptr_t end;
		};
		const auto components = ReadPointer(player, 0x18);
		ComponentRange range;
		if (!components || components > UINTPTR_MAX - 4 || !MemUtil::TryRead(components + 4, range))
			return 0;

		// Multiplayer can omit components, changing their positions in the vector.
		constexpr uintptr_t kEntrySize = 8;
		constexpr uintptr_t kMaxEntries = 64;
		if (range.begin < 0x10000 || range.end <= range.begin)
			return 0;

		const auto size = range.end - range.begin;
		if (size % kEntrySize || size / kEntrySize > kMaxEntries)
			return 0;

		for (auto entry = range.begin; entry < range.end; entry += kEntrySize) {
			const auto component = ReadPointer(entry, 4);
			if (ReadPointer(component, 0) == componentType && ReadPointer(component, 0xC) == player)
				return component;
		}

		return 0;
	}

	inline uintptr_t GetNoteData(bool scoreAttack, unsigned playerIndex = 0) {
		return GetNoteDataForPlayer(GetCurrentPlayerPointer(playerIndex), scoreAttack);
	}

	inline void ResetNoteStreak(std::string_view menu) {
		if (!GameState::Menus::IsInLearnASongModes(menu) && !GameState::Menus::IsInScoreAttackModes(menu))
			return;

		const auto player = GetCurrentPlayerPointer();
		const bool scoreAttack = IsScoreAttackPlayer(player);
		const auto data = GetNoteDataForPlayer(player, scoreAttack);
		const uintptr_t offset = scoreAttack ? 0x3C : 0x34;
		if (!data || data > UINTPTR_MAX - offset)
			return;

		const uintptr_t expected = scoreAttack ? Offsets::ptr_scoreAttackCountersVTable
			: Offsets::ptr_learnASongCountersVTable;
		if (GetCurrentPlayerPointer() != player || ReadPointer(data, 0xC) != player || ReadPointer(data, 0) != expected)
			return;

		__try {
			*reinterpret_cast<int32_t*>(data + offset) = 0;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			// The game can release the scoring component between frames.
		}
	}
}
