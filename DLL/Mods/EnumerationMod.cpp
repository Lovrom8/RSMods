#include "../stdafx.h"
#include "EnumerationMod.hpp"
#include "EnumerationDrain.hpp"
#include "EnumerationWatchPolicy.hpp"

namespace {
	constexpr auto kGameLoadedWait = std::chrono::seconds{ 5 };
	constexpr auto kWatcherRetryDelay = std::chrono::seconds{ 1 };
	constexpr DWORD kDlcChangeFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME
		| FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;

	struct HandleCloser {
		void operator()(void* rawHandle) const noexcept {
			if (rawHandle && rawHandle != INVALID_HANDLE_VALUE)
				CloseHandle(rawHandle);
		}
	};

	using UniqueHandle = std::unique_ptr<void, HandleCloser>;

	UniqueHandle OpenDlcDirectory(const std::filesystem::path& folder) {
		const HANDLE handle = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
		return handle == INVALID_HANDLE_VALUE ? UniqueHandle{} : UniqueHandle(handle);
	}

	std::string ToUtf8(std::wstring_view value) {
		if (value.empty())
			return {};

		const int byteCount = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
			nullptr, 0, nullptr, nullptr);
		if (byteCount <= 0)
			return {};

		std::string result(static_cast<std::size_t>(byteCount), '\0');
		WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(),
			byteCount, nullptr, nullptr);
		return result;
	}

	struct PendingChanges {
		std::size_t count = 0;
		std::wstring firstName;
		std::optional<EnumerationWatchPolicy::Clock::time_point> lastRelevant;

		void Record(std::wstring_view name) {
			if (count == 0)
				firstName.assign(name);
			++count;
		}

		void RecordOverflow() {
			Record(L"<buffer overflow>");
			lastRelevant = EnumerationWatchPolicy::Clock::now();
		}

		void SettleIfReady(std::atomic<bool>& automatic, std::atomic<bool>& requested,
			EnumerationWatchPolicy::Clock::time_point now) {
			if (!lastRelevant || !EnumerationWatchPolicy::IsSettled(*lastRelevant, now))
				return;

			if (automatic.load()) {
				requested.store(true, std::memory_order_release);
				LOG_INFO("(ENUMERATION) DLC change settled: records=" << count
					<< ", first=" << ToUtf8(firstName) << std::endl);
			}
			count = 0;
			firstName.clear();
			lastRelevant.reset();
		}

		std::chrono::milliseconds WaitDuration(int fallbackIntervalMs) const {
			auto interval = std::chrono::milliseconds(fallbackIntervalMs);
			if (lastRelevant) {
				const auto now = EnumerationWatchPolicy::Clock::now();
				if (!EnumerationWatchPolicy::IsSettled(*lastRelevant, now)) {
					const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
						EnumerationWatchPolicy::kSettlePeriod - (now - *lastRelevant));
					interval = (std::min)(interval, remaining);
				}
			}
			return interval;
		}
	};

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

	void CollectNotificationChanges(const std::filesystem::path& folder, const DWORD* buffer,
		DWORD byteCount, PendingChanges& pending) {
		const auto* bytes = reinterpret_cast<const std::byte*>(buffer);
		constexpr std::size_t headerSize = offsetof(FILE_NOTIFY_INFORMATION, FileName);
		std::size_t offset = 0;

		while (offset + headerSize <= byteCount) {
			const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(bytes + offset);
			const std::size_t nameBytes = info->FileNameLength;
			if (nameBytes > byteCount - offset - headerSize || nameBytes % sizeof(wchar_t) != 0)
				return;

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
				pending.Record(name);

			if (info->NextEntryOffset == 0)
				return;

			const std::size_t nextOffset = info->NextEntryOffset;
			if (nextOffset < headerSize + nameBytes)
				return;
			offset += nextOffset;
		}
	}

	enum class WatchResult {
		Stopped,
		Failed,
	};

	WatchResult WatchDlcDirectory(HANDLE directory, HANDLE stopEvent, HANDLE changeEvent,
		const std::filesystem::path& folder, const std::string& folderName, std::stop_token st,
		PendingChanges& pending, std::atomic<bool>& automatic, std::atomic<bool>& requested,
		bool& readFailureLogged) {
		std::array<DWORD, 16 * 1024> buffer{};
		OVERLAPPED overlapped{};
		const auto failRead = [&](DWORD error) {
			if (!readFailureLogged) {
				LOG_WARNING("(ENUMERATION) DLC watcher read failed for " << folderName << " (error " << error
					<< "); retrying" << std::endl);
				readFailureLogged = true;
			}
			return WatchResult::Failed;
		};

		while (!st.stop_requested()) {
			ResetEvent(changeEvent);
			overlapped = {};
			overlapped.hEvent = changeEvent;
			const BOOL readStarted = ReadDirectoryChangesW(directory, buffer.data(),
				static_cast<DWORD>(sizeof(buffer)), TRUE, kDlcChangeFilter, nullptr, &overlapped, nullptr);
			if (!readStarted) {
				const DWORD error = GetLastError();
				if (error == ERROR_NOTIFY_ENUM_DIR)
					pending.RecordOverflow();
				return failRead(error);
			}

			bool readPending = true;
			for (;;) {
				DWORD timeout = INFINITE;
				if (pending.lastRelevant) {
					const auto now = EnumerationWatchPolicy::Clock::now();
					if (EnumerationWatchPolicy::IsSettled(*pending.lastRelevant, now)) {
						pending.SettleIfReady(automatic, requested, now);
						continue;
					}
					const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
						EnumerationWatchPolicy::kSettlePeriod - (now - *pending.lastRelevant));
					timeout = static_cast<DWORD>(remaining.count());
				}

				HANDLE waits[] = { stopEvent, changeEvent };
				const DWORD waitResult = WaitForMultipleObjects(2, waits, FALSE, timeout);
				if (waitResult == WAIT_OBJECT_0) {
					CancelIoEx(directory, &overlapped);
					WaitForSingleObject(changeEvent, INFINITE);
					return WatchResult::Stopped;
				}
				if (waitResult == WAIT_TIMEOUT) {
					pending.SettleIfReady(automatic, requested, EnumerationWatchPolicy::Clock::now());
					continue;
				}
				if (waitResult != WAIT_OBJECT_0 + 1) {
					const DWORD error = GetLastError();
					if (readPending) {
						CancelIoEx(directory, &overlapped);
						WaitForSingleObject(changeEvent, INFINITE);
					}
					return failRead(error);
				}

				DWORD bytesReturned = 0;
				const BOOL readCompleted = GetOverlappedResult(directory, &overlapped, &bytesReturned, FALSE);
				readPending = false;
				if (!readCompleted) {
					const DWORD error = GetLastError();
					if (error == ERROR_NOTIFY_ENUM_DIR)
						pending.RecordOverflow();
					return failRead(error);
				}

				readFailureLogged = false;
				if (bytesReturned == 0) {
					pending.RecordOverflow();
				}
				else {
					const std::size_t countBeforeRead = pending.count;
					CollectNotificationChanges(folder, buffer.data(), bytesReturned, pending);
					if (pending.count != countBeforeRead)
						pending.lastRelevant = EnumerationWatchPolicy::Clock::now();
				}
				break;
			}
		}
		return WatchResult::Stopped;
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
	automatic.store(c.When(Setting::ForceReEnumerationEnabled) == When::Automatic);

	intervalMs.store(c.Int(Setting::CheckForNewSongsInterval));
}

