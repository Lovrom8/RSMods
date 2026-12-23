#include "LuaMod.hpp"

#include <Windows.h>

std::filesystem::path ScriptsFolder() {
	HMODULE self = nullptr;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(&ScriptsFolder), &self);

	std::wstring path(32768, L'\0');
	path.resize(GetModuleFileNameW(self, path.data(), static_cast<DWORD>(path.size())));
	return std::filesystem::path(path).parent_path() / L"scripts";
}
