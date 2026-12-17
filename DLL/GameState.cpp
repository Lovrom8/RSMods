#include "stdafx.h"
#include "SongSession.hpp"
#include "GameState.hpp"
#include "SongKeyPolicy.hpp"

namespace {
	// The menu name is an STLport std::string object: a short name is stored inline in the object, a longer one on the
	// heap through the pointer at +0. The end pointer at +0x10 lies inside the object exactly when the name is inline.
	constexpr size_t stringEndPointerOffset = 0x10;
	constexpr size_t stringHeaderSize = stringEndPointerOffset + sizeof(uintptr_t);

	bool ReadRaw(uintptr_t source, unsigned char* destination, size_t size) {
		__try {
			memcpy(destination, reinterpret_cast<const void*>(source), size);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}

	// Copies a printable, NUL-terminated name under SEH before any C++ string is built. Anything else (a stale
	// address, bytes that are not text) is an unknown state.
	bool CopyMenuName(uintptr_t source, char* destination, size_t capacity, size_t& length) {
		length = 0;
		__try {
			for (; length + 1 < capacity; ++length) {
				const unsigned char c = *reinterpret_cast<const unsigned char*>(source + length);
				if (c == 0) { destination[length] = 0; return true; }
				if (c < 0x20 || c > 0x7E) return false;
				destination[length] = static_cast<char>(c);
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
		return false;
	}

	// Name held by the string object at |object|; false when it cannot be read as text.
	bool ReadMenuName(uintptr_t object, std::string& name) {
		unsigned char header[stringHeaderSize]{};
		if (!object || !ReadRaw(object, header, sizeof(header)))
			return false;

		uintptr_t end = 0, heap = 0;
		memcpy(&end, header + stringEndPointerOffset, sizeof(end));
		memcpy(&heap, header, sizeof(heap));
		const bool inlineName = end >= object && end <= object + stringEndPointerOffset;

		char bytes[256]{};
		size_t length = 0;
		if (!CopyMenuName(inlineName ? object : heap, bytes, std::size(bytes), length))
			return false;

		name.assign(bytes, length);
		return true;
	}

	uintptr_t ReadActiveGameVTable() {
		return SongSession::ReadPointer(SongSession::GetActiveGamePointer(), 0);
	}

	bool IsPlayingSplitLearnASong(std::string_view menu) {
		if (menu != "Split_Game")
			return false;

		const auto vtable = ReadActiveGameVTable();
		return vtable && vtable == Offsets::ptr_multiplayerLearnASongVTable;
	}
}

/// <summary>
/// Are we in a song?
/// </summary>
bool GameState::IsInSong() {
	if (!GameLoaded)
	{
		return false;
	}

	return Contains(GetCurrentMenu(), songModes);
}

bool GameState::IsMultiplayer() {
	return SongSession::IsSplitScreen(ReadActiveGameVTable());
}

/// <summary>
/// Get the current selected profile name. **Only works on Profile Selection screen**
/// </summary>
/// <returns>Profile Name</returns>
std::string GameState::CurrentSelectedUser() {
	uintptr_t badValue = MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_selectedProfileName, Offsets::ptr_selectedProfileNameOffsets);

	// If the pointer is invalid just return nothing
	if (!badValue) {
		LOG_ERROR("Invalid Pointer: CurrentSelectedUser" << std::endl);
		return (std::string)"";
	}

	// This value 90% of the time starts with an invalid pointer. We must wait ~2.5 seconds to guarantee that it is correct, or until the pointer changes (whichever comes first).
	for (int i = 0; i < 25; i++)
	{
		if (badValue >= 0x10000000)
			break;

		badValue = MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_selectedProfileName, Offsets::ptr_selectedProfileNameOffsets);
	}

	return std::string((const char*)badValue);
}

/// <summary>
/// Gets the SongKey of the current playing song, based on the initial preview.
/// </summary>
/// <returns>Last played Song Key</returns>
std::string GameState::GetSongKey() {
	const uintptr_t previewEventPtr = MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_previewName, Offsets::ptr_previewNameOffsets);

	char previewEvent[SongKeyPolicy::kMaxEventLength + 1]{};
	size_t length = 0;
	if (previewEventPtr && CopyMenuName(previewEventPtr, previewEvent, sizeof(previewEvent), length)) {
		if (auto key = SongKeyPolicy::FromPreviewEvent(std::string_view(previewEvent, length)))
			lastSongKey = std::move(*key);
	}
	return lastSongKey;
}

