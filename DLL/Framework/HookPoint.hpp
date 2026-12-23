#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../Plugin/include/RSModsHooks.h"

// A place where the game's code jumps into the DLL, and what happens there on the game's own threads. HookGroups keeps
// the places and says whose callback runs; the DLL's PluginHookStub saves and restores the registers around RunHook.
namespace Framework {
	// A callback with its site's constants. Never freed: a game thread may still be in it after its mod let go of it.
	struct HookBinding {
		RSHookCallback callback = nullptr;
		void* user = nullptr;
		std::uint32_t argumentBytes = 0;
		// Addresses in this run of the game.
		std::vector<std::uint32_t> exits;

		// Set by a game thread, collected on MainThread.
		std::atomic<bool> failed{ false };
		// The exception that ended the callback, 0 if none did.
		std::atomic<std::uint32_t> exceptionCode{ 0 };
	};

	struct HookPoint {
		// Runs the replaced instructions and goes on after them. Set before the game can reach the point.
		std::uint32_t original = 0;
		// The first byte after the replaced instructions.
		std::uint32_t after = 0;
		// Null while no mod holds the point. The game then runs as if it weren't hooked.
		std::atomic<HookBinding*> binding{ nullptr };
	};

	// What the stub leaves on the game thread's stack: pushad, pushfd and the point the thunk pushed. The game's own stack
	// at the site starts right after it.
	struct HookFrame {
		std::uint32_t edi, esi, ebp, stubEsp, ebx, edx, ecx, eax;
		std::uint32_t eflags;
		// The hook's point on the way in, the address to go on at on the way out.
		std::uint32_t target;
	};
	static_assert(sizeof(HookFrame) == 40);

	// Calls the binding's callback. RSHookFailed when it crashes.
	using CallHook = RSHookNext (*)(HookBinding& binding, RSHookRegisters& registers);

	// Any game thread: never allocates, locks, logs or throws. Runs the point's callback, puts its registers and the
	// address to go on at into the frame, and returns the frame to leave by. To leave the function, that is a copy
	// further up the stack, over the return address and the arguments.
	HookFrame* RunHook(HookPoint& point, HookFrame& frame, CallHook call) noexcept;

	// The code a hook's jump leads to: push `point`, then jump to the stub, whose address is stored at `stubPointer`.
	inline constexpr std::size_t kHookThunkSize = 11;
	std::array<std::uint8_t, kHookThunkSize> HookThunk(std::uint32_t point, std::uint32_t stubPointer);
}
