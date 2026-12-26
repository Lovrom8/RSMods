#include "../stdafx.h"
#include "SongSources.hpp"

#include "../EngineString.hpp"
#include "../MemUtil.hpp"
#include "../SongKeyPolicy.hpp"
#include "EnumerationPackage.hpp"
#include "OfficialSongs.hpp"

#include <atomic>
#include <cctype>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

using SongSources::Group;
using SongSources::Rank;

namespace {
	// --- The finished map, published once and then only read ---

	// Lets a song be looked up from a plain character buffer, without building a std::string.
	struct KeyHash {
		using is_transparent = void;
		size_t operator()(std::string_view key) const { return std::hash<std::string_view>{}(key); }
	};

	struct AuthorMap {
		// Owned here so a song's pointer stays put while the map grows.
		std::vector<std::unique_ptr<Group>> groups;
		std::unordered_map<std::string, Group*> groupByLabel;
		std::unordered_map<std::string, Group*, KeyHash, std::equal_to<>> groupBySong;

		Group* GroupFor(const std::string& label, Rank rank) {
			const auto found = groupByLabel.find(label);
			if (found != groupByLabel.end())
				return found->second;

			groups.push_back(std::make_unique<Group>());
			Group* group = groups.back().get();
			group->label = label;
			group->rank = rank;
			groupByLabel.emplace(label, group);
			return group;
		}
	};

	// Songs the scan never saw (or every song, before it finishes) fall here, with no count.
	const Group kOther{ "Other", Rank::Other, 0, "Other" };

	// Never replaced after publication, so it is read without a lock and the groups handed out from it
	// stay good for as long as the game runs.
	std::atomic<const AuthorMap*> authors{ nullptr };
	std::atomic<bool> scanStarted{ false };

	// --- Reading toolkit.version ---

	// Removes the first line from the text and returns it.
	std::string_view TakeLine(std::string_view& text) {
		const size_t newline = text.find('\n');
		const std::string_view line = text.substr(0, newline);

		text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
		return line;
	}

	// The Toolkit has written this key as "PackageAuthor", "Package Author" and "Author", so the
	// comparison keeps letters only.
	std::string KeyLetters(std::string_view text) {
		std::string letters;
		for (const unsigned char c : text) {
			if (std::isalpha(c))
				letters.push_back(static_cast<char>(std::tolower(c)));
		}

		return letters;
	}

	std::string Trim(std::string_view text) {
		while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
			text.remove_prefix(1);
		while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
			text.remove_suffix(1);

		return std::string(text);
	}

	// toolkit.version is a handful of "<key>: <value>" or "<key>=<value>" lines. PackageAuthor wins
	// and a bare Author is the fallback.
	std::string AuthorFromToolkitVersion(std::string_view text) {
		std::string fallback;
		while (!text.empty()) {
			const std::string_view line = TakeLine(text);
			const size_t separator = line.find_first_of(":=");
			if (separator == std::string_view::npos)
				continue;

			const std::string key = KeyLetters(line.substr(0, separator));
			const std::string value = Trim(line.substr(separator + 1));
			if (value.empty())
				continue;

			if (key == "packageauthor")
				return value;
			if (key == "author" && fallback.empty())
				fallback = value;
		}

		return fallback;
	}

	// --- Reading a package ---

	struct SongPackage {
		EnumerationPackage::Package contents;
		unsigned char header[32]{};
	};

	bool OpenPackage(const std::wstring& path, EnumerationPackage::Inflate inflate, SongPackage& package) {
		return EnumerationPackage::Open(path, package.contents)
			&& EnumerationPackage::ReadIndex(package.contents, package.header)
			&& EnumerationPackage::Parse(package.contents, package.header, inflate);
	}

	// Parse keeps the names blob in entry order, so a name's position in it is its entry index.
	std::optional<uint32_t> FindEntryIndex(const EnumerationPackage::Package& package, std::string_view wanted) {
		if (package.names.empty())
			return std::nullopt;

		std::string_view names(reinterpret_cast<const char*>(package.names.data()), package.names.size() - 1);
		for (uint32_t index = 1; !names.empty(); ++index) {
			if (TakeLine(names) == wanted)
				return index;
		}

		return std::nullopt;
	}

