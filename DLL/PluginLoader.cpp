#include "PluginLoader.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "Log.hpp"
#include "Lib/Ini/SimpleIni.h"
#include "Lib/Json/json.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/PluginRun.hpp"
#include "Framework/SettingsSchema.hpp"
#include "Plugin/include/RSModsPlugin.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "version.lib")

namespace PluginLoader {
	namespace {
		struct ReviewedBuild {
			std::string_view id;
			std::string_view sha256;
		};

		// The plugin builds reviewed for this release. Verified means "this exact binary was reviewed".
		constexpr std::array<ReviewedBuild, 0> kReviewedBuilds{};

		// Plugin ids name an ini key and a settings section, so they stay plain.
		constexpr std::size_t kMaxIdLength = 64;

		bool IsIdCharacter(wchar_t c) {
			const bool letter = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
			const bool digit = c >= L'0' && c <= L'9';
			return letter || digit || c == L'_' || c == L'-';
		}

		std::optional<std::string> PluginId(const std::wstring& folderName) {
			const bool plain = !folderName.empty() && folderName.size() <= kMaxIdLength
				&& std::ranges::all_of(folderName, IsIdCharacter);
			if (!plain)
				return std::nullopt;

			std::string id;
			for (wchar_t c : folderName)
				id.push_back(static_cast<char>(c));
			return id;
		}

		// Sorted, so plugins load in the same order on every file system.
		std::vector<std::string> PluginFolders(const std::filesystem::path& pluginsFolder) {
			std::vector<std::string> ids;
			std::error_code error;
			for (const auto& entry : std::filesystem::directory_iterator(pluginsFolder, error)) {
				if (!entry.is_directory(error))
					continue;

				std::optional<std::string> id = PluginId(entry.path().filename().wstring());
				if (!id) {
					LOG_WARNING("[Plugins] Skipping a folder whose name isn't a plain id (letters, digits, _ and -)" << std::endl);
					continue;
				}
				ids.push_back(std::move(*id));
			}

			std::ranges::sort(ids);
			return ids;
		}

		// --- What gets logged about a plugin ---

		struct HashSession {
			BCRYPT_ALG_HANDLE algorithm = nullptr;
			BCRYPT_HASH_HANDLE hash = nullptr;

			~HashSession() {
				if (hash)
					BCryptDestroyHash(hash);
				if (algorithm)
					BCryptCloseAlgorithmProvider(algorithm, 0);
			}
		};

