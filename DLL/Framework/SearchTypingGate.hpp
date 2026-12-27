#pragma once

#include <atomic>
#include <bitset>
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

	// True when the key goes to the search box and not to mod keybinds. Shift still types text, and so does
	// AltGr, which Windows reports as Control and Alt together. Control or Alt alone stays available.
	constexpr bool SwallowsKey(bool searchOpen, std::chrono::steady_clock::duration sinceReport,
		const Framework::KeyEvent& key) noexcept {
		const bool searching = searchOpen && sinceReport >= std::chrono::steady_clock::duration::zero()
			&& sinceReport <= kReportLifetime;
		const bool typed = IsTextKey(key.virtualKey) && key.control == key.alt;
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