void EnumerationMod::MonitorDlcDirectory(std::stop_token st) {
	std::error_code pathError;
	std::filesystem::path dlcFolder = std::filesystem::current_path(pathError);
	if (!pathError)
		dlcFolder /= L"dlc";
	const std::string folderName = pathError ? "<current directory unavailable>" : ToUtf8(dlcFolder.native());

	const HANDLE stopHandleCreated = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	const DWORD stopEventError = stopHandleCreated ? ERROR_SUCCESS : GetLastError();
	UniqueHandle stopEvent(stopHandleCreated);
	const HANDLE changeHandleCreated = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	const DWORD changeEventError = changeHandleCreated ? ERROR_SUCCESS : GetLastError();
	UniqueHandle changeEvent(changeHandleCreated);
	const bool watcherReady = stopEvent && changeEvent;
	const DWORD watcherSetupError = stopEvent ? changeEventError : stopEventError;
	const HANDLE stopHandle = stopEvent.get();
	std::stop_callback stopCallback(st, [stopHandle] {
		if (stopHandle)
			SetEvent(stopHandle);
	});
	PendingChanges pending;

	const auto waitForStop = [&](std::chrono::milliseconds duration) {
		if (!stopEvent)
			return WaitFor(st, duration);
		return WaitForSingleObject(stopEvent.get(), static_cast<DWORD>(duration.count())) == WAIT_OBJECT_0;
	};
	const auto recordFallbackChange = [&](int& previousCount, int currentCount) {
		if (previousCount == currentCount)
			return;
		const int oldCount = previousCount;
		previousCount = currentCount;
		if (!automatic.load())
			return;

		enumerationRequested.store(true, std::memory_order_release);
		LOG_INFO("(ENUMERATION) DLC count fallback requested: " << oldCount << " -> " << currentCount
			<< " entries" << std::endl);
	};

	while (!GameState::GameLoaded) {
		if (waitForStop(std::chrono::duration_cast<std::chrono::milliseconds>(kGameLoadedWait)))
			return;
	}

	bool watcherUnavailableLogged = false;
	bool readFailureLogged = false;
	bool fallbackActive = false;
	int previousDlcCount = 0;

	while (!st.stop_requested()) {
		UniqueHandle directory;
		if (watcherReady && !pathError)
			directory = OpenDlcDirectory(dlcFolder);

		if (!directory) {
			const DWORD error = !watcherReady ? watcherSetupError
				: pathError ? ERROR_PATH_NOT_FOUND : GetLastError();
			if (!watcherUnavailableLogged) {
				LOG_WARNING("(ENUMERATION) DLC watcher unavailable for " << folderName << " (error " << error
					<< "); using count fallback at " << intervalMs.load() << " ms" << std::endl);
				watcherUnavailableLogged = true;
			}
			if (!fallbackActive) {
				previousDlcCount = Enumeration::GetCurrentDLCCount();
				fallbackActive = true;
			}
			if (waitForStop(pending.WaitDuration(intervalMs.load())))
				return;

			pending.SettleIfReady(automatic, enumerationRequested, EnumerationWatchPolicy::Clock::now());
			recordFallbackChange(previousDlcCount, Enumeration::GetCurrentDLCCount());
			continue;
		}

		watcherUnavailableLogged = false;
		LOG_INFO("(ENUMERATION) DLC watcher started: " << folderName << std::endl);
		if (fallbackActive) {
			recordFallbackChange(previousDlcCount, Enumeration::GetCurrentDLCCount());
			fallbackActive = false;
		}

		const WatchResult result = WatchDlcDirectory(directory.get(), stopEvent.get(), changeEvent.get(),
			dlcFolder, folderName, st, pending, automatic, enumerationRequested, readFailureLogged);
		if (result == WatchResult::Stopped)
			return;

		previousDlcCount = Enumeration::GetCurrentDLCCount();
		fallbackActive = true;
		if (waitForStop(std::chrono::duration_cast<std::chrono::milliseconds>(kWatcherRetryDelay)))
			return;
	}
}

bool EnumerationMod::WaitFor(std::stop_token st, std::chrono::milliseconds duration) {
	std::unique_lock lock(waitMutex);
	waitCondition.wait_for(lock, st, duration, [] { return false; });
	return st.stop_requested();
}


static Framework::ModRegistrar<EnumerationMod> _enumerationReg;
