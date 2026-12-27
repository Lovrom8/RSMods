#include "../stdafx.h"
#include "EnumerationMod.hpp"
#include "EnumerationDrain.hpp"
#include "EnumerationWatchPolicy.hpp"
#include "../LnpSiteCheck.hpp"
#include "../Framework/SearchTypingGate.hpp"

namespace {
	constexpr auto kGameLoadedWait = std::chrono::seconds{ 5 };
	constexpr auto kFollowUpPollPeriod = EnumerationWatchPolicy::kFollowUpPollPeriod;
	constexpr DWORD kDlcChangeFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME
		| FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
	constexpr uintptr_t kSeptember2022SongListTickSlot = 0x011B7308;
	constexpr uintptr_t kSeptember2022SongListTick = 0x00650500;
	constexpr uintptr_t kSeptember2022RefreshFlagRead = 0x006506ED;
	constexpr std::array<unsigned char, 4> kSeptember2022SongListTickPointer = { 0x00, 0x05, 0x65, 0x00 };
	constexpr std::array<unsigned char, 9> kSongListTickPrologue = {
		0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x5C
	};
	constexpr std::array<unsigned char, 8> kSongListRefreshFlagRead = {
		0x8A, 0x83, 0x34, 0x03, 0x00, 0x00, 0x84, 0xC0
	};

	using SongListTickFn = int(__fastcall*)(void*, void*);
	std::atomic<bool> g_songListRefreshPending = false;
	std::atomic<bool> g_clearFailedKeysPending = false;
	std::mutex g_followUpMutex;
	std::vector<std::string> g_followUpPaths;
	HANDLE g_followUpWakeEvent = nullptr;
	SongListTickFn g_originalSongListTick = nullptr;
	MemUtil::PreparedPatchSet g_songListRefreshPatch;
	bool g_songListRefreshInstallAttempted = false;
	// The base screen's search-mode byte.
	constexpr uintptr_t kSearchModeOffset = 0x30;
	bool g_reportsSearchFlag = false;

	// Hook-thread state for the bounded re-arm; row offsets are confirmed for the 2022 build only.
	constexpr uintptr_t kRowsBeginOffset = 0x2C8;
	constexpr uintptr_t kRowsEndOffset = 0x2CC;
	constexpr uintptr_t kRefreshFlagOffset = 0x334;
	// Failed-manifest song keys: a vector of 24-byte utf8strings, begin/end at +0x328/+0x32C.
	constexpr uintptr_t kFailedKeysBeginOffset = 0x328;
	constexpr uintptr_t kFailedKeysEndOffset = 0x32C;
	constexpr std::uint32_t kFailedKeyStride = 0x18;
	constexpr std::uint32_t kFailedKeysSane = 4096;
	// STLport string destructor (thiscall, ECX = string, plain ret); the list's own vector destructor
	// runs the same body per element.
	constexpr uintptr_t kSeptember2022StringDestroy = 0x0085C810;
	constexpr std::array<unsigned char, 8> kStringDestroyPrologue = { 0x8B, 0x41, 0x14, 0x8D, 0x51, 0x10, 0x3B, 0xC2 };
	using StringDestroyFn = void(__fastcall*)(void*, void*);
	unsigned char* g_followList = nullptr;
	bool g_followActive = false;
	int g_rowsBefore = -1;
	int g_rearmsLeft = 0;
	std::chrono::steady_clock::time_point g_followAt{};

	int ReadRowCount(unsigned char* list) {
		if (GameVersion::Current() != Framework::GameVersion::Build::September2022)
			return -1;
		std::uint32_t begin = 0;
		std::uint32_t end = 0;
		const uintptr_t base = reinterpret_cast<uintptr_t>(list);
		if (!MemUtil::TryRead(base + kRowsBeginOffset, begin) || !MemUtil::TryRead(base + kRowsEndOffset, end))
			return -1;
		return EnumerationWatchPolicy::SongListRowCount(begin, end);
	}

