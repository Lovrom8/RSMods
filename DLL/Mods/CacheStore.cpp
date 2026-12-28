#include "../stdafx.h"
#include "CacheStore.hpp"

#include "../GameFolderPath.hpp"
#include "../Utf8.hpp"

#include <sstream>

namespace {
	std::once_flag loadOnce;
	CacheStore store;

	// Bind the file to the game folder and executable so a moved or patched install starts clean.
	std::string Identity(const std::wstring& folder, const std::wstring& exe) {
		std::ostringstream out;
		out << "root " << ToUtf8(folder);
		WIN32_FILE_ATTRIBUTE_DATA data{};
		if (GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &data))
			out << "; exe " << ((static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow) << ","
				<< ((static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime);
		else
			out << "; exe unknown";
		const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
		const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
		if (base && dos->e_magic == IMAGE_DOS_SIGNATURE) {
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
			if (nt->Signature == IMAGE_NT_SIGNATURE)
				out << std::hex << "; pe " << nt->FileHeader.TimeDateStamp << "," << nt->OptionalHeader.SizeOfImage << std::dec;
		}
		return out.str();
	}

	const char* Describe(Framework::CacheFile::Status status) {
		switch (status) {
		case Framework::CacheFile::Status::Ok: return "ok";
		case Framework::CacheFile::Status::OtherFormat: return "different format";
		case Framework::CacheFile::Status::OtherIdentity: return "built for another game install";
		default: return "damaged header";
		}
	}

	void LoadOnce() {
		const std::filesystem::path exe = GameExecutablePath();
		if (exe.empty()) {
			LOG_WARNING("(CACHE) Cache off: could not find the game folder" << std::endl);
			return;
		}

		// Joining an empty name leaves the trailing separator that the store and the saved identity expect.
		const std::wstring folder = (exe.parent_path() / L"").wstring();
		const auto result = store.Load(folder, Identity(folder, exe.wstring()), {
			{ Framework::CacheFile::kEnumeration, 1 },
			{ Framework::CacheFile::kVfs, 1 },
			{ Framework::CacheFile::kUpdateCheck, 1 },
		});
		const std::string file = ToUtf8(store.Path());
		if (result.migrated)
			LOG_INFO("(CACHE) Moved the old cache files into " << file << std::endl);
		else if (result.migrateError)
			LOG_WARNING("(CACHE) Could not write " << file << " (error " << result.migrateError << "); old cache files kept" << std::endl);
		else if (result.readError && result.readError != ERROR_FILE_NOT_FOUND)
			LOG_WARNING("(CACHE) Could not read " << file << " (error " << result.readError << ")" << std::endl);
		else if (result.parsed.status != Framework::CacheFile::Status::Ok)
			LOG_INFO("(CACHE) " << file << " dropped: " << Describe(result.parsed.status) << std::endl);
		for (const uint32_t id : result.parsed.dropped)
			LOG_INFO("(CACHE) Section " << id << " dropped: damaged or a different version" << std::endl);
		if (result.parsed.truncated)
			LOG_INFO("(CACHE) " << file << " ends early; later sections dropped" << std::endl);
	}
}

CacheStore& RSModsCache::Shared() {
	std::call_once(loadOnce, LoadOnce);
	return store;
}
