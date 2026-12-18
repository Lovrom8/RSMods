#pragma once

#include <filesystem>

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