	// Game thread, 2022 only. BuildSongList skips every key in this vector, so emptying it lets a
	// song the list dropped after a failed manifest load come back. Each string is destroyed with the
	// game's own destructor, then the vector end is reset to begin.
	void ClearFailedKeys(unsigned char* list) {
		if (GameVersion::Current() != Framework::GameVersion::Build::September2022)
			return;
		std::uint32_t begin = 0;
		std::uint32_t end = 0;
		const uintptr_t base = reinterpret_cast<uintptr_t>(list);
		if (!MemUtil::TryRead(base + kFailedKeysBeginOffset, begin) || !MemUtil::TryRead(base + kFailedKeysEndOffset, end))
			return;
		if (!begin || end < begin || (end - begin) % kFailedKeyStride != 0 || (end - begin) / kFailedKeyStride > kFailedKeysSane) {
			LOG_WARNING("(ENUMERATION) Failed-key vector looks wrong, left alone" << std::endl);
			return;
		}
		const std::uint32_t count = (end - begin) / kFailedKeyStride;
		if (count == 0)
			return;
		if (!MemUtil::MatchesBytes(kSeptember2022StringDestroy, kStringDestroyPrologue)) {
			LOG_WARNING("(ENUMERATION) String destructor did not match, failed keys left alone" << std::endl);
			return;
		}
		const auto destroy = reinterpret_cast<StringDestroyFn>(kSeptember2022StringDestroy);
		for (std::uint32_t element = begin; element < end; element += kFailedKeyStride)
			destroy(reinterpret_cast<void*>(element), nullptr);
		*reinterpret_cast<std::uint32_t*>(base + kFailedKeysEndOffset) = begin;
		LOG_INFO("(ENUMERATION) Cleared " << count << " failed song key(s) so a returned song is listed again" << std::endl);
	}

	struct HandleCloser {
		void operator()(void* rawHandle) const noexcept {
			if (rawHandle && rawHandle != INVALID_HANDLE_VALUE)
				CloseHandle(rawHandle);
		}
	};

	using UniqueHandle = std::unique_ptr<void, HandleCloser>;

	struct FollowUpWakeRegistration {
		HANDLE handle;
		~FollowUpWakeRegistration() {
			std::lock_guard lock(g_followUpMutex);
			if (g_followUpWakeEvent == handle)
				g_followUpWakeEvent = nullptr;
		}
	};

	bool SameFileVersion(const WIN32_FILE_ATTRIBUTE_DATA& attributes, const BY_HANDLE_FILE_INFORMATION& file) {
		const auto attributeSize = (static_cast<unsigned long long>(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
		const auto fileSize = (static_cast<unsigned long long>(file.nFileSizeHigh) << 32) | file.nFileSizeLow;
		const auto attributeTime = (static_cast<unsigned long long>(attributes.ftLastWriteTime.dwHighDateTime) << 32)
			| attributes.ftLastWriteTime.dwLowDateTime;
		const auto fileTime = (static_cast<unsigned long long>(file.ftLastWriteTime.dwHighDateTime) << 32)
			| file.ftLastWriteTime.dwLowDateTime;
		return attributeSize == fileSize && attributeTime == fileTime;
	}

	bool FollowUpPathIsReady(const std::string& path) {
		wchar_t wide[MAX_PATH * 2]{};
		const int converted = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, wide, MAX_PATH * 2);
		if (!converted)
			return false;

		WIN32_FILE_ATTRIBUTE_DATA before{};
		if (!GetFileAttributesExW(wide, GetFileExInfoStandard, &before)) {
			const DWORD error = GetLastError();
			return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
		}

		const HANDLE rawFile = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
			FILE_FLAG_RANDOM_ACCESS, nullptr);
		if (rawFile == INVALID_HANDLE_VALUE)
			return false;
		UniqueHandle file(rawFile);

		BY_HANDLE_FILE_INFORMATION opened{};
		WIN32_FILE_ATTRIBUTE_DATA after{};
		const bool readHandle = GetFileInformationByHandle(file.get(), &opened) != FALSE;
		const bool statAfter = GetFileAttributesExW(wide, GetFileExInfoStandard, &after) != FALSE;
		return readHandle && statAfter && SameFileVersion(before, opened) && SameFileVersion(after, opened);
	}

	bool HasFollowUpPaths() {
		std::lock_guard lock(g_followUpMutex);
		return !g_followUpPaths.empty();
	}

	void SignalFollowUpWatcher() {
		std::lock_guard lock(g_followUpMutex);
		if (g_followUpWakeEvent)
			SetEvent(g_followUpWakeEvent);
	}

