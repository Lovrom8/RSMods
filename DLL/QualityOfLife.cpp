#include "stdafx.h"
#include "QualityOfLife.hpp"
#include "BorderlessWindow.hpp"
#include "DesktopModeRestore.hpp"
#include "EngineString.hpp"
#include "Mods/DxvkFrameBudget.hpp"
#ifdef _DEBUG
#include "Framework/RenderThreadLog.hpp"
#endif
#include "SitePatchGroup.hpp"
#include "VersioningStruct.h"

#include <atomic>
#include <memory>
#include <unordered_map>

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;
	// Startup site groups are installed from MainThread and stay owned for the process lifetime.
	std::vector<std::unique_ptr<PatchedSiteGroup>> retainedSiteGroups;

	void InstallSites(const char* action, CaptureResult captured) {
		SitePatch::InstallRetained(retainedSiteGroups, "QOL", action, std::move(captured));
	}

	// A menu only finishes loading once its object is ready AND its Flash movie exists. The movie is only made once the game
	// answers the menu's request for its movie file, and it only answers if it can find that file in its index of the game's
	// files. When the intro ends, the game (re)builds that index in the background, which takes a second or two (longer on slow
	// drives). With a very short intro (Fast Load) the title screen asks for its movie while the index is still being built, the
	// file isn't in it yet, no answer is ever sent, nothing asks again, and the game sits on the loading screen forever.
	// Asking again once the file has been indexed lets the game finish the menu the normal way.
	// A normal answer arrives within a frame or two (5-30 ms). Waiting on both time and frames between requests means a long
	// hitch can't trigger a retry while the real answer is still on its way, which would make the movie twice.
	constexpr ULONGLONG softLockRetryDelayMs = 250;
	constexpr unsigned softLockRetryDelayFrames = 3;
	constexpr ULONGLONG softLockGiveUpMs = 30000;		// Indexing finishes long before this, even on slow drives.
	constexpr int softLockLogEvery = 20;				// Log the first retry, then about every 5 seconds.
	unsigned menuLoadFrames = 0;

	struct StuckMenu {
		ULONGLONG firstStuck = 0;
		ULONGLONG since = 0;
		unsigned sinceFrame = 0;
		int retries = 0;
		bool gaveUp = false;
		bool seen = false;
		std::string name;
	};

	std::unordered_map<uintptr_t, StuckMenu> stuckMenus;		// By menu load state. Game thread only.
	std::unordered_map<uint64_t, uintptr_t> menuMovies;			// Owner id -> menu movie object. Game thread only.

	uint32_t ReadU32(uintptr_t address) {
		uint32_t value = 0;
		MemUtil::TryRead(address, value);
		return value;
	}

	uint8_t ReadU8(uintptr_t address) {
		uint8_t value = 0;
		MemUtil::TryRead(address, value);
		return value;
	}

	uint64_t OwnerIdOf(uintptr_t movie) {
		const uint32_t owner = ReadU32(movie + 0x0c);
		return (static_cast<uint64_t>(ReadU32(owner + 0x54)) << 32) | ReadU32(owner + 0x50);
	}

	bool IsLiveMenuMovie(uintptr_t movie, uint64_t ownerId) {
		return ReadU32(movie) == Offsets::ptr_menuMovieVTable.GetValue() && OwnerIdOf(movie) == ownerId;
	}

	/// The game's movie request: movie object in EAX, 8 byte request id by value on the stack, cleans its own stack (RET 8).
	void __declspec(naked) __cdecl SendMenuMovieRequest(uintptr_t /*function*/, uintptr_t /*movie*/, uint32_t /*requestIdHigh*/, uint32_t /*requestIdLow*/) {
		__asm {
			push ebp
			mov ebp, esp
			push ebx
			push esi
			push edi
			push dword ptr [ebp + 20]
			push dword ptr [ebp + 16]
			mov eax, dword ptr [ebp + 12]
			call dword ptr [ebp + 8]
			pop edi
			pop esi
			pop ebx
			pop ebp
			ret
		}
	}

	void __stdcall RememberMenuMovie(uintptr_t movie) {
		if (menuMovies.size() > 256) {
			for (auto it = menuMovies.begin(); it != menuMovies.end();)
				it = IsLiveMenuMovie(it->second, it->first) ? std::next(it) : menuMovies.erase(it);
		}
		menuMovies[OwnerIdOf(movie)] = movie;
	}

	/// Runs every frame, just before the game updates the menus it's loading.
	void __stdcall CheckForStuckMenus(uintptr_t menuLoader) {
		menuLoadFrames++;
		for (auto& [state, menu] : stuckMenus)
			menu.seen = false;

		// +0x144: menus still waiting on their object and movie.
		const uint32_t begin = ReadU32(menuLoader + 0x144), end = ReadU32(menuLoader + 0x148);
		if (begin && end >= begin && (end - begin) / 4 <= 256) {
			const ULONGLONG now = GetTickCount64();
			for (uint32_t slot = begin; slot < end; slot += 4) {
				const uint32_t handle = ReadU32(slot);
				const uint32_t record = ReadU32(ReadU32(menuLoader + 0x10 + ((handle >> 12) & 0xff) * 0x0c) + (handle & 0xfff) * 4);
				const uint32_t state = ReadU32(record + 0x0c);
				// Load state: +0x10 object ready, +0x11 movie made, +0x18 owner id.
				if (!state || !ReadU8(state + 0x10) || ReadU8(state + 0x11))
					continue;

				StuckMenu& menu = stuckMenus[state];
				menu.seen = true;
				if (!menu.firstStuck) {
					menu.firstStuck = menu.since = now;
					menu.sinceFrame = menuLoadFrames;
					menu.name = EngineStrings::SafeRead(ReadU32(record + 0x08) + 0x10, 128);
				}
				if (menu.gaveUp || now - menu.since < softLockRetryDelayMs || menuLoadFrames - menu.sinceFrame < softLockRetryDelayFrames)
					continue;

				if (now - menu.firstStuck > softLockGiveUpMs) {
					menu.gaveUp = true;
					LOG_ERROR("(QOL) Menu '" << menu.name << "' still hasn't got its movie after " << menu.retries << " requests, giving up" << std::endl);
					continue;
				}

				// Restart the wait, so each retry gets the same chance to be answered.
				menu.since = now;
				menu.sinceFrame = menuLoadFrames;
				menu.retries++;
				const bool logThisOne = menu.retries == 1 || menu.retries % softLockLogEvery == 0;
				const uint64_t ownerId = (static_cast<uint64_t>(ReadU32(state + 0x1c)) << 32) | ReadU32(state + 0x18);
				const auto movie = menuMovies.find(ownerId);
				if (movie == menuMovies.end() || !IsLiveMenuMovie(movie->second, ownerId) || ReadU32(movie->second + 0x58)) {
					if (logThisOne)
						LOG_WARNING("(QOL) Menu '" << menu.name << "' is stuck loading, but its movie can't be found to retry" << std::endl);
					continue;
				}

				if (logThisOne)
					LOG_WARNING("(QOL) Menu '" << menu.name << "' never got its movie, asking for it again (request " << menu.retries << ", " << (now - menu.firstStuck) << " ms)" << std::endl);
				// Same request id the movie is already listening for (+0x40), so the game's own answer handling takes it from here.
				SendMenuMovieRequest(Offsets::func_menuMovieRequest.GetValue(), movie->second, ReadU32(movie->second + 0x40), ReadU32(movie->second + 0x44));
			}
		}

		for (auto it = stuckMenus.begin(); it != stuckMenus.end();) {
			if (it->second.seen) {
				++it;
				continue;
			}
			if (it->second.retries)
				LOG_INFO("(QOL) Menu '" << it->second.name << "' got its movie after " << it->second.retries << " requests (" << (GetTickCount64() - it->second.firstStuck) << " ms)" << std::endl);
			it = stuckMenus.erase(it);
		}
	}

	void __declspec(naked) menuMovieSetupHook() {
		__asm {
			pushfd
			pushad
			push ecx // The menu movie object
			call RememberMenuMovie
			popad
			popfd
			push ebp
			mov ebp, esp
			and esp, 0xFFFFFFF8 // Original six-byte prologue
			push offset Offsets::ptr_menuMovieSetupJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	void __declspec(naked) menuLoadUpdateHook() {
		__asm {
			pushfd
			pushad
			push dword ptr [esp + 40] // The menu loader (first argument, above 8 registers, the flags and the return address)
			call CheckForStuckMenus
			popad
			popfd
			push ebp
			mov ebp, esp
			and esp, 0xFFFFFFF8 // Original six-byte prologue
			push offset Offsets::ptr_menuLoadUpdateJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	// The renderer's display flags.
	constexpr uint32_t displayFlagNonExclusive = 0x80;
	constexpr uint32_t displayFlagExclusive = 0x04;

	constexpr LONG_PTR windowFrameStyles = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
	constexpr LONG_PTR windowFrameExStyles = WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE;

	// The mode is read every frame. While it stays the same, the window is re-checked this often,
	// because Launch On External Monitor or the user may move or resize it.
	constexpr ULONGLONG displayRecheckIntervalMs = 250;

	enum class DisplayMode { Unknown, Windowed, NonExclusive, Exclusive };

	// Render thread only.
	DisplayMode lastDisplayMode = DisplayMode::Unknown;
	ULONGLONG nextDisplayCheck = 0;

	// Set once the frame is stripped. The saved values are what windowed mode gets back.
	bool borderlessApplied = false;
	LONG_PTR savedWindowStyle = 0;
	LONG_PTR savedWindowExStyle = 0;
	RECT savedWindowRect{};

	DisplayMode ReadDisplayMode() {
		uintptr_t renderer = 0;
		uint32_t flags = 0;
		if (!MemUtil::TryRead(Offsets::ptr_renderer.GetValue(), renderer) || !renderer)
			return DisplayMode::Unknown;
		if (!MemUtil::TryRead(renderer + Offsets::rendererDisplayFlagsOffset, flags))
			return DisplayMode::Unknown;

		if (flags & displayFlagNonExclusive)
			return DisplayMode::NonExclusive;
		if (flags & displayFlagExclusive)
			return DisplayMode::Exclusive;
		return DisplayMode::Windowed;
	}

	// physical stays zero when the mode query was not needed or failed.
	BorderlessWindow::Size BorderlessSize(const MONITORINFOEXW& monitor, const RECT& window, const RECT& client,
		BorderlessWindow::Size& physical) {
		const RECT& screen = monitor.rcMonitor;
		const BorderlessWindow::Size logical{ screen.right - screen.left, screen.bottom - screen.top };
		const BorderlessWindow::Size outer{ window.right - window.left, window.bottom - window.top };
		if (outer.width <= logical.width && outer.height <= logical.height)
			return logical;

		// EnumDisplaySettings returns physical pixels even for a DPI-unaware caller.
		DEVMODEW mode{};
		mode.dmSize = sizeof(mode);
		if (!EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode))
			return logical;

		physical = { static_cast<LONG>(mode.dmPelsWidth), static_cast<LONG>(mode.dmPelsHeight) };
		return BorderlessWindow::TargetSize(logical, { client.right, client.bottom }, outer, physical);
	}

	void MakeWindowBorderless(HWND hWnd) {
		const LONG_PTR style = GetWindowLongPtr(hWnd, GWL_STYLE);
		const LONG_PTR exStyle = GetWindowLongPtr(hWnd, GWL_EXSTYLE);
		RECT windowRect{};
		RECT client{};
		MONITORINFOEXW monitor{};
		monitor.cbSize = sizeof(monitor);
		const bool measured = GetWindowRect(hWnd, &windowRect)
			&& GetClientRect(hWnd, &client)
			&& GetMonitorInfoW(MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &monitor);
		if (!measured)
			return;

		const bool framed = (style & windowFrameStyles) || (exStyle & windowFrameExStyles);
		const RECT& screen = monitor.rcMonitor;
		BorderlessWindow::Size physical{};
		const auto size = BorderlessSize(monitor, windowRect, client, physical);
		const RECT target{ screen.left, screen.top, screen.left + size.width, screen.top + size.height };
		const bool fillsMonitor = EqualRect(&windowRect, &target);
#ifdef _DEBUG
		// One line per change of outer rect, not per 250 ms recheck.
		static RECT lastLogged{};
		if (!EqualRect(&lastLogged, &windowRect)) {
			lastLogged = windowRect;
			Framework::RenderLog().Write("QOL",
				"Borderless framed=%d monitor=(%ld,%ld,%ld,%ld) outer=%ldx%ld client=%ldx%ld physical=%ldx%ld target=%ldx%ld",
				framed ? 1 : 0, screen.left, screen.top, screen.right, screen.bottom,
				windowRect.right - windowRect.left, windowRect.bottom - windowRect.top, client.right, client.bottom,
				physical.width, physical.height, size.width, size.height);
		}
#endif
		if (!framed && fillsMonitor)
			return;

		if (!borderlessApplied) {
			savedWindowStyle = style;
			savedWindowExStyle = exStyle;
			savedWindowRect = windowRect;
			borderlessApplied = true;
		}

		if (framed) {
			SetWindowLongPtr(hWnd, GWL_STYLE, (style & ~windowFrameStyles) | WS_POPUP);
			SetWindowLongPtr(hWnd, GWL_EXSTYLE, exStyle & ~windowFrameExStyles);
		}

		SetWindowPos(hWnd, nullptr, screen.left, screen.top, size.width, size.height,
			SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	void RestoreWindowFrame(HWND hWnd) {
		SetWindowLongPtr(hWnd, GWL_STYLE, savedWindowStyle);
		SetWindowLongPtr(hWnd, GWL_EXSTYLE, savedWindowExStyle);

		const RECT& saved = savedWindowRect;
		SetWindowPos(hWnd, nullptr, saved.left, saved.top, saved.right - saved.left, saved.bottom - saved.top,
			SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
		borderlessApplied = false;
	}

	// Rocksmith.ini's MonoToStereoChannel as the game loaded it. Set once before the conversions are
	// replaced, then read on the audio thread on every call, since the game may load the ini later.
	uintptr_t monoToStereoChannelAddress = 0;

	// 1 takes the right channel; anything else keeps the game's left channel.
	bool UseRightInputChannel() {
		return monoToStereoChannelAddress
			&& *reinterpret_cast<volatile const uint32_t*>(monoToStereoChannelAddress) == 1;
	}

	// Keeps one channel of interleaved stereo frames. Samples are copied as raw bits, so floats go through uint32_t.
	template <typename T>
	void __cdecl StereoToMono(void* to, void* from, UINT32 frames) {
		T* out = static_cast<T*>(to);
		const T* in = static_cast<const T*>(from) + (UseRightInputChannel() ? 1 : 0);
		for (UINT32 frame = 0; frame < frames; ++frame, in += 2)
			out[frame] = *in;
	}

	// Each conversion starts with push ebp; mov ebp, esp; mov eax, [ebp+8], and is replaced whole.
	SiteDescriptor<6> StereoToMonoSite(const char* name, std::uintptr_t address, std::uintptr_t replacementFunction) {
		std::array<std::uint8_t, 6> jump{};
		if (!BuildRelativeJump(address, replacementFunction, jump))
			address = 0;
		const auto prologue = ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08));
		return MakeSite(name, address, VersionedPattern<6>{ prologue, prologue }, jump);
	}

	static_assert(DesktopModeRestore::kTransientStyleBits == (WS_MINIMIZE | WS_VISIBLE | WS_MAXIMIZE));

	// The game mode put aside on Alt+Tab, for the monitor the game was on. Window thread only.
	struct StoredGameMode {
		bool valid = false;
		WCHAR device[CCHDEVICENAME]{};
		DesktopModeRestore::Mode game;
		DesktopModeRestore::Mode desktop;
		DesktopModeRestore::Window window;
	};
	StoredGameMode storedGameMode;
	bool changingDisplayMode = false;

	bool DesktopModeRestoreApplies() {
		static const bool applies = DesktopModeRestore::Applies(MemUtil::IsRunningOnWine(), DxvkFrameBudget::GameUsesDxvk());
		return applies;
	}

	bool ReadMode(const WCHAR* device, DWORD which, DesktopModeRestore::Mode& mode) {
		DEVMODEW devMode{};
		devMode.dmSize = sizeof(devMode);
		if (!EnumDisplaySettingsExW(device, which, &devMode, 0))
			return false;
		mode = { devMode.dmPelsWidth, devMode.dmPelsHeight, devMode.dmBitsPerPel, devMode.dmDisplayFrequency };
		return true;
	}

	DesktopModeRestore::Window ReadWindow(HWND hWnd) {
		return { static_cast<unsigned long>(GetWindowLongW(hWnd, GWL_STYLE)),
			(GetWindowLongW(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 };
	}

	LONG ApplyGameMode(const WCHAR* device, DesktopModeRestore::Mode mode, bool withFrequency) {
		DEVMODEW devMode{};
		devMode.dmSize = sizeof(devMode);
		devMode.dmPelsWidth = mode.width;
		devMode.dmPelsHeight = mode.height;
		devMode.dmBitsPerPel = mode.bitsPerPixel;
		devMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
		if (withFrequency) {
			devMode.dmDisplayFrequency = mode.frequency;
			devMode.dmFields |= DM_DISPLAYFREQUENCY;
		}
		return ChangeDisplaySettingsExW(device, &devMode, nullptr, CDS_FULLSCREEN, nullptr);
	}

	std::string DeviceName(const WCHAR* device) {
		std::string name;
		for (; *device; ++device)
			name += static_cast<char>(*device);
		return name;
	}

	// One Debug line per successful switch; the mode is what the display reports afterwards, if it could be read.
	void LogModeSwitch(const char* direction, const WCHAR* device, const DesktopModeRestore::Mode* reported,
		bool frequencyFallback) {
		std::ostringstream line;
		line << "(QOL) " << direction << " on " << DeviceName(device) << ": ";
		if (reported)
			line << reported->width << "x" << reported->height << " @ " << reported->frequency << " Hz";
		else
			line << "mode readback unavailable";
		if (frequencyFallback)
			line << " (refresh rate fallback)";
		LOG_DEBUG(line.str() << std::endl);
	}

	// Single shot: the stored mode is dropped before anything else, so a repeated activation does nothing.
	void ReapplyGameMode(HWND hWnd) {
		const StoredGameMode stored = storedGameMode;
		storedGameMode = {};
		DesktopModeRestore::Mode current;
		if (!ReadMode(stored.device, ENUM_CURRENT_SETTINGS, current)
			|| !DesktopModeRestore::ShouldReapply(stored.game, stored.desktop, stored.window, current, ReadWindow(hWnd))) {
			LOG_INFO("(QOL) Display mode or game window changed while away; game mode not re-applied" << std::endl);
			return;
		}
		LONG result = ApplyGameMode(stored.device, stored.game, true);
		bool frequencyFallback = false;
		if (result != DISP_CHANGE_SUCCESSFUL) {
			frequencyFallback = true;
			result = ApplyGameMode(stored.device, stored.game, false);
		}
		if (result != DISP_CHANGE_SUCCESSFUL) {
			LOG_WARNING("(QOL) Could not re-apply " << stored.game.width << "x" << stored.game.height
				<< " on return (" << result << ")" << std::endl);
			return;
		}
		DesktopModeRestore::Mode applied;
		const bool readable = ReadMode(stored.device, ENUM_CURRENT_SETTINGS, applied);
		LogModeSwitch("Re-applied game mode", stored.device, readable ? &applied : nullptr, frequencyFallback);
	}

	// Called after the deactivation was forwarded, with what was read before it.
	void RestoreDesktopMode(HWND hWnd, const WCHAR* device, DesktopModeRestore::Mode game,
		DesktopModeRestore::Mode desktop, bool topmostBefore) {
		if (!DesktopModeRestore::ShouldRestore(game, desktop, topmostBefore, IsIconic(hWnd) != FALSE))
			return;
		const LONG result = ChangeDisplaySettingsExW(device, nullptr, nullptr, 0, nullptr);
		if (result != DISP_CHANGE_SUCCESSFUL) {
			LOG_WARNING("(QOL) Could not restore the desktop mode after Alt+Tab (" << result << ")" << std::endl);
			return;
		}
		// Compare the return against the mode Windows actually set, not the registry entry.
		DesktopModeRestore::Mode restored;
		const bool readable = ReadMode(device, ENUM_CURRENT_SETTINGS, restored);
		if (!readable)
			restored = desktop;
		LogModeSwitch("Restored desktop mode", device, readable ? &restored : nullptr, false);
		storedGameMode.valid = true;
		wcscpy_s(storedGameMode.device, device);
		storedGameMode.game = game;
		storedGameMode.desktop = restored;
		storedGameMode.window = ReadWindow(hWnd);
	}
}

namespace QualityOfLife {
	/// <summary>
	/// RS spawns two processes, one of which complains about Steam not being active. 
	/// We find that one and close it.
	/// </summary>
	HANDLE GetMessageBoxProcess()
	{
		HWND hWnd = FindWindowW(L"#32770", L"Error."); // Dialog box class
		if (!hWnd) {
			return nullptr; 
		}

		DWORD dwProcessId = 0;
		GetWindowThreadProcessId(hWnd, &dwProcessId);
		if (dwProcessId == 0) {
			return nullptr;
		}
		
		return OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_TERMINATE, FALSE, dwProcessId);
	}

	/// <summary>
	/// Stops the game from starting two instances
	/// </summary>
	void StopTwoRSInstances() {
		HANDLE handle = GetMessageBoxProcess();

		if (!handle) {
			return;
		}

		std::vector<wchar_t> processNameBuffer(MAX_PATH);
		HMODULE hMod;

		if (DWORD cNeeded; EnumProcessModulesEx(handle, &hMod, sizeof(hMod), &cNeeded, LIST_MODULES_32BIT | LIST_MODULES_64BIT))
		{
			if (GetModuleBaseNameW(handle, hMod, processNameBuffer.data(), processNameBuffer.size()))
			{
				std::wstring processName(processNameBuffer.data());

				if (processName == L"Rocksmith2014.exe") {
					std::string narrowName;
					narrowName.resize(processName.size());
					std::transform(processName.begin(), processName.end(), narrowName.begin(),
						[](wchar_t ch) { return static_cast<char>(ch); });
					LOG_INFO("Found parasitic process '" << narrowName << "'. Terminating." << std::endl);

					if (!TerminateProcess(handle, 0)) {
						LOG_ERROR("Failed to terminate process. Error: " << GetLastError() << std::endl);
					}
				}
				else {
					std::string narrowName;
					narrowName.resize(processName.size());
					std::transform(processName.begin(), processName.end(), narrowName.begin(),
						[](wchar_t ch) { return static_cast<char>(ch); });
					LOG_INFO("Found dialog box, but process '" << narrowName << "' is not the target. Not terminating." << std::endl);
				}
			}
		}

		CloseHandle(handle);
	}

	/// <summary>
	/// Rocksmith ignores any note below MIDI 24 (C1, 32.7 Hz), so a bass low E tuned more than 4 semitones down at A440
	/// can never be detected. This lowers that floor to 18, about as low as the game can pick up a pitch at 48 kHz (~23.4 Hz).
	/// The game reads the floor when note detection starts, so this has to be patched early.
	/// </summary>
	void LowerNoteDetectionFloor() {
		const std::uintptr_t immediate = Offsets::ptr_noteDetectionFloor.GetValue();
		const auto site = MakeSite("note-detection floor", immediate ? immediate - 6 : 0, VersionedPattern<10>{
			ExactPattern(MakeBytes(0xC7, 0x83, 0xF4, 0x11, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00)),
			ExactPattern(MakeBytes(0xC7, 0x83, 0xF4, 0x11, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00))
		}, MakeBytes(0xC7, 0x83, 0xF4, 0x11, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00));
		InstallSites("Note-detection floor", CaptureSites(ReadSite, site));
	}

	/// <summary>
	/// With Fast Load the title screen can get stuck on the loading screen forever: it asks for its Flash movie while the game is
	/// still indexing its files, gets no answer, and never asks again. While a menu is ready except for its movie, ask for the movie
	/// again every 250 ms (and 3 frames), for up to 30 seconds. Does nothing while menus load normally. Installs on both the
	/// September 2022 and Learn & Play builds; each site is byte-checked and the pair fails closed.
	/// </summary>
	void RetryFastLoadUponSoftLock() {
		const uintptr_t menuLoadUpdate = Offsets::ptr_menuLoadUpdate.GetValue();
		const uintptr_t menuMovieSetup = Offsets::ptr_menuMovieSetup.GetValue();
		if (!menuLoadUpdate || !menuMovieSetup || !Offsets::func_menuMovieRequest.GetValue()) {
			LOG_INFO("(QOL) Fast Load soft lock retry not supported on this game version" << std::endl);
			return;
		}

		std::array<std::uint8_t, 6> movieJump{};
		std::array<std::uint8_t, 6> loadJump{};
		if (!BuildRelativeJump(menuMovieSetup, reinterpret_cast<std::uintptr_t>(&menuMovieSetupHook), movieJump)
			|| !BuildRelativeJump(menuLoadUpdate, reinterpret_cast<std::uintptr_t>(&menuLoadUpdateHook), loadJump)) {
			SitePatch::LogUnavailable("QOL", "Fast Load soft-lock retry", "menu hooks");
			return;
		}
		const auto movieSite = MakeSite("menu movie setup", menuMovieSetup, VersionedPattern<6>{
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8)),
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8))
		}, movieJump);
		const auto loadSite = MakeSite("menu load update", menuLoadUpdate, VersionedPattern<6>{
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8)),
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8))
		}, loadJump);
		InstallSites("Fast Load soft-lock retry", CaptureSites(ReadSite, movieSite, loadSite));
	}

	/// <summary>
	/// Makes the game's Non-Exclusive Fullscreen (Fullscreen=1 in Rocksmith.ini) fill the screen. The game
	/// renders a desktop-sized back buffer but keeps the window's frame and windowed size, so it looks like
	/// windowed mode. While the mode is active the frame is stripped and the window covers its monitor;
	/// windowed mode gets both back. Runs on the render thread, which owns the window.
	/// </summary>
	void FixNonExclusiveFullscreen() {
		const DisplayMode mode = ReadDisplayMode();
		const ULONGLONG now = GetTickCount64();
		if (mode == lastDisplayMode && now < nextDisplayCheck)
			return;

		lastDisplayMode = mode;
		nextDisplayCheck = now + displayRecheckIntervalMs;
		HWND hWnd = D3DHooks::GetGameWindow();
		if (!hWnd || IsIconic(hWnd))
			return;

		// Exclusive fullscreen owns the screen, so the window is left alone until it is windowed again.
		if (mode == DisplayMode::NonExclusive)
			MakeWindowBorderless(hWnd);
		else if (mode == DisplayMode::Windowed && borderlessApplied)
			RestoreWindowFrame(hWnd);
	}

	/// <summary>
	/// True while the renderer is in exclusive fullscreen (Fullscreen=2 in Rocksmith.ini). Safe from any thread.
	/// </summary>
	bool IsExclusiveFullscreen() {
		return ReadDisplayMode() == DisplayMode::Exclusive;
	}

	// The window class paints the system window colour (white) whenever the window is shown or resized
	// before the game draws, e.g. while the display mode is re-applied after Alt+Tab. Stock D3D9 shows black.
	void SetGameWindowBackgroundBlack(HWND hWnd) {
		const auto previous = SetClassLongPtrW(hWnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
		LOG_DEBUG("(QOL) Game window background set to black (was brush " << static_cast<std::uintptr_t>(previous) << ")" << std::endl);
	}

	// Forwards WM_ACTIVATEAPP to the game's window proc. With DXVK in exclusive fullscreen, restores the
	// desktop mode once Alt+Tab has minimized the window and sets the game mode again on return.
	LRESULT ForwardActivateApp(HWND hWnd, WPARAM active, LPARAM lParam) {
		if (changingDisplayMode || !DesktopModeRestoreApplies())
			return CallWindowProc(D3DHooks::oWndProc, hWnd, WM_ACTIVATEAPP, active, lParam);

		changingDisplayMode = true;
		LRESULT result = 0;
		if (active) {
			if (storedGameMode.valid) {
				ReapplyGameMode(hWnd);
			}
			result = CallWindowProc(D3DHooks::oWndProc, hWnd, WM_ACTIVATEAPP, active, lParam);
		}
		else if (storedGameMode.valid) {
			result = CallWindowProc(D3DHooks::oWndProc, hWnd, WM_ACTIVATEAPP, active, lParam);
		}
		else {
			// Read before forwarding: once minimized the window no longer sits on its monitor.
			MONITORINFOEXW monitor{};
			monitor.cbSize = sizeof(monitor);
			DesktopModeRestore::Mode game;
			DesktopModeRestore::Mode desktop;
			const bool known = GetMonitorInfoW(MonitorFromWindow(hWnd, MONITOR_DEFAULTTOPRIMARY), &monitor)
				&& ReadMode(monitor.szDevice, ENUM_CURRENT_SETTINGS, game)
				&& ReadMode(monitor.szDevice, ENUM_REGISTRY_SETTINGS, desktop);
			const bool topmostBefore = ReadWindow(hWnd).topmost;
			result = CallWindowProc(D3DHooks::oWndProc, hWnd, WM_ACTIVATEAPP, active, lParam);
			if (known)
				RestoreDesktopMode(hWnd, monitor.szDevice, game, desktop, topmostBefore);
		}
		changingDisplayMode = false;
		return result;
	}

	/// <summary>
	/// Rocksmith.ini's MonoToStereoChannel only works on Mac. On Windows the game opens a stereo guitar input
	/// as mono and always keeps the left channel, so a guitar in an interface's second input is silent. The
	/// four stereo-to-mono conversions are replaced with ones that keep the channel the setting asks for:
	/// 1 is right, anything else left. Has to be in before the guitar input starts.
	/// </summary>
	void SupportMonoToStereoChannel() {
		const std::uintptr_t iniSettings = Offsets::ptr_iniSettings.GetValue();
		if (!iniSettings) {
			SitePatch::LogUnavailable("QOL", "MonoToStereoChannel", "Rocksmith.ini settings");
			return;
		}
		monoToStereoChannelAddress = iniSettings + Offsets::iniSettingsMonoToStereoChannelOffset;

		const auto bits8 = StereoToMonoSite("8-bit stereo to mono", Offsets::func_stereoToMono8.GetValue(),
			reinterpret_cast<std::uintptr_t>(&StereoToMono<uint8_t>));
		const auto bits16 = StereoToMonoSite("16-bit stereo to mono", Offsets::func_stereoToMono16.GetValue(),
			reinterpret_cast<std::uintptr_t>(&StereoToMono<uint16_t>));
		const auto bits32 = StereoToMonoSite("32-bit stereo to mono", Offsets::func_stereoToMono32.GetValue(),
			reinterpret_cast<std::uintptr_t>(&StereoToMono<uint32_t>));
		const auto floats = StereoToMonoSite("float stereo to mono", Offsets::func_stereoToMonoFloat.GetValue(),
			reinterpret_cast<std::uintptr_t>(&StereoToMono<uint32_t>));
		InstallSites("MonoToStereoChannel", CaptureSites(ReadSite, bits8, bits16, bits32, floats));
	}
}
