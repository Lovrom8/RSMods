#pragma once

#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "CommandTypes.hpp"

// Keeps mod keybinds from firing while the player types into the game's own song search box.
namespace SearchTypingGate {
	// A song list's Tick reports its search flag every frame while the screen is up, so an older report
	// comes from a screen that has since closed.
	inline constexpr std::chrono::milliseconds kReportLifetime{ 250 };

	// The game types into the search only while a song list's search-mode byte is set and the screen is in state
	// 0x12 (its own condition for the keyboard poll), so a stale byte on a screen in another state never counts.
	inline constexpr std::size_t kSearchModeOffset = 0x30;
	inline constexpr std::size_t kScreenStateOffset = 0x10C;
	inline constexpr std::uint32_t kSearchScreenState = 0x12;

	constexpr bool IsSearchOpen(std::uint8_t searchMode, std::uint32_t screenState) noexcept {
		return searchMode != 0 && screenState == kSearchScreenState;
	}

	// Reads both fields from a live song-list screen; only call it with the screen a Tick was given.
	inline bool IsSearchOpen(const void* screen) noexcept {
		const auto* bytes = static_cast<const unsigned char*>(screen);
		std::uint32_t screenState = 0;
		std::memcpy(&screenState, bytes + kScreenStateOffset, sizeof(screenState));
		return IsSearchOpen(bytes[kSearchModeOffset], screenState);
	}

	// Key positions the search box types: the top-row digits, the three letter rows, Space and Backspace.
	// The game reads them by position (DirectInput key codes, equal to the non-extended scan codes), so
	// the keyboard layout does not matter and a key labelled otherwise can still be one of them.
	constexpr bool IsSearchScanCode(std::uint32_t scanCode) noexcept {
		const bool digits = scanCode >= 0x02 && scanCode <= 0x0B;
		const bool backspace = scanCode == 0x0E;
		const bool topRow = scanCode >= 0x10 && scanCode <= 0x19;
		const bool homeRow = scanCode >= 0x1E && scanCode <= 0x26;
		const bool bottomRow = scanCode >= 0x2C && scanCode <= 0x32;
		const bool space = scanCode == 0x39;
		return digits || backspace || topRow || homeRow || bottomRow || space;
	}

	// Scan code 0 is a synthetic key such as GuitarSpeak's, which never reaches the game's DirectInput.
	constexpr bool IsSearchKey(const Framework::KeyEvent& key) noexcept {
		return key.scanCode != 0 && !key.extended && IsSearchScanCode(key.scanCode);
	}

	// True when the key goes to the search box and not to mod keybinds. Shift still types text, and so does
	// AltGr, which Windows reports as Control and Alt together. Control or Alt alone is a deliberate chord
	// and stays available.
	constexpr bool SwallowsKey(bool searchOpen, std::chrono::steady_clock::duration sinceReport,
		const Framework::KeyEvent& key) noexcept {
		const bool searching = searchOpen && sinceReport >= std::chrono::steady_clock::duration::zero()
			&& sinceReport <= kReportLifetime;
		const bool typed = IsSearchKey(key) && key.control == key.alt;
		return searching && typed;
	}

	// Follows typed keys from press to release, since the search can close while a letter is still held.
	class TypedKeyFilter {
	public:
		// typing says whether the search box takes the key right now. A repeat or release goes where its press went.
		bool Swallows(const Framework::KeyEvent& key, bool typing) noexcept {
			if (key.virtualKey >= typedPresses_.size())
				return typing;

			const bool pressed = key.edge == Framework::KeyEdge::Down;
			const bool newPress = pressed && !key.repeat;
			const bool typed = typing || (!newPress && typedPresses_[key.virtualKey]);
			typedPresses_[key.virtualKey] = pressed && typed;
			return typed;
		}

	private:
		std::bitset<256> typedPresses_;
	};

	using Clock = std::chrono::steady_clock;

	// Written by the song lists' Tick hooks on a game thread, read by the key dispatch on MainThread.
	// A report torn between the two values costs at most one frame of gating.
	inline std::atomic<bool> g_searchOpen = false;
	inline std::atomic<Clock::rep> g_reportedAt = 0;
	inline std::atomic<bool> g_tickRunning = false;
	static_assert(std::atomic<Clock::rep>::is_always_lock_free, "the Tick hooks must not take a lock");

	// Called with the list's search flag. Never allocates, throws or locks.
	inline void Report(bool searchOpen) noexcept {
		g_reportedAt.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
		g_searchOpen.store(searchOpen, std::memory_order_relaxed);
	}

	// Wrap the game's Tick in these two. The report cannot expire while the Tick runs, and its lifetime starts
	// when the Tick returns, so a slow list rebuild does not let typed keys through.
	inline void BeginTick(bool searchOpen) noexcept {
		Report(searchOpen);
		g_tickRunning.store(true, std::memory_order_release);
	}

	// Takes no flag, because the Tick may have freed the list.
	inline void EndTick() noexcept {
		g_reportedAt.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
		g_tickRunning.store(false, std::memory_order_release);
	}

	inline bool SwallowsKeyNow(const Framework::KeyEvent& key) noexcept {
		const bool tickRunning = g_tickRunning.load(std::memory_order_acquire);
		const Clock::time_point reportedAt{ Clock::duration{ g_reportedAt.load(std::memory_order_relaxed) } };
		const Clock::duration age = tickRunning ? Clock::duration::zero() : Clock::now() - reportedAt;
		return SwallowsKey(g_searchOpen.load(std::memory_order_relaxed), age, key);
	}
}