	bool TryCompleteFollowUp() {
		std::vector<std::string> paths;
		{
			std::lock_guard lock(g_followUpMutex);
			paths = g_followUpPaths;
		}
		if (paths.empty())
			return false;

		unsigned int ready = 0;
		for (const auto& path : paths)
			if (FollowUpPathIsReady(path))
				++ready;
		if (!EnumerationWatchPolicy::ShouldRequestFollowUp(static_cast<unsigned int>(paths.size()), ready))
			return false;

		std::lock_guard lock(g_followUpMutex);
		if (g_followUpPaths != paths)
			return false;
		g_followUpPaths.clear();
		return true;
	}

	UniqueHandle OpenDlcDirectory(const std::filesystem::path& folder) {
		const HANDLE handle = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
		return handle == INVALID_HANDLE_VALUE ? UniqueHandle{} : UniqueHandle(handle);
	}

	int __fastcall SongListTickHook(void* self, void* edx) {
		auto* list = static_cast<unsigned char*>(self);
		const bool reportsSearch = list && g_reportsSearchFlag;
		if (reportsSearch)
			SearchTypingGate::BeginTick(list[kSearchModeOffset] != 0);

		if (list && g_songListRefreshPending.load(std::memory_order_acquire)) {
			std::uint32_t state = 0;
			const uintptr_t stateAddress = reinterpret_cast<uintptr_t>(list) + 0x10C;
			if (MemUtil::TryRead(stateAddress, state)
				&& EnumerationWatchPolicy::ShouldRefreshSongList(true, state)
				&& g_songListRefreshPending.exchange(false, std::memory_order_acq_rel)) {
				if (g_clearFailedKeysPending.exchange(false, std::memory_order_acq_rel))
					ClearFailedKeys(list);
				list[kRefreshFlagOffset] = 1;
				g_followList = list;
				g_followActive = true;
				g_rowsBefore = ReadRowCount(list);
				g_rearmsLeft = EnumerationWatchPolicy::kSongListRearms;
				g_followAt = std::chrono::steady_clock::now() + EnumerationWatchPolicy::kSongListRearmDelay;
			}
		}

		// Once the game consumed the flag, compare row counts and re-arm a bounded number of times.
		if (list && g_followActive) {
			std::uint32_t state = 0;
			if (list != g_followList)
				g_followActive = false;
			else if (list[kRefreshFlagOffset] == 0 && std::chrono::steady_clock::now() >= g_followAt
				&& MemUtil::TryRead(reinterpret_cast<uintptr_t>(list) + 0x10C, state) && state == 0x12) {
				const int rowsNow = ReadRowCount(list);
				switch (EnumerationWatchPolicy::NextRefreshStep(g_rowsBefore, rowsNow, g_rearmsLeft)) {
				case EnumerationWatchPolicy::RefreshFollowUp::Rearm:
					--g_rearmsLeft;
					list[kRefreshFlagOffset] = 1;
					g_followAt = std::chrono::steady_clock::now() + EnumerationWatchPolicy::kSongListRearmDelay;
					LOG_INFO("(ENUMERATION) Song-list rows unchanged at " << rowsNow << ", refresh re-armed ("
						<< g_rearmsLeft << " left)" << std::endl);
					break;
				case EnumerationWatchPolicy::RefreshFollowUp::GiveUp:
					g_followActive = false;
					LOG_INFO("(ENUMERATION) Song-list rows still " << rowsNow << " after the re-arms" << std::endl);
					break;
				case EnumerationWatchPolicy::RefreshFollowUp::Done:
					g_followActive = false;
					LOG_INFO("(ENUMERATION) Song-list rows " << g_rowsBefore << " -> " << rowsNow << std::endl);
					break;
				default:
					g_followActive = false;
					break;
				}
			}
		}

		const int result = g_originalSongListTick(self, edx);
		if (reportsSearch)
			SearchTypingGate::EndTick();

		return result;
	}

