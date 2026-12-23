#pragma once

// DXVK minimizes an exclusive fullscreen window on Alt+Tab but keeps the game's display mode, so the
// desktop stays at the game resolution. These decide when to put the desktop mode back and when to
// re-apply the game mode on return.
namespace DesktopModeRestore {
	struct Mode {
		unsigned long width = 0;
		unsigned long height = 0;
		unsigned long bitsPerPixel = 0;
		unsigned long frequency = 0;
	};

	// WS_MINIMIZE | WS_VISIBLE | WS_MAXIMIZE: minimizing and restoring change these, nothing else does.
	constexpr unsigned long kTransientStyleBits = 0x31000000UL;

	struct Window {
		unsigned long style = 0;
		bool topmost = false;
	};

	// Off on Wine, Proton and macOS, where the host owns the display mode, and with native d3d9.
	constexpr bool Applies(bool runningOnWine, bool gameUsesDxvk) {
		return !runningOnWine && gameUsesDxvk;
	}

	constexpr bool Valid(Mode mode) {
		return mode.width != 0 && mode.height != 0;
	}

	constexpr bool Same(Mode a, Mode b) {
		return a.width == b.width && a.height == b.height
			&& a.bitsPerPixel == b.bitsPerPixel && a.frequency == b.frequency;
	}

	constexpr bool SameWindow(Window a, Window b) {
		return (a.style & ~kTransientStyleBits) == (b.style & ~kTransientStyleBits) && a.topmost == b.topmost;
	}

	// After the deactivation was forwarded: the window minimized while a topmost fullscreen window held a
	// mode other than the desktop's.
	constexpr bool ShouldRestore(Mode current, Mode desktop, bool topmostBefore, bool iconicAfter) {
		return iconicAfter && topmostBefore && Valid(current) && Valid(desktop) && !Same(current, desktop);
	}

	// On activation: the desktop mode is still the one restored and the window is still the minimized
	// fullscreen window. Anything else means the game or the runtime changed it meanwhile.
	constexpr bool ShouldReapply(Mode game, Mode desktop, Window stored, Mode current, Window now) {
		return Valid(game) && Same(current, desktop) && !Same(game, desktop)
			&& stored.topmost && SameWindow(stored, now);
	}
}
