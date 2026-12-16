#pragma once

#include <cstdint>

// The one hook on the game's reference builder, which turns an arrangement's cent offset into note detection's
// reference and stamps it into the detection object. rsmods.detection shifts what it builds, and on Learn & Play
// SongTuning learns each route's detection object from it, so both go through this hook rather than each patching
// the function.
namespace ReferenceBuilderHook {
	// MainThread. Detours the builder's entry the first time, after checking the function's bytes on this game build.
	// Returns whether the hook is in place; an unknown build gets none.
	bool Install();

	// MainThread, every tick. Sorts recorded stamps into players and, once a mod has shifted detection, keeps each
	// player's stamped reference at its target.
	void Tick();

	namespace Detail {
		// The builder past the detour.
		extern std::uintptr_t original;

		// The game's loading thread: never allocates, locks or logs. Returns the cents to build with.
		std::int32_t __cdecl OnBuilt(std::uintptr_t detection, std::int32_t cents) noexcept;

		// Entered in place of the builder's first instruction.
		void Stub();
	}
}
