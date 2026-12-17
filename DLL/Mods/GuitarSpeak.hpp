#pragma once

#include "../GameState.hpp"
#include <array>
#include <atomic>
#include <stop_token>

namespace GuitarSpeak {
	inline bool ShouldPause(std::string_view menu, bool whileTuning, bool wasPaused) {
		if (menu == "SelectionListDialog")
			return wasPaused;
		if (menu.empty() || menu == "where are we actually")
			return true;

		const bool tuner = Contains(menu, GameState::tuningMenus);
		const bool blockTuner = tuner && (!whileTuning || Contains(menu, GameState::multiplayerTuners));
		return blockTuner || Contains(menu, GameState::lessonModes)
			|| Contains(menu, GameState::songModes) || Contains(menu, GameState::calibrationMenus);
	}

	byte GetCurrentNote();
	std::string GetCurrentNoteName();
	void RunGuitarSpeak(std::stop_token stop); // Blocks until stopped or the game closes; run it on its own thread.
	void FillKeyList();

	inline std::atomic<bool> keysDirty = true; // Set when the note mappings may have changed; the loop rereads them.

	inline bool verbose = false;

	inline int lastNote;
	inline int lastNoteBuffer = 0xFF, currentNoteBuffer = 0xFF; // 0xFF = End Note
	inline int timer = 50; // Milliseconds | Original value of 50ms
	inline bool sendKeystrokesToRS2014 = true, newNote = false;
	inline std::array<std::string, 96> strKeyList; // 12 notes in an octave, 8 octaves spanned (-1 <-> 6) || Limit C-1 <-> C7
	inline constexpr byte noNote = 0x0, endOfNote = 0xFF;

	inline std::map<std::string, int> keyToVKey{
		{"DELETE", VK_DELETE},	// Delete
		{"SPACE", VK_SPACE},	// Space
		{"ENTER", VK_RETURN},	// Enter
		{"TAB", VK_TAB},		// Tab
		{"PGUP", VK_PRIOR},		// Page Up
		{"PGDN", VK_NEXT},		// Page Down
		{"UP", VK_UP},			// Up Arrow
		{"DOWN", VK_DOWN},		// Down Arrow
		{"ESCAPE", VK_ESCAPE},	// Escape
		{"OBRACKET", VK_OEM_4}, // Open Bracket
		{"CBRACKET", VK_OEM_6}, // Close Bracket
		{"TILDEA", VK_OEM_3},	// Tilde/a
		{"FORSLASH", VK_OEM_2}, // Forward Slash
		{"ALT", VK_MENU},        // Alt
	};

	inline std::vector<std::string> noteLetters = {
		"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
	};
};