	// Empty when toolkit.version can't be read or names no author.
	std::string ReadAuthor(SongPackage& package, uint32_t toolkitVersion, EnumerationPackage::Inflate inflate) {
		const uint32_t tocSize = EnumerationPackage::Big32(package.header + 12);
		const uint32_t entries = EnumerationPackage::Big32(package.header + 20);

		std::vector<unsigned char> content;
		if (!EnumerationPackage::ReadEntry(package.contents, toolkitVersion, tocSize, entries, inflate, content))
			return {};

		return AuthorFromToolkitVersion(
			std::string_view(reinterpret_cast<const char*>(content.data()), content.size()));
	}

	// --- Choosing a song's group ---

	// The packages whose file name says which official source they are.
	struct OfficialPackage {
		const wchar_t* fileName;
		const char* label;
		Rank rank;
	};

	constexpr OfficialPackage kOfficialPackages[] = {
		{ L"songs.psarc", "RS:R", Rank::Remastered },
		{ L"rs1compatibilitydisc_p.psarc", "RS1", Rank::Rs1 },
		{ L"rs1compatibilitydlc_p.psarc", "RS1 DLC", Rank::Rs1Dlc },
	};

	// Null for every other package, which holds official DLC or custom songs.
	Group* OfficialPackageGroup(const std::wstring& path, AuthorMap& map) {
		const std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
		for (const OfficialPackage& package : kOfficialPackages) {
			if (_wcsicmp(name.c_str(), package.fileName) == 0)
				return map.GroupFor(package.label, package.rank);
		}

		return nullptr;
	}

	Group* OfficialDlcGroup(AuthorMap& map) {
		return map.GroupFor("RS:R DLC", Rank::RemasteredDlc);
	}

	// What the Toolkit writes when its user hasn't set an author.
	constexpr char kDefaultAuthor[] = "Custom Song Creator";

	Group* AuthorGroup(const std::string& author, AuthorMap& map) {
		if (author.empty())
			return map.GroupFor("No author", Rank::NoAuthor);

		const bool isDefault = _stricmp(author.c_str(), kDefaultAuthor) == 0;
		return map.GroupFor(author, isDefault ? Rank::DefaultAuthor : Rank::Author);
	}

	// The group of a dlc package's songs that aren't in the official list. Only the Toolkit writes
	// toolkit.version, so a package without one is official even then (Wolfmother's "Woman" is).
	Group* UnlistedSongGroup(SongPackage& package, EnumerationPackage::Inflate inflate, AuthorMap& map) {
		const std::optional<uint32_t> toolkitVersion = FindEntryIndex(package.contents, "toolkit.version");
		if (!toolkitVersion)
			return OfficialDlcGroup(map);

		return AuthorGroup(ReadAuthor(package, *toolkitVersion, inflate), map);
	}

	void ReadPackage(const std::wstring& path, EnumerationPackage::Inflate inflate, AuthorMap& map) {
		SongPackage package;
		if (!OpenPackage(path, inflate, package))
			return;

		Group* const official = OfficialPackageGroup(path, map);

		// Read from the package at the first song that needs it.
		Group* unlisted = nullptr;
		for (const EnumerationPackage::Hash& hash : package.contents.hashes) {
			std::optional<std::string> key = SongKeyPolicy::FromManifest(hash.name);
			// One entry per song, however many arrangement manifests it has.
			if (!key || map.groupBySong.contains(*key))
				continue;

			Group* group = official;
			if (!group && OfficialSongs::Find(*key))
				group = OfficialDlcGroup(map);
			if (!group) {
				if (!unlisted)
					unlisted = UnlistedSongGroup(package, inflate, map);
				group = unlisted;
			}

			++group->songs;
			map.groupBySong.emplace(std::move(*key), group);
		}
	}

	// --- Finding the packages ---

	bool IsPackageFile(const std::wstring& name) {
		constexpr std::wstring_view extension = L".psarc";
		return name.size() > extension.size()
			&& _wcsicmp(name.c_str() + name.size() - extension.size(), extension.data()) == 0;
	}

