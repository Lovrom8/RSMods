#pragma once

#include "RsAsioFiles.hpp"

#include <Windows.h>
#include <filesystem>
#include <iterator>

// The running Rocksmith2014.exe, or empty when Windows doesn't give a usable path.
inline std::filesystem::path GameExecutablePath() {
	wchar_t executable[MAX_PATH * 2]{};
	const DWORD length = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
	if (!length || length >= std::size(executable))
		return {};

	return executable;
}

// Without a trailing separator. Empty when the executable's path is unknown.
inline std::filesystem::path GameFolder() {
	return GameExecutablePath().parent_path();
}

// Files RSMods keeps next to Rocksmith2014.exe. The working folder depends on how the game was started, so a
// relative path could read or create a different file. GameFolderPathTests keeps every .ini name in the DLL going
// through here.
inline std::filesystem::path PathNextToGame(const wchar_t* fileName) {
	return GameFolder() / fileName;
}

// The one "is RS_ASIO installed" decision. A loaded RS_ASIO.dll is the strongest signal; before it loads (RS_ASIO
// arrives through avrt.dll a few seconds after launch) the file rule decides.
inline bool RsAsioInstalled() {
	if (GetModuleHandleW(L"RS_ASIO.dll") != nullptr)
		return true;
	return RsAsioFilesInstalled(PathNextToGame(L"RS_ASIO.ini").parent_path());
}

inline const std::filesystem::path& RSModsIniPath() {
	static const std::filesystem::path path = PathNextToGame(L"RSMods.ini");
	return path;
}