/// <param name="GameNotLoaded"> - Should we trust the pointer?</param>
/// <returns>Internal Menu Name</returns>
std::string GameState::GetCurrentMenu(bool GameNotLoaded) {
	bool failedToReadPreMainMenuAddr = false;

	// It seems like the third level of the pointer isn't initialized until you reach the UPLAY login screen,
	// but the second level actually is, and in there it keeps either an empty string, "TitleMenu", "MainOverlay"
	// (before you reach the login) or some gibberish that's always the same (after that) 
	if (GameNotLoaded) {
		uintptr_t preMainMenuAdr = MemUtil::FindDMAAddy(Offsets::ptr_currentMenu, Offsets::ptr_preMainMenuOffsets, GameNotLoaded);

		if (preMainMenuAdr)
		{
			// I.e. check if its neither one of the possible states. After the login this level holds bytes that
			// are not text; that change away from "TitleScreen" is the signal that the real menu pointer is valid,
			// so unreadable bytes count as a different name, not as no state.
			std::string menuName;
			if (!ReadMenuName(preMainMenuAdr, menuName))
				menuName = "<not text>";

			if (lastMenu == "TitleScreen" && lastMenu != menuName)
				canGetRealMenu = true;
			else {
				lastMenu = menuName;
				return "pre_enter_prompt";
			}
		}
		else
		{
			//_LOG_INFO("Invalid Pointer: GetCurrentMenu(" << std::boolalpha << GameNotLoaded << ") @ LVL 2" << std::endl);
			failedToReadPreMainMenuAddr = true;
		}
	}

	if (!canGetRealMenu)
		return "pre_enter_prompt";


	// The chain ends at the string object, which may hold a short name inline.
	const uintptr_t object = MemUtil::FindDMAAddy(Offsets::ptr_currentMenu, Offsets::ptr_preMainMenuOffsets, GameNotLoaded);
	std::string menuName;
	if (!ReadMenuName(object, menuName))
		return "where are we actually";
	if (menuName == "MainMenu")
		BootComplete = true;

	return menuName;
}

std::string GameState::ReadCurrentMenu() {
	// Stop at the string object, which may hold a short name inline.
	uintptr_t object = Offsets::ptr_currentMenu;
	for (const auto offset : Offsets::ptr_preMainMenuOffsets) {
		uintptr_t next = 0;
		if (!MemUtil::TryRead(object, next) || !next)
			return "where are we actually";
		object = next + offset;
	}

	std::string name;
	return ReadMenuName(object, name) ? name : "where are we actually";
}

/// <summary>
/// Should we turn on / off ColorBlind colors
/// </summary>
/// <param name="enabled"> - Should we turn on colors or turn off?</param>
void GameState::ToggleCB(bool enabled) {
	if (!SongSession::GetCurrentPlayerPointer())
		return;

	uintptr_t cbEnabledAddr = MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_colorBlindMode, Offsets::ptr_colorBlindModeOffsets);

	if (!cbEnabledAddr) {
		// LOG_ERROR("Invalid Pointers: ToggleCB(" << std::boolalpha << enabled << ")" << std::endl); // Disabled because it causes log to get huge real quick
		return;
	}

	// JIC, no need to write the same value constantly
	if (*(byte*)cbEnabledAddr != (byte)enabled)
		*(byte*)cbEnabledAddr = enabled;
}

namespace GameState {
	namespace Menus {
		bool IsInMultiplayerTunerMenus() {
			return Contains(currentMenu, multiplayerTuners);
		}

		bool IsInScoreMenus() {
			return Contains(currentMenu, scoreScreens);
		}

		bool IsInTuningMenus() {
			return Contains(currentMenu, tuningMenus);
		}

		bool IsInPreSongTuner() {
			return Contains(currentMenu, preSongTuners);
		}

		bool IsInSongModes() {
			return Contains(currentMenu, songModes);
		}

		bool IsInScoreAttackModes(std::string_view menu) {
			if (Contains(menu, scoreAttackModes))
				return true;

			const bool splitScreenMenu = menu == "Split_Game"
				|| menu == "SplitDuet_Pause" || menu == "SplitH2H_Pause";
			if (!splitScreenMenu || !IsMultiplayer())
				return false;

			return SongSession::IsScoreAttackPlayer(SongSession::GetCurrentPlayerPointer());
		}

		bool IsInLearnASongModes(std::string_view menu) {
			return Contains(menu, learnASongModes) || IsPlayingSplitLearnASong(menu);
		}

		bool IsInLearnASongPauseModes() {
			return Contains(currentMenu, lasPauseMenus);
		}

		bool IsInModesWithAllowedFastRiffRepeater() {
			return Contains(currentMenu, fastRRModes) || IsPlayingSplitLearnASong(currentMenu);
		}

		bool IsInOnlineModes() {
			return Contains(currentMenu, onlineModes);
		}

		bool IsInGuitarcadeGame() {
			return Contains(currentMenu, guitarcadeGameModes);
		}

		bool IsInLASPlayingModes() {
			return Contains(currentMenu, learnASongPlaying) || IsPlayingSplitLearnASong(currentMenu);
		}

		bool IsOnScoreScreens() {
			return Contains(currentMenu, scoreScreens);
		}

		bool IsInLessonModes() {
			return Contains(currentMenu, lessonModes);
		}

		bool IsInMenusWithDisallowedAutoEnter() {
			return Contains(currentMenu, dontAutoEnter);
		}

		bool IsInCalibrationMenus() {
			return Contains(currentMenu, calibrationMenus);
		}

		bool IsInSongModeWithoutSong() {
			return IsInTuningMenus() || IsInCalibrationMenus();
		}
	}
}

bool Contains(std::string_view text, std::string_view key) {
	return text.find(key) != std::string_view::npos;
}