	void CollectPackages(const std::wstring& folder, std::vector<std::wstring>& found) {
		WIN32_FIND_DATAW data{};
		const HANDLE search = FindFirstFileW((folder + L"\\*").c_str(), &data);
		if (search == INVALID_HANDLE_VALUE)
			return;

		do {
			const std::wstring name = data.cFileName;
			if (name == L"." || name == L"..")
				continue;

			const std::wstring path = folder + L"\\" + name;
			const bool isFolder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
			if (isFolder)
				CollectPackages(path, found);
			else if (IsPackageFile(name))
				found.push_back(path);
		} while (FindNextFileW(search, &data));

		FindClose(search);
	}

	std::wstring GameFolder() {
		wchar_t executable[MAX_PATH]{};
		if (!GetModuleFileNameW(nullptr, executable, MAX_PATH))
			return {};

		const std::wstring path = executable;
		const size_t slash = path.find_last_of(L"\\/");
		if (slash == std::wstring::npos)
			return {};

		return path.substr(0, slash);
	}

	std::vector<std::wstring> SongPackagePaths() {
		const std::wstring folder = GameFolder();
		if (folder.empty())
			return {};

		// The base game first, so its songs are never claimed by a package that repeats a key.
		std::vector<std::wstring> paths{ folder + L"\\songs.psarc" };
		CollectPackages(folder + L"\\dlc", paths);
		return paths;
	}

	// --- The scan ---

	void WriteHeadings(AuthorMap& map) {
		for (const auto& group : map.groups)
			group->heading = group->label + " (" + std::to_string(group->songs) + ")";
	}

	size_t SongsWithAuthor(const AuthorMap& map) {
		size_t songs = 0;
		for (const auto& group : map.groups) {
			if (SongSources::HasAuthor(*group))
				songs += group->songs;
		}

		return songs;
	}

	// Off the song list's threads: every package is opened, inflated and parsed here, and the finished
	// map is published in one store.
	void ScanPackages(EnumerationPackage::Inflate inflate) {
		const std::vector<std::wstring> paths = SongPackagePaths();
		auto map = std::make_unique<AuthorMap>();
		for (const std::wstring& path : paths)
			ReadPackage(path, inflate, *map);

		WriteHeadings(*map);
		const AuthorMap* finished = map.release();
		authors.store(finished, std::memory_order_release);

		LOG_INFO("(SONG SOURCES) Read " << paths.size() << " packages: " << finished->groupBySong.size()
			<< " songs in " << finished->groups.size() << " groups, " << SongsWithAuthor(*finished)
			<< " with an author" << std::endl);
	}
}

void SongSources::StartScan() {
	const auto inflate = reinterpret_cast<EnumerationPackage::Inflate>(Offsets::func_enumInflate.Get());
	if (!inflate || scanStarted.exchange(true))
		return;

	// Opening and inflating every package never happens on a game thread.
	std::thread(ScanPackages, inflate).detach();
}

// The entry's strings are the game's own. One guarded copy, because callers see every entry the lists
// hold and a torn or freed one must not take the game down.
bool SongSources::ReadEntryString(uintptr_t field, char* out, size_t capacity) {
	EngineString header{};
	if (!MemUtil::TryRead(field, header))
		return false;

	const bool isInline = header.endOfStorage == reinterpret_cast<char*>(field + offsetof(EngineString, finish));
	const char* start = isInline ? reinterpret_cast<const char*>(field) : header.data;
	const char* finish = header.finish;
	if (!start || !finish || finish < start)
		return false;

	const size_t length = static_cast<size_t>(finish - start);
	if (length == 0 || length >= capacity)
		return false;

	__try {
		memcpy(out, start, length);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}

	out[length] = '\0';
	return true;
}

const Group* SongSources::GroupOf(uintptr_t entry) {
	const AuthorMap* map = authors.load(std::memory_order_acquire);
	if (!map)
		return &kOther;

	char key[160]{};
	if (!ReadEntryString(entry, key, sizeof(key)))
		return &kOther;

	_strlwr_s(key);
	const auto found = map->groupBySong.find(std::string_view(key));
	return found == map->groupBySong.end() ? &kOther : found->second;
}
