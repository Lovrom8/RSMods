// CacheStore writes real files through the Win32 file API, so the case exists on Windows only.
#if defined(_WIN32)

#include "Mods/CacheStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {
	using Framework::CacheFile::kEnumeration;
	using Framework::CacheFile::kVfs;
	using TestHelpers::WriteBytes;

	const std::map<uint32_t, uint32_t> versions = { { kEnumeration, 1 }, { kVfs, 1 } };
	const std::vector<unsigned char> oldEnumeration = { 1, 2, 3 };
	const std::vector<unsigned char> oldVfs = { 4, 5 };

	bool Exists(const std::wstring& path) {
		return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	void Clear(const std::wstring& folder) {
		for (const wchar_t* name : { L"RSMods.cache", L"RSMods.cache.tmp", L"RSMods_enumeration.cache",
			L"RSMods_enumeration.cache.tmp", L"RSMods_vfs.cache", L"RSMods_vfs.cache.tmp" })
			DeleteFileW((folder + name).c_str());
	}

	// The steps share one cache folder and build on each other's files, in the order they are written.
	class CacheStoreSteps : public testing::Test {
	protected:
		static inline std::unique_ptr<TestHelpers::TempDir> dir;
		static inline std::wstring folder;
		std::vector<unsigned char> payload;

		static void SetUpTestSuite() {
			dir = std::make_unique<TestHelpers::TempDir>("RSModsCacheStoreTests");
			folder = dir->Path().wstring() + L"\\";
		}

		static void TearDownTestSuite() {
			dir.reset();
		}
	};

}

TEST_F(CacheStoreSteps, MigratesOldFiles) {
	EXPECT_TRUE(WriteBytes(folder + L"RSMods_enumeration.cache", oldEnumeration));
	EXPECT_TRUE(WriteBytes(folder + L"RSMods_vfs.cache", oldVfs));
	EXPECT_TRUE(WriteBytes(folder + L"RSMods_vfs.cache.tmp", { 0 }));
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
	EXPECT_TRUE(WriteBytes(folder + L"RSMods_vfs.cache", oldVfs));
	CreateDirectoryW((folder + L"RSMods.cache").c_str(), nullptr);
	CacheStore store;
	const auto result = store.Load(folder, "game A", versions);
	EXPECT_TRUE(!result.migrated) << "unreadable combined file is not replaced by migration";
	EXPECT_TRUE(Exists(folder + L"RSMods_vfs.cache")) << "old file kept while the combined file cannot be written";
	RemoveDirectoryW((folder + L"RSMods.cache").c_str());
}

TEST_F(CacheStoreSteps, OneOldFileMigratesAlone) {
	Clear(folder);
	EXPECT_TRUE(WriteBytes(folder + L"RSMods_vfs.cache", oldVfs));
	CacheStore store;
	const auto result = store.Load(folder, "game A", versions);
	EXPECT_TRUE(result.migrated && store.Take(kVfs, payload) && payload == oldVfs && !store.Take(kEnumeration, payload)) << "one old file migrates alone";
}

#endif
