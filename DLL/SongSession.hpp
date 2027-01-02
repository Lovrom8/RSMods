#pragma once

#include "GameState.hpp"
#include "MemUtil.hpp"
#include "Offsets.hpp"
#include "GameReads/SongSessionReads.hpp"
#include <Windows.h>
#include <cstdint>

// The game's session as the running game lays it out. The walk itself is in GameReads/SongSessionReads.hpp.
namespace SongSession {
	using Framework::GameAddress;

	// The pointer at object + offset, or 0 when either is below 64 KB or the read fails.
	inline uintptr_t ReadPointer(uintptr_t object, uintptr_t offset) {
		return MemUtil::LiveMemory().ReadPointer(static_cast<GameAddress>(object), static_cast<GameAddress>(offset)).value_or(0);
	}

	// Read from Offsets on every call: the version's addresses are only known once the game is identified.
	inline SongSessionReads::SessionLayout Layout() {
		SongSessionReads::SessionLayout layout;
		layout.root = static_cast<GameAddress>(Offsets::ptr_sessionRoot);
		layout.splitScreenTypes = {
			static_cast<GameAddress>(Offsets::ptr_multiplayerSessionVTable),
			static_cast<GameAddress>(Offsets::ptr_multiplayerLearnASongVTable),
			static_cast<GameAddress>(Offsets::ptr_multiplayerHeadToHeadVTable),
			static_cast<GameAddress>(Offsets::ptr_multiplayerDuetVTable),
		};
		layout.songPlayerTypes = {
			static_cast<GameAddress>(Offsets::ptr_songPlayerVTable),
			static_cast<GameAddress>(Offsets::ptr_learnASongPlayerVTable),
			static_cast<GameAddress>(Offsets::ptr_scoreAttackPlayerVTable),
			static_cast<GameAddress>(Offsets::ptr_lessonPlayerVTable),
		};
		return layout;
	}

	// Check the vtable without calling into an object the game thread can release.
	inline bool IsSplitScreen(uintptr_t vtable) {
		return SongSessionReads::IsOneOf(static_cast<GameAddress>(vtable), Layout().splitScreenTypes);
	}

	inline bool IsSongPlayer(uintptr_t vtable) {
		return SongSessionReads::IsOneOf(static_cast<GameAddress>(vtable), Layout().songPlayerTypes);
	}

	inline uintptr_t GetActiveGamePointer() {
		return SongSessionReads::ActiveGame(MemUtil::LiveMemory(), Layout().root);
	}

	// Player indices are zero-based, with player one as the default.
	inline uintptr_t GetCurrentPlayerPointer(unsigned playerIndex = 0) {
		return SongSessionReads::CurrentPlayer(MemUtil::LiveMemory(), Layout(), playerIndex);
	}

	inline uintptr_t GetChart(unsigned playerIndex = 0) {
		return SongSessionReads::Chart(MemUtil::LiveMemory(), Layout(), playerIndex);
	}

	// Read the player's clock directly. The beat display receives a copy each frame.
	inline bool TryGetSongTimeForPlayer(uintptr_t player, float& seconds) {
		const auto current = SongSessionReads::SongTime(MemUtil::LiveMemory(), static_cast<GameAddress>(player));
		if (!current)
			return false;

		seconds = *current;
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
		return SongSessionReads::NoteData(MemUtil::LiveMemory(), static_cast<GameAddress>(player),
			static_cast<GameAddress>(playerType), static_cast<GameAddress>(componentType));
	}

	inline uintptr_t GetNoteData(bool scoreAttack, unsigned playerIndex = 0) {
		return GetNoteDataForPlayer(GetCurrentPlayerPointer(playerIndex), scoreAttack);
	}

	inline std::optional<SongSessionReads::SongSpeed> GetRiffRepeaterSpeed(unsigned playerIndex = 0) {
		return SongSessionReads::RiffRepeaterSpeed(MemUtil::LiveMemory(),
			static_cast<GameAddress>(GetCurrentPlayerPointer(playerIndex)),
			static_cast<GameAddress>(Offsets::ptr_timeStretchComponentVTable));
	}

	inline bool ScoredOnlySinceRestart(uintptr_t playerComponent) {
		const auto player = ReadPointer(playerComponent, SongSessionReads::kComponentOwner);
		return SongSessionReads::ScoredOnlySinceRestart(MemUtil::LiveMemory(), static_cast<GameAddress>(player),
			static_cast<GameAddress>(Offsets::ptr_learnASongCountersVTable));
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
