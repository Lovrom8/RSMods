#pragma once

#include <Windows.h>
#include <filesystem>
#include <iterator>

// Files RSMods keeps next to Rocksmith2014.exe. The working folder depends on how the game was started, so a
// relative path could read or create a different file. GameFolderPathTests keeps every .ini name in the DLL going
// through here.
inline std::filesystem::path PathNextToGame(const wchar_t* fileName) {
	wchar_t executable[MAX_PATH * 2]{};
	const DWORD length = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
	if (!length || length >= std::size(executable))
		return fileName;
	return std::filesystem::path(executable).replace_filename(fileName);
}

inline const std::filesystem::path& RSModsIniPath() {
	static const std::filesystem::path path = PathNextToGame(L"RSMods.ini");
	return path;
}
