// CacheStore writes real files through the Win32 file API, so the case exists on Windows only.
#if defined(_WIN32)

#include "Mods/CacheStore.hpp"

#include <map>
#include <string>
#include <vector>

namespace {
	using Framework::CacheFile::kEnumeration;
	using Framework::CacheFile::kVfs;

	const std::map<uint32_t, uint32_t> versions = { { kEnumeration, 1 }, { kVfs, 1 } };
	const std::vector<unsigned char> oldEnumeration = { 1, 2, 3 };
	const std::vector<unsigned char> oldVfs = { 4, 5 };

	bool Exists(const std::wstring& path) {
		return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	void Put(const std::wstring& path, const std::vector<unsigned char>& bytes) {
		const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		DWORD written = 0;
		WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
		CloseHandle(file);
	}

	void Clear(const std::wstring& folder) {
		for (const wchar_t* name : { L"RSMods.cache", L"RSMods.cache.tmp", L"RSMods_enumeration.cache",
			L"RSMods_enumeration.cache.tmp", L"RSMods_vfs.cache", L"RSMods_vfs.cache.tmp" })
			DeleteFileW((folder + name).c_str());
	}

	// The steps share one cache folder and build on each other's files, in the order they are written.
	class CacheStoreSteps : public testing::Test {
	protected:
		static inline std::wstring folder;
		std::vector<unsigned char> payload;

		static void SetUpTestSuite() {
			wchar_t temp[MAX_PATH]{};
			GetTempPathW(MAX_PATH, temp);
			folder = std::wstring(temp) + L"RSModsCacheStoreTests" + std::to_wstring(GetCurrentProcessId()) + L"\\";
			CreateDirectoryW(folder.c_str(), nullptr);
			Clear(folder);
		}

		static void TearDownTestSuite() {
			Clear(folder);
			RemoveDirectoryW(folder.c_str());
		}
	};
}

TEST_F(CacheStoreSteps, MigratesOldFiles) {
	Put(folder + L"RSMods_enumeration.cache", oldEnumeration);
	Put(folder + L"RSMods_vfs.cache", oldVfs);
	Put(folder + L"RSMods_vfs.cache.tmp", { 0 });
	CacheStore store;
	const auto result = store.Load(folder, "game A", versions);
	EXPECT_TRUE(result.migrated) << "old files migrated";
	EXPECT_TRUE(Exists(folder + L"RSMods.cache")) << "combined file written";
	EXPECT_TRUE(!Exists(folder + L"RSMods_enumeration.cache") && !Exists(folder + L"RSMods_vfs.cache")) << "old files deleted after migration";
	EXPECT_TRUE(!Exists(folder + L"RSMods_vfs.cache.tmp")) << "old temporary file deleted";
	EXPECT_TRUE(store.Take(kEnumeration, payload) && payload == oldEnumeration) << "enumeration carried over";
	EXPECT_TRUE(store.Take(kVfs, payload) && payload == oldVfs) << "vfs carried over";
}

TEST_F(CacheStoreSteps, SavesOneSection) {
	CacheStore store;
	store.Load(folder, "game A", versions);
	EXPECT_TRUE(store.Take(kEnumeration, payload) && payload == oldEnumeration) << "migrated file reloads";
	DWORD error = 0;
	EXPECT_TRUE(store.Save(kVfs, { 6, 6, 6 }, error)) << "section saved";
	EXPECT_TRUE(!Exists(folder + L"RSMods.cache.tmp")) << "no temporary file left after save";
	EXPECT_TRUE(!store.Save(kVfs, { 7 }, [](auto&&) { return false; }, error) && error == ERROR_CANCELLED) << "gate refuses rename";
	EXPECT_TRUE(!Exists(folder + L"RSMods.cache.tmp")) << "refused save removes its temporary file";
}

TEST_F(CacheStoreSteps, ReloadKeepsSavedSections) {
	CacheStore store;
	store.Load(folder, "game A", versions);
	EXPECT_TRUE((store.Take(kVfs, payload) && payload == std::vector<unsigned char>{ 6, 6, 6 })) << "saved section survives, refused one does not";
	EXPECT_TRUE(store.Take(kEnumeration, payload) && payload == oldEnumeration) << "untouched section kept by another section's save";
}

TEST_F(CacheStoreSteps, OtherInstallDropsSections) {
	CacheStore store;
	const auto result = store.Load(folder, "game B", versions);
	EXPECT_TRUE(result.parsed.status == Framework::CacheFile::Status::OtherIdentity) << "other install detected";
	EXPECT_TRUE(!store.Take(kEnumeration, payload) && !store.Take(kVfs, payload)) << "other install drops every section";
}

TEST_F(CacheStoreSteps, UnwritableCombinedFileKeepsOldFiles) {
	Clear(folder);
	Put(folder + L"RSMods_vfs.cache", oldVfs);
	CreateDirectoryW((folder + L"RSMods.cache").c_str(), nullptr);
	CacheStore store;
	const auto result = store.Load(folder, "game A", versions);
	EXPECT_TRUE(!result.migrated) << "unreadable combined file is not replaced by migration";
	EXPECT_TRUE(Exists(folder + L"RSMods_vfs.cache")) << "old file kept while the combined file cannot be written";
	RemoveDirectoryW((folder + L"RSMods.cache").c_str());
}

TEST_F(CacheStoreSteps, OneOldFileMigratesAlone) {
	Clear(folder);
	Put(folder + L"RSMods_vfs.cache", oldVfs);
	CacheStore store;
	const auto result = store.Load(folder, "game A", versions);
	EXPECT_TRUE(result.migrated && store.Take(kVfs, payload) && payload == oldVfs && !store.Take(kEnumeration, payload)) << "one old file migrates alone";
}

#endif