	void InstallSongListRefresh() {
		if (g_songListRefreshInstallAttempted)
			return;
		g_songListRefreshInstallAttempted = true;

		uintptr_t slotAddress = 0;
		uintptr_t originalTick = 0;
		std::vector<unsigned char> expectedSlotBytes;
		bool codeSitesMatch = false;
		switch (GameVersion::Current()) {
		case Framework::GameVersion::Build::September2022:
			slotAddress = kSeptember2022SongListTickSlot;
			originalTick = kSeptember2022SongListTick;
			expectedSlotBytes.assign(kSeptember2022SongListTickPointer.begin(),
				kSeptember2022SongListTickPointer.end());
			codeSitesMatch = MemUtil::MatchesBytes(originalTick, kSongListTickPrologue)
				&& MemUtil::MatchesBytes(kSeptember2022RefreshFlagRead, kSongListRefreshFlagRead);
			g_reportsSearchFlag = true;
			break;
		case Framework::GameVersion::Build::LearnAndPlayDec2024: {
			const auto base = static_cast<std::uint32_t>(LnpSites::Base());
			slotAddress = LnpSites::At(LnpSites::kSongListTickSlot);
			originalTick = LnpSites::At(LnpSites::kSongListTick);
			codeSitesMatch = base
				&& LnpSites::Expand(LnpSites::kSongListTickSlot.bytes, base, expectedSlotBytes)
				&& LnpSites::Matches(LnpSites::kSongListTick)
				&& LnpSites::Matches(LnpSites::kSongListRefreshFlagRead);
			g_reportsSearchFlag = true;
			break;
		}
		default:
			LOG_WARNING("(ENUMERATION) Song-list refresh disabled on an unsupported build" << std::endl);
			return;
		}

		if (!codeSitesMatch) {
			LOG_WARNING("(ENUMERATION) Song-list refresh code did not match; slot left unchanged" << std::endl);
			return;
		}

		const uintptr_t replacementTick = reinterpret_cast<uintptr_t>(&SongListTickHook);
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(slotAddress);
		request.kind = MemUtil::PreparedPatchKind::PointerStore;
		request.expectedBytes = expectedSlotBytes;
		request.replacementBytes = std::span<const unsigned char>(
			reinterpret_cast<const unsigned char*>(&replacementTick), sizeof(replacementTick));
		request.length = sizeof(void*);
		if (!g_songListRefreshPatch.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1))) {
			g_songListRefreshPatch.Report("(ENUMERATION) Song-list refresh");
			g_songListRefreshPatch.Reset();
			return;
		}

		LOG_INFO("(ENUMERATION) Song-list Tick slot at 0x" << std::hex << slotAddress << " points to 0x"
			<< originalTick << std::dec << std::endl);
		g_originalSongListTick = reinterpret_cast<SongListTickFn>(originalTick);
		const auto result = g_songListRefreshPatch.Commit();
		g_songListRefreshPatch.Report("(ENUMERATION) Song-list refresh");
		if (result != MemUtil::PatchResult::Installed && result != MemUtil::PatchResult::RollbackIncomplete) {
			g_songListRefreshPatch.Reset();
			g_originalSongListTick = nullptr;
		}
	}

	EnumerationWatchPolicy::ChangeAction ConvertChangeAction(DWORD action) {
		switch (action) {
		case FILE_ACTION_ADDED:
			return EnumerationWatchPolicy::ChangeAction::Added;
		case FILE_ACTION_REMOVED:
			return EnumerationWatchPolicy::ChangeAction::Removed;
		case FILE_ACTION_MODIFIED:
			return EnumerationWatchPolicy::ChangeAction::Modified;
		case FILE_ACTION_RENAMED_OLD_NAME:
			return EnumerationWatchPolicy::ChangeAction::RenamedOldName;
		case FILE_ACTION_RENAMED_NEW_NAME:
			return EnumerationWatchPolicy::ChangeAction::RenamedNewName;
		default:
			return EnumerationWatchPolicy::ChangeAction::Unknown;
		}
	}

	std::size_t CountRelevantChanges(const std::filesystem::path& folder, const DWORD* buffer,
		DWORD byteCount) {
		const auto* bytes = reinterpret_cast<const std::byte*>(buffer);
		constexpr std::size_t headerSize = offsetof(FILE_NOTIFY_INFORMATION, FileName);
		std::size_t offset = 0;
		std::size_t count = 0;

		while (offset + headerSize <= byteCount) {
			const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(bytes + offset);
			const std::size_t nameBytes = info->FileNameLength;
			if (nameBytes > byteCount - offset - headerSize || nameBytes % sizeof(wchar_t) != 0)
				break;

			const std::wstring_view name(info->FileName, nameBytes / sizeof(wchar_t));
			const auto action = ConvertChangeAction(info->Action);
			bool isDirectory = false;
			if (action != EnumerationWatchPolicy::ChangeAction::Unknown
				&& action != EnumerationWatchPolicy::ChangeAction::Removed
				&& action != EnumerationWatchPolicy::ChangeAction::RenamedOldName
				&& !EnumerationWatchPolicy::EndsWithPsarc(name)) {
				const std::filesystem::path changedPath = folder / std::wstring(name);
				const DWORD attributes = GetFileAttributesW(changedPath.c_str());
				isDirectory = attributes != INVALID_FILE_ATTRIBUTES
					&& (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
			}
			if (EnumerationWatchPolicy::IsRelevantChange(name, isDirectory, action))
				++count;

			if (info->NextEntryOffset == 0)
				break;

			const std::size_t nextOffset = info->NextEntryOffset;
			if (nextOffset < headerSize + nameBytes)
				break;
			offset += nextOffset;
		}
		return count;
	}


}

