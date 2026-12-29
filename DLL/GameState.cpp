#include "stdafx.h"
#include "SongSession.hpp"
#include "GameState.hpp"
#include "SongKeyPolicy.hpp"
#include "GameReads/ExtendedRangeReads.hpp"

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

	std::atomic_bool splitSong = false;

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

	return splitSong.load() || Contains(GetCurrentMenu(), songModes);
}

// Only MainThread follows the charts. Draw calls share its decision.
void GameState::UpdateSplitSong() {
	static SplitCharts previous{};
	if (!previous[0] && currentMenu != "Split_Game") return;

	const SplitCharts charts{ SongSession::GetChart(0), SongSession::GetChart(1) };
	const bool playing = KeepSplitSong(currentMenu, previous, charts);
	previous = playing ? charts : SplitCharts{};
	splitSong.store(playing);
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

namespace {
	uintptr_t savedManager[2]{};
	int originalMode[2]{};
	int lastMode[2]{};

	void SelectCB(bool enabled, bool restore, unsigned player) {
		// The selector lives on the colour manager itself, the same object the string colours are read from.
		const uintptr_t manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		if (!manager) return;

		const uintptr_t cbEnabledAddr = manager + ExtendedRangePolicy::ModeOffset(player);
		const int current = ExtendedRangeReads::ModeOf(MemUtil::LiveMemory(), manager, player);
		const int desired = enabled ? 1 : 0;
		if (current < 0 || current == desired) return;
		if (restore && (manager != savedManager[player] || current != lastMode[player])) return;

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<void*>(cbEnabledAddr);
		request.kind = MemUtil::PreparedPatchKind::PointerStore;
		request.expectedBytes = { reinterpret_cast<const unsigned char*>(&current), sizeof(current) };
		request.replacementBytes = { reinterpret_cast<const unsigned char*>(&desired), sizeof(desired) };

		MemUtil::PreparedPatchSet patches;
		if (!patches.Append(request) || manager != MemUtil::ReadPtr(Offsets::ptr_stringColor)) return;
		if (patches.Commit() != MemUtil::PatchResult::Installed) return;

		if (manager != savedManager[player] || current != lastMode[player])
			originalMode[player] = current;
		savedManager[player] = manager;
		lastMode[player] = desired;
	}
}

void GameState::ToggleCB(bool enabled, unsigned player) {
	if (player >= 2) return;
	const bool hasPlayer = SongSession::GetCurrentPlayerPointer(player) != 0;
	const bool tuner = Menus::IsInPreSongTuner()
		&& (player == 0 || Menus::IsInMultiplayerTunerMenus());
	const bool lesson = player == 0 && Menus::IsInLessonModes();
	const bool sessionMode = player == 0 && Menus::IsInSessionModes();
	if (ExtendedRangePolicy::CanSelectScheme(hasPlayer, tuner, lesson, sessionMode))
		SelectCB(enabled, false, player);
}

void GameState::RestoreCB(unsigned player) {
	if (player >= 2 || !savedManager[player]) return;
	SelectCB(originalMode[player] != 0, true, player);
	savedManager[player] = 0;
}

void GameState::RestoreCB() {
	RestoreCB(0);
	RestoreCB(1);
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
			return splitSong.load() || Contains(currentMenu, songModes);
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

		bool IsInOnlineModes(std::string_view menu) {
			return Contains(menu, onlineModes);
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

		bool IsInSessionModes() {
			return Contains(currentMenu, sessionModes);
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