		std::optional<std::array<unsigned char, 32>> Sha256(const std::filesystem::path& file) {
			std::ifstream in(file, std::ios::binary);
			if (!in)
				return std::nullopt;

			HashSession session;
			const bool opened = BCryptOpenAlgorithmProvider(&session.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0
				&& BCryptCreateHash(session.algorithm, &session.hash, nullptr, 0, nullptr, 0, 0) >= 0;
			if (!opened)
				return std::nullopt;

			std::vector<char> buffer(64 * 1024);
			while (in) {
				in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
				const auto read = static_cast<ULONG>(in.gcount());
				if (read && BCryptHashData(session.hash, reinterpret_cast<PUCHAR>(buffer.data()), read, 0) < 0)
					return std::nullopt;
			}
			if (in.bad())
				return std::nullopt;

			std::array<unsigned char, 32> digest{};
			if (BCryptFinishHash(session.hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
				return std::nullopt;
			return digest;
		}

		std::string Hex(const std::array<unsigned char, 32>& bytes) {
			std::string hex;
			for (unsigned char byte : bytes)
				hex += std::format("{:02x}", byte);
			return hex;
		}

		bool IsReviewed(std::string_view id, std::string_view sha256) {
			return std::ranges::any_of(kReviewedBuilds, [&](const ReviewedBuild& build) {
				return build.id == id && build.sha256 == sha256;
			});
		}

		std::string FileVersion(const std::filesystem::path& file) {
			DWORD ignored = 0;
			const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
			if (size == 0)
				return "no version";

			std::vector<unsigned char> data(size);
			VS_FIXEDFILEINFO* info = nullptr;
			UINT length = 0;
			const bool found = GetFileVersionInfoW(file.c_str(), 0, size, data.data())
				&& VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length)
				&& info && length >= sizeof(*info);
			if (!found)
				return "no version";

			return std::format("{}.{}.{}.{}", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
				HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS));
		}

		// Hashed after loading: Windows keeps a mapped image from being rewritten, so these are the bytes that run.
		void LogIdentity(const std::string& id, const std::filesystem::path& dll) {
			const std::optional<std::array<unsigned char, 32>> digest = Sha256(dll);
			const std::string sha256 = digest ? Hex(*digest) : "unreadable";
			const bool verified = digest && IsReviewed(id, sha256);

			LOG_INFO("[Plugins] " << id << " " << FileVersion(dll) << ", SHA-256 " << sha256
				<< (verified ? ", verified" : ", NOT verified") << std::endl);
		}

		// --- What the last run left behind ---

		// <Id>.run beside the plugin's folder, mapped so that Windows still saves it when the game crashes. Open, it can't
		// be written by anyone else, which tells the configurator that the plugin is running.
		class RunFile {
		public:
			explicit RunFile(const std::filesystem::path& path) {
				file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
					FILE_ATTRIBUTE_NORMAL, nullptr);
				if (file_ == INVALID_HANDLE_VALUE)
					return;

				const HANDLE mapping = CreateFileMappingW(file_, nullptr, PAGE_READWRITE, 0, sizeof(Framework::PluginRun), nullptr);
				if (!mapping)
					return;

				run_ = static_cast<Framework::PluginRun*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Framework::PluginRun)));
				CloseHandle(mapping);
			}

			~RunFile() {
				if (run_)
					UnmapViewOfFile(run_);
				if (file_ != INVALID_HANDLE_VALUE)
					CloseHandle(file_);
			}

			RunFile(const RunFile&) = delete;
			RunFile& operator=(const RunFile&) = delete;

			// Null when the file can't be opened.
			Framework::PluginRun* Run() const { return run_; }

			// Leaves the file open and mapped until the process ends.
			Framework::PluginRun* Keep() {
				file_ = INVALID_HANDLE_VALUE;
				return std::exchange(run_, nullptr);
			}

		private:
			HANDLE file_ = INVALID_HANDLE_VALUE;
			Framework::PluginRun* run_ = nullptr;
		};

		// The runs of the plugins loaded so far. MainThread only.
		std::vector<Framework::PluginRun*> g_runs;

		const char* Described(Framework::PluginStage stage) {
			switch (stage) {
				case Framework::PluginStage::Loading:  return "loading";
				case Framework::PluginStage::Starting: return "starting up";
				case Framework::PluginStage::Drawing:  return "drawing its windows";
				default:                               return "running";
			}
		}

		std::string Utf8(const std::filesystem::path& path) {
			const std::u8string text = path.u8string();
			return std::string(text.begin(), text.end());
		}

		// --- Loading ---

		// Hooks, audio processors and inbox items may point into the plugin until the game exits, so nothing,
		// the plugin included, may unload it.
		void Pin(HMODULE module) {
			HMODULE pinned = nullptr;
			GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
				reinterpret_cast<LPCWSTR>(module), &pinned);
		}

		// The manifest entries the settings schema holds so far, in registration order.
		nlohmann::json ManifestEntries() {
			return nlohmann::json::parse(Framework::SettingsSchema().DumpManifestJson());
		}

		// The configurator shows a plugin's settings from the fragment DumpPluginManifest wrote beside it, so one that
		// is missing or older than the DLL shows the wrong settings.
		void CheckFragment(const std::filesystem::path& folder, const std::string& id, std::size_t knownEntries) {
			const nlohmann::json entries = ManifestEntries();
			nlohmann::json added = nlohmann::json::array();
			for (std::size_t i = knownEntries; i < entries.size(); ++i)
				added.push_back(entries[i]);

			std::ifstream file(folder / (id + ".manifest.json"));
			if (!file) {
				if (!added.empty())
					LOG_WARNING("[Plugins] " << id << ": no " << id << ".manifest.json, so the configurator can't show its settings" << std::endl);
				return;
			}

			const nlohmann::json fragment = nlohmann::json::parse(file, nullptr, false);
			if (fragment != added)
				LOG_WARNING("[Plugins] " << id << ": " << id << ".manifest.json doesn't match the DLL's settings; run DumpPluginManifest again" << std::endl);
		}

		// "size" is optional: the table size the plugin needs, for one that uses fields appended to an interface later.
		std::optional<Framework::PluginHost::InterfaceVersion> RequiredInterface(const nlohmann::json& entry) {
			const bool complete = entry.is_object() && entry.contains("interface") && entry["interface"].is_string()
				&& entry.contains("version") && entry["version"].is_number_unsigned();
			if (!complete)
				return std::nullopt;

			const bool sized = entry.contains("size");
			if (sized && !entry["size"].is_number_unsigned())
				return std::nullopt;

			return Framework::PluginHost::InterfaceVersion{ entry["interface"].get<std::string>(),
				entry["version"].get<std::uint32_t>(), sized ? entry["size"].get<std::uint32_t>() : 0 };
		}

		// "rsmods.game v2", or "a newer rsmods.game v1" when only the table is too small.
		std::string Described(const Framework::PluginHost::InterfaceVersion& required) {
			const bool majorOffered = Framework::PluginHost::Offers(required.name, required.version);
			return std::format("{}{} v{}", majorOffered ? "a newer " : "", required.name, required.version);
		}

		// The interfaces <Id>.requires.json names that this host doesn't have, for the log. Without the file, or with
		// one that can't be read, nothing is missing: the plugin's own RSModsPluginMain still refuses then.
		std::vector<std::string> MissingInterfaces(const std::filesystem::path& folder, const std::string& id) {
			std::ifstream file(folder / (id + ".requires.json"));
			if (!file)
				return {};

			const nlohmann::json required = nlohmann::json::parse(file, nullptr, false);
			if (!required.is_array()) {
				LOG_WARNING("[Plugins] " << id << ": " << id << ".requires.json can't be read, so it is ignored" << std::endl);
				return {};
			}

			std::vector<std::string> missing;
			for (const nlohmann::json& entry : required) {
				const auto needed = RequiredInterface(entry);
				if (!needed) {
					LOG_WARNING("[Plugins] " << id << ": " << id << ".requires.json can't be read, so it is ignored" << std::endl);
					return {};
				}

				if (!Framework::PluginHost::Offers(needed->name, needed->version, needed->minSize))
					missing.push_back(Described(*needed));
			}
			return missing;
		}

		std::string Joined(const std::vector<std::string>& items) {
			std::string joined;
			for (const std::string& item : items)
				joined += (joined.empty() ? "" : ", ") + item;
			return joined;
		}

		bool LoadUnlessItCrashed(const std::filesystem::path& pluginsFolder, const std::string& id, std::string_view hostVersion) {
			const std::filesystem::path dll = pluginsFolder / id / (id + ".dll");
			const std::optional<std::array<unsigned char, 32>> digest = Sha256(dll);
			if (!digest)
				return LoadPluginFile(dll, id, hostVersion);

			RunFile file(pluginsFolder / (id + ".run"));
			if (!file.Run()) {
				LOG_WARNING("[Plugins] " << id << ": " << id << ".run can't be opened, so a crash in it would go unnoticed" << std::endl);
				return LoadPluginFile(dll, id, hostVersion);
			}

			const std::string sha256 = Hex(*digest);
			if (const auto stage = Framework::StageOfCrash(*file.Run(), sha256)) {
				LOG_WARNING("[Plugins] " << id << " is left out: Rocksmith stopped last time while it was " << Described(*stage)
					<< ". Try it again from the configurator's Plugins page, or install another build" << std::endl);
				return false;
			}

			Framework::StartRun(*file.Run(), sha256);
			g_runs.push_back(file.Keep());
			return LoadPluginFile(dll, id, hostVersion, g_runs.back());
		}
	}

	std::string RequiresJson(const std::vector<Framework::PluginHost::InterfaceVersion>& granted) {
		nlohmann::ordered_json required = nlohmann::ordered_json::array();
		for (const Framework::PluginHost::InterfaceVersion& entry : granted) {
			nlohmann::ordered_json item{ { "interface", entry.name }, { "version", entry.version } };
			if (entry.minSize)
				item["size"] = entry.minSize;

			required.push_back(std::move(item));
		}

		return required.dump(2);
	}

	bool LoadPluginFile(const std::filesystem::path& dll, const std::string& id, std::string_view hostVersion,
		Framework::PluginRun* run) {
		const Framework::PluginRunScope loading(run, Framework::PluginStage::Loading);

		// The plugin's own dependencies resolve from its folder, then the system's.
		const HMODULE module = LoadLibraryExW(dll.c_str(), nullptr,
			LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
		if (!module) {
			LOG_ERROR("[Plugins] " << id << ": " << id << ".dll can't be loaded, error " << GetLastError() << std::endl);
			return false;
		}

		Pin(module);
		LogIdentity(id, dll);

		const auto pluginMain = reinterpret_cast<RSPluginMainFn>(GetProcAddress(module, RS_PLUGIN_MAIN_NAME));
		if (!pluginMain) {
			LOG_ERROR("[Plugins] " << id << ": " << id << ".dll doesn't export " RS_PLUGIN_MAIN_NAME << std::endl);
			return false;
		}

		return Framework::PluginHost::RunPluginMain(pluginMain, id, hostVersion, Utf8(dll.parent_path()), run);
	}

	std::string ModuleNameAt(const void* address) {
		constexpr DWORD kFlags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(kFlags, static_cast<LPCWSTR>(address), &module))
			return {};

		std::array<wchar_t, MAX_PATH> path{};
		const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
		return Utf8(std::filesystem::path(std::wstring_view(path.data(), length)).filename());
	}

	void EndRuns() {
		for (Framework::PluginRun* run : g_runs)
			run->closed.store(1);
	}

	int LoadEnabled(const std::filesystem::path& pluginsFolder, const std::filesystem::path& iniPath,
		std::string_view hostVersion) {
		const std::vector<std::string> ids = PluginFolders(pluginsFolder);
		if (ids.empty())
			return 0;

		// No ini means nothing is switched on. A DLL in the folder isn't consent; the switch is.
		CSimpleIniA ini;
		ini.LoadFile(iniPath.c_str());

		int loaded = 0;
		for (const std::string& id : ids) {
			const bool switchedOn = std::string_view(ini.GetValue("Plugins", id.c_str(), "off")) == "on";
			if (!switchedOn) {
				LOG_INFO("[Plugins] " << id << " is switched off" << std::endl);
				continue;
			}

			const std::filesystem::path folder = pluginsFolder / id;
			const std::vector<std::string> missing = MissingInterfaces(folder, id);
			if (!missing.empty()) {
				LOG_WARNING("[Plugins] " << id << " needs " << Joined(missing) << ", which this RSMods doesn't have; it needs a newer RSMods" << std::endl);
				continue;
			}

			const std::size_t knownEntries = ManifestEntries().size();
			if (!LoadUnlessItCrashed(pluginsFolder, id, hostVersion))
				continue;

			++loaded;
			CheckFragment(folder, id, knownEntries);
		}

		LOG_INFO("[Plugins] " << loaded << " of " << ids.size() << " plugins loaded" << std::endl);
		return loaded;
	}
}