using Framework::ModContext;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::SettingDefs;
using Framework::Enum;
using Framework::Numeric;
using Settings::When;
namespace Setting = Settings::Setting;

SettingDefs EnumerationMod::Settings() const {
	return {
		Enum(Setting::ForceReEnumerationEnabled, "Force Enumeration")
			.Hint("Game will automatically start an enumeration sequence when a new psarc (CDLC) file is detected in the dlc folder.\nNot necessary to enable if you are already using Rocksniffer to do the same thing.")
			.Ini("Toggle Switches", "ForceReEnumeration")
			.Choices({ "off", "manual", "automatic" }, "off")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
		Numeric(Setting::CheckForNewSongsInterval, "Song Scan Interval (seconds)")
			.Hint("How often (in seconds) to scan for new CDLC when automatic enumeration is enabled.")
			.Ini("Mod Settings", "CheckForNewSongsInterval")
			.Default("5000")
			.Range(100, 100000000)
			.Scale(0.001)
			.WithVisibleWhen(Setting::ForceReEnumerationEnabled, "automatic"),
		Framework::KeyBind(Setting::Key::ForceReEnumeration, "Force Re-Enumeration", "F"),
	};
}

void EnumerationMod::OnInitialize(ModContext& c) {
	c.Commands().BindSetting(
		Setting::Key::ForceReEnumeration,
		KeyEdge::Up,
		Availability::Active,
		[](ModContext&, const KeyEvent&) {
			Enumeration::ForceEnumeration();
		},
		[](const ModContext& context, const KeyEvent&) {
			return context.When(Setting::ForceReEnumerationEnabled) == When::Manual;
		},
		"Force Enumeration");

	UpdateSettings(c);
	InstallSongListRefresh();
	monitorThread = std::jthread([this](std::stop_token st) { MonitorDlcDirectory(st); });
}

void EnumerationMod::OnSettingsChanged(ModContext& c) {
	UpdateSettings(c);
}

// Runs on the main thread. ForceEnumeration() writes game memory, so it must never be
// called from the monitor thread; the monitor only flags DLC changes.
void EnumerationMod::OnTick(ModContext&) {
	EnumerationDrain::NoteMenu(GameState::currentMenu);

	if (enumerationRequested.exchange(false))
		Enumeration::ForceEnumeration();
}

void EnumerationMod::OnShutdown(ModContext&) {
	monitorThread.request_stop();

	if (monitorThread.joinable()) {
		monitorThread.join();
	}
}

void EnumerationMod::UpdateSettings(const ModContext& c) {
	const bool enabled = c.When(Setting::ForceReEnumerationEnabled) == When::Automatic;
	automatic.store(enabled);
	if (enabled && HasFollowUpPaths())
		SignalFollowUpWatcher();

	intervalMs.store(c.Int(Setting::CheckForNewSongsInterval));
}

void EnumerationMod::RequestSongListRefresh(bool clearFailedKeys) {
	if (clearFailedKeys)
		g_clearFailedKeysPending.store(true, std::memory_order_release);
	g_songListRefreshPending.store(true, std::memory_order_release);
}

void EnumerationMod::RequestFollowUpScan(std::vector<std::string> paths) {
	if (paths.empty())
		return;

	{
		std::lock_guard lock(g_followUpMutex);
		for (auto& path : paths) {
			if (std::find(g_followUpPaths.begin(), g_followUpPaths.end(), path) == g_followUpPaths.end())
				g_followUpPaths.push_back(std::move(path));
		}
		if (g_followUpWakeEvent)
			SetEvent(g_followUpWakeEvent);
	}
}

