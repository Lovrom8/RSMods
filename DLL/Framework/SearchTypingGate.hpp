#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

#include "CommandTypes.hpp"

// Keeps mod keybinds from firing while the player types into the game's own song search box.
namespace SearchTypingGate {
	// A song list's Tick reports its search flag every frame while the screen is up, so an older report
	// comes from a screen that has since closed.
	inline constexpr std::chrono::milliseconds kReportLifetime{ 250 };

	// Keys the search box takes as text: letters, digits, keypad digits and punctuation.
	constexpr bool IsTextKey(std::uint32_t virtualKey) noexcept {
		const bool digit = virtualKey >= '0' && virtualKey <= '9';
		const bool letter = virtualKey >= 'A' && virtualKey <= 'Z';
		const bool keypadDigit = virtualKey >= 0x60 && virtualKey <= 0x69;
		const bool punctuation = (virtualKey >= 0xBA && virtualKey <= 0xC0)
			|| (virtualKey >= 0xDB && virtualKey <= 0xDF)
			|| virtualKey == 0xE2;
		return digit || letter || keypadDigit || punctuation;
	}

	// True when the key goes to the search box and not to mod keybinds. Shift still types text;
	// Control and Alt combinations never do, so they stay available.
	constexpr bool SwallowsKey(bool searchOpen, std::chrono::steady_clock::duration sinceReport,
		const Framework::KeyEvent& key) noexcept {
		const bool searching = searchOpen && sinceReport >= std::chrono::steady_clock::duration::zero()
			&& sinceReport <= kReportLifetime;
		const bool typed = IsTextKey(key.virtualKey) && !key.control && !key.alt;
		return searching && typed;
	}

	using Clock = std::chrono::steady_clock;

	// Written by the song lists' Tick hooks on a game thread, read by the key dispatch on MainThread.
	// A report torn between the two values costs at most one frame of gating.
	inline std::atomic<bool> g_searchOpen = false;
	inline std::atomic<Clock::rep> g_reportedAt = 0;
	static_assert(std::atomic<Clock::rep>::is_always_lock_free, "the Tick hooks must not take a lock");

	// Called from a song list's Tick with its search flag. Never allocates, throws or locks.
	inline void Report(bool searchOpen) noexcept {
		g_reportedAt.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
		g_searchOpen.store(searchOpen, std::memory_order_relaxed);
	}

	inline bool SwallowsKeyNow(const Framework::KeyEvent& key) noexcept {
		const Clock::time_point reportedAt{ Clock::duration{ g_reportedAt.load(std::memory_order_relaxed) } };
		return SwallowsKey(g_searchOpen.load(std::memory_order_relaxed), Clock::now() - reportedAt, key);
	}
}
