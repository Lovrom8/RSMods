#pragma once

#include "../Framework/GameMemory.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

// The walk from the game's session to the song player, its chart, its clock and its scoring component, written against
// GameMemory so a test can lay the session out. Every function returns 0 (or nullopt) when a link is missing, which is
// the normal state outside a song.
namespace SongSessionReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	inline std::optional<GameAddress> TransientDatabase(const GameMemory& memory, GameAddress root) {
		const auto database = memory.ReadPointer(root, 0);
		if (!database) return std::nullopt;

		return memory.ReadPointer(*database, 0x14);
	}

	// What tells the session's objects apart. SongSession fills it from Offsets for the running game version.
	struct SessionLayout {
		// The global that points at the session service.
		GameAddress root = 0;
		// Vtables of the split-screen games, which hold one song player per player.
		std::array<GameAddress, 4> splitScreenTypes{};
		// Vtables of the song players: song, Learn a Song, Score Attack and lesson.
		std::array<GameAddress, 4> songPlayerTypes{};
	};

	inline constexpr GameAddress kServiceSession = 0x10;
	inline constexpr GameAddress kSessionActiveGame = 0x50;
	// A split-screen game's song player for player one and for player two.
	inline constexpr std::array<GameAddress, 2> kSplitScreenPlayer{ 0x30, 0x34 };
	inline constexpr GameAddress kPlayerComponents = 0x18;
	inline constexpr GameAddress kPlayerChart = 0x78;
	inline constexpr GameAddress kPlayerSongTime = 0x3B4;
	// A component points back at the song player that owns it.
	inline constexpr GameAddress kComponentOwner = 0xC;
	// Riff Repeater's song speed in percent, in the time stretch component.
	inline constexpr GameAddress kTimeStretchSpeed = 0x28;
	inline constexpr GameAddress kTimeStretchRequestedSpeed = 0x1C;
	inline constexpr GameAddress kSectionsHitSinceRestart = 0x174;
	inline constexpr GameAddress kSectionsAccurateSinceRestart = 0x1A4;
	inline constexpr GameAddress kKeptSectionsHit = 0x2F8;
	inline constexpr GameAddress kKeptSectionsAccurate = 0x328;

	// The pointer at object + offset, or 0; see GameMemory::ReadPointer.
	inline GameAddress Pointer(const GameMemory& memory, GameAddress object, GameAddress offset) {
		return memory.ReadPointer(object, offset).value_or(0);
	}

	template <size_t N>
	bool IsOneOf(GameAddress vtable, const std::array<GameAddress, N>& types) {
		return vtable && std::find(types.begin(), types.end(), vtable) != types.end();
	}

	// The game the session is running: a song player, or a split-screen game holding two.
	inline GameAddress ActiveGame(const GameMemory& memory, GameAddress root) {
		const GameAddress service = Pointer(memory, root, 0);
		const GameAddress session = Pointer(memory, service, kServiceSession);
		return Pointer(memory, session, kSessionActiveGame);
	}

	// The song player of player one (index 0) or, in split screen, player two (index 1). 0 outside a song.
	inline GameAddress CurrentPlayer(const GameMemory& memory, const SessionLayout& layout, unsigned playerIndex) {
		if (playerIndex >= kSplitScreenPlayer.size())
			return 0;

		GameAddress player = ActiveGame(memory, layout.root);
		GameAddress vtable = Pointer(memory, player, 0);
		if (IsOneOf(vtable, layout.splitScreenTypes)) {
			player = Pointer(memory, player, kSplitScreenPlayer[playerIndex]);
			vtable = Pointer(memory, player, 0);
		}
		else if (playerIndex != 0) {
			return 0;
		}

		return IsOneOf(vtable, layout.songPlayerTypes) ? player : 0;
	}

	inline GameAddress Chart(const GameMemory& memory, const SessionLayout& layout, unsigned playerIndex) {
		return Pointer(memory, CurrentPlayer(memory, layout, playerIndex), kPlayerChart);
	}

	// The player's song clock in seconds, or nullopt when there is no player or the clock isn't a number.
	inline std::optional<float> SongTime(const GameMemory& memory, GameAddress player) {
		const bool wraps = player > (std::numeric_limits<GameAddress>::max)() - kPlayerSongTime;
		if (!player || wraps)
			return std::nullopt;

		const auto seconds = memory.Read<float>(player + kPlayerSongTime);
		if (!seconds || !std::isfinite(*seconds))
			return std::nullopt;

		return seconds;
	}

	// The player's component of type componentType, or 0. Multiplayer can omit components, so the vector is searched
	// rather than indexed.
	inline GameAddress FindComponent(const GameMemory& memory, GameAddress player, GameAddress componentType) {
		if (!componentType)
			return 0;

		const GameAddress components = Pointer(memory, player, kPlayerComponents);
		const bool wraps = components > (std::numeric_limits<GameAddress>::max)() - 4;
		if (!components || wraps)
			return 0;

		const auto range = memory.Read<std::array<GameAddress, 2>>(components + 4);
		if (!range)
			return 0;

		// Each entry is eight bytes with the component pointer second; a real player has a few dozen.
		constexpr GameAddress kEntrySize = 8;
		constexpr GameAddress kMaxEntries = 64;
		const auto [begin, end] = *range;
		const bool ordered = begin >= Framework::kLowestGameObject && end > begin;
		const bool wholeEntries = ordered && (end - begin) % kEntrySize == 0 && (end - begin) / kEntrySize <= kMaxEntries;
		if (!wholeEntries)
			return 0;

		for (GameAddress entry = begin; entry < end; entry += kEntrySize) {
			const GameAddress component = Pointer(memory, entry, 4);
			const bool ownedByPlayer = Pointer(memory, component, kComponentOwner) == player;
			if (Pointer(memory, component, 0) == componentType && ownedByPlayer)
				return component;
		}

		return 0;
	}

	// The player's scoring component of type componentType. 0 unless the player is of playerType.
	inline GameAddress NoteData(const GameMemory& memory, GameAddress player, GameAddress playerType,
		GameAddress componentType) {
		if (!playerType || Pointer(memory, player, 0) != playerType)
			return 0;

		return FindComponent(memory, player, componentType);
	}

	struct SongSpeed {
		float requested = 0.f;
		float current = 0.f;
	};

	// Riff Repeater's song speed in percent, or nullopt when the player has no time stretch component.
	inline std::optional<SongSpeed> RiffRepeaterSpeed(const GameMemory& memory, GameAddress player, GameAddress componentType) {
		const GameAddress component = FindComponent(memory, player, componentType);
		if (!component)
			return std::nullopt;

		const auto current = memory.Read<float>(component + kTimeStretchSpeed);
		const auto requested = memory.Read<float>(component + kTimeStretchRequestedSpeed);
		if (!current || !std::isfinite(*current) || !requested)
			return std::nullopt;

		return SongSpeed{ *requested, *current };
	}

	inline bool ScoredOnlySinceRestart(const GameMemory& memory, GameAddress player, GameAddress componentType) {
		const GameAddress component = FindComponent(memory, player, componentType);
		if (!component)
			return false;

		const auto hit = memory.Read<std::uint32_t>(component + kSectionsHitSinceRestart);
		const auto keptHit = memory.Read<std::uint32_t>(component + kKeptSectionsHit);
		const auto accurate = memory.Read<std::uint32_t>(component + kSectionsAccurateSinceRestart);
		const auto keptAccurate = memory.Read<std::uint32_t>(component + kKeptSectionsAccurate);
		const bool readable = hit && keptHit && accurate && keptAccurate;

		return readable && *hit == *keptHit && *accurate == *keptAccurate;
	}
}