void EnumerationMod::MonitorDlcDirectory(std::stop_token st) {
	using namespace std::chrono;
	using EnumerationWatchPolicy::Clock;

	wchar_t executable[MAX_PATH]{};
	const DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
	const auto folder = length && length < MAX_PATH
		? std::filesystem::path(executable).parent_path() / L"dlc" : std::filesystem::path{};

	UniqueHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
	UniqueHandle changeEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
	UniqueHandle followUpEvent(CreateEventW(nullptr, FALSE, FALSE, nullptr));
	{
		std::lock_guard lock(g_followUpMutex);
		g_followUpWakeEvent = static_cast<HANDLE>(followUpEvent.get());
		if (g_followUpWakeEvent && !g_followUpPaths.empty())
			SetEvent(g_followUpWakeEvent);
	}
	FollowUpWakeRegistration followUpRegistration{ static_cast<HANDLE>(followUpEvent.get()) };
	const HANDLE stopHandle = stopEvent.get();
	std::stop_callback stopCallback(st, [stopHandle] {
		if (stopHandle)
			SetEvent(stopHandle);
	});

	while (!GameState::GameLoaded) {
		if (WaitFor(st, kGameLoadedWait))
			return;
	}

	UniqueHandle directory;
	std::array<DWORD, 16 * 1024> buffer{};
	std::optional<Clock::time_point> lastChange;
	std::optional<Clock::time_point> nextFollowUpPoll;
	std::size_t records = 0;
	std::optional<int> fallbackCount;

	while (!st.stop_requested()) {
		if (!directory && stopEvent && changeEvent && !folder.empty())
			directory = OpenDlcDirectory(folder);

		if (directory)
			ResetEvent(changeEvent.get());
		OVERLAPPED read{};
		read.hEvent = changeEvent.get();
		if (directory && ReadDirectoryChangesW(directory.get(), buffer.data(),
			static_cast<DWORD>(sizeof(buffer)), TRUE, kDlcChangeFilter, nullptr, &read, nullptr)) {
			HANDLE waits[] = { stopEvent.get(), changeEvent.get(), followUpEvent.get() };
			const DWORD waitCount = followUpEvent ? 3 : 2;
			DWORD result;
			do {
				const auto now = Clock::now();
				const bool retryPending = automatic.load() && HasFollowUpPaths();
				if (retryPending && !nextFollowUpPoll)
					nextFollowUpPoll = now;
				if (!retryPending)
					nextFollowUpPoll.reset();

				auto remaining = lastChange
					? ceil<milliseconds>(*lastChange + EnumerationWatchPolicy::kSettlePeriod - Clock::now())
					: milliseconds{ INFINITE };
				if (nextFollowUpPoll)
					remaining = (std::min)(remaining, ceil<milliseconds>(*nextFollowUpPoll - now));
				else if (!followUpEvent)
					remaining = (std::min)(remaining, duration_cast<milliseconds>(kFollowUpPollPeriod));
				const DWORD timeout = static_cast<DWORD>((std::max)(remaining, milliseconds::zero()).count());
				result = WaitForMultipleObjects(waitCount, waits, FALSE, timeout);
				if (result == WAIT_TIMEOUT) {
					const auto timedOutAt = Clock::now();
					if (lastChange && EnumerationWatchPolicy::IsSettled(*lastChange, timedOutAt)) {
						if (automatic.load()) {
							enumerationRequested.store(true, std::memory_order_release);
							LOG_INFO("(ENUMERATION) DLC change settled: records=" << records << std::endl);
						}
						lastChange.reset();
						records = 0;
					}
					if (nextFollowUpPoll && timedOutAt >= *nextFollowUpPoll) {
						if (automatic.load() && TryCompleteFollowUp()) {
							enumerationRequested.store(true, std::memory_order_release);
							LOG_INFO("(ENUMERATION) Deferred DLC packages are readable; follow-up scan queued" << std::endl);
							nextFollowUpPoll.reset();
						}
						else {
							nextFollowUpPoll = HasFollowUpPaths() && automatic.load()
								? std::optional<Clock::time_point>(timedOutAt + kFollowUpPollPeriod) : std::nullopt;
						}
					}
				}
				else if (waitCount == 3 && result == WAIT_OBJECT_0 + 2) {
					nextFollowUpPoll = Clock::now();
				}
			} while (result == WAIT_TIMEOUT || (waitCount == 3 && result == WAIT_OBJECT_0 + 2));

			DWORD bytes = 0;
			if (result != WAIT_OBJECT_0 + 1) {
				CancelIoEx(directory.get(), &read);
				GetOverlappedResult(directory.get(), &read, &bytes, TRUE);
				if (st.stop_requested())
					return;
			}
			else if (GetOverlappedResult(directory.get(), &read, &bytes, FALSE)) {
				const auto count = bytes ? CountRelevantChanges(folder, buffer.data(), bytes) : 1;
				if (count) {
					records += count;
					lastChange = Clock::now();
				}
				fallbackCount.reset();
				continue;
			}
			else if (GetLastError() == ERROR_NOTIFY_ENUM_DIR) {
				++records;
				lastChange = Clock::now();
			}
		}
		else if (directory && GetLastError() == ERROR_NOTIFY_ENUM_DIR) {
			++records;
			lastChange = Clock::now();
		}

		directory.reset();
		if (!fallbackCount) {
			LOG_WARNING("(ENUMERATION) DLC watcher unavailable; using count fallback" << std::endl);
			fallbackCount = folder.empty() ? 0 : Enumeration::GetFileCount(folder);
		}
		auto delay = milliseconds{ intervalMs.load() };
		if (lastChange)
			delay = (std::min)(delay, ceil<milliseconds>(*lastChange + EnumerationWatchPolicy::kSettlePeriod - Clock::now()));
		const bool retryPending = automatic.load() && HasFollowUpPaths();
		if (retryPending && !nextFollowUpPoll)
			nextFollowUpPoll = Clock::now();
		if (retryPending)
			delay = (std::min)(delay, ceil<milliseconds>(*nextFollowUpPoll - Clock::now()));
		else if (!followUpEvent)
			delay = (std::min)(delay, duration_cast<milliseconds>(kFollowUpPollPeriod));

		HANDLE fallbackWaits[] = { stopEvent.get(), followUpEvent.get() };
		const DWORD fallbackWaitCount = followUpEvent ? 2 : 1;
		const DWORD fallbackTimeout = static_cast<DWORD>((std::max)(delay, milliseconds::zero()).count());
		const DWORD fallbackResult = WaitForMultipleObjects(fallbackWaitCount, fallbackWaits, FALSE, fallbackTimeout);
		if (fallbackResult == WAIT_OBJECT_0 || st.stop_requested())
			return;
		if (fallbackWaitCount == 2 && fallbackResult == WAIT_OBJECT_0 + 1) {
			nextFollowUpPoll = Clock::now();
			if (automatic.load() && TryCompleteFollowUp()) {
				enumerationRequested.store(true, std::memory_order_release);
				LOG_INFO("(ENUMERATION) Deferred DLC packages are readable; follow-up scan queued" << std::endl);
				nextFollowUpPoll.reset();
			}
			else {
				nextFollowUpPoll = HasFollowUpPaths() && automatic.load()
					? std::optional<Clock::time_point>(Clock::now() + kFollowUpPollPeriod) : std::nullopt;
			}
			continue;
		}
		if (fallbackResult != WAIT_TIMEOUT)
			continue;

		const auto timedOutAt = Clock::now();
		if (nextFollowUpPoll && timedOutAt >= *nextFollowUpPoll) {
			if (automatic.load() && TryCompleteFollowUp()) {
				enumerationRequested.store(true, std::memory_order_release);
				LOG_INFO("(ENUMERATION) Deferred DLC packages are readable; follow-up scan queued" << std::endl);
				nextFollowUpPoll.reset();
			}
			else {
				nextFollowUpPoll = HasFollowUpPaths() && automatic.load()
					? std::optional<Clock::time_point>(timedOutAt + kFollowUpPollPeriod) : std::nullopt;
			}
		}

		const int before = *fallbackCount;
		fallbackCount = folder.empty() ? 0 : Enumeration::GetFileCount(folder);
		const bool settled = lastChange && EnumerationWatchPolicy::IsSettled(*lastChange, Clock::now());
		if (automatic.load() && (before != *fallbackCount || settled)) {
			enumerationRequested.store(true, std::memory_order_release);
			LOG_INFO("(ENUMERATION) DLC count fallback requested: " << before << " -> " << *fallbackCount
				<< " entries, pending records=" << records << std::endl);
		}
		if (settled) {
			lastChange.reset();
			records = 0;
		}
	}
}

bool EnumerationMod::WaitFor(std::stop_token st, std::chrono::milliseconds duration) {
	std::unique_lock lock(waitMutex);
	waitCondition.wait_for(lock, st, duration, [] { return false; });
	return st.stop_requested();
}


static Framework::ModRegistrar<EnumerationMod> _enumerationReg;
