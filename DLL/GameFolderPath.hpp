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

// RS_ASIO is installed only when the folder holds avrt.dll, RS_ASIO.dll and RS_ASIO.ini under exactly these names
// (a renamed .rsasiodisabled copy does not count, and neither does an ini alone). avrt.dll alone proves nothing:
// other software ships one too.
inline bool RsAsioFilesInstalled(const std::filesystem::path& folder) {
	std::error_code error;
	for (const wchar_t* name : { L"avrt.dll", L"RS_ASIO.dll", L"RS_ASIO.ini" }) {
		if (!std::filesystem::is_regular_file(folder / name, error))
			return false;
	}
	return true;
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
