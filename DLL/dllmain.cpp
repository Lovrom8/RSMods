#include "stdafx.h"
#include "Proxy.hpp"
#include "DirectInputCapture.hpp"
#include "DirectInputComposite.hpp"
#include "ModManager.hpp"
#include "SettingsMenu.hpp"
#include "Framework/Framework.hpp"
#include "Mods/TwitchMod.hpp"
#include "Mods/LazyVfs.hpp"
#include "Mods/UltrafastLoadMod.hpp"
#include "Mods/DxvkFrameBudget.hpp"
#include "Mods/BootLoft.hpp"
#include "Mods/TitleFade.hpp"
#include "Mods/UplayLoginMod.hpp"
#include "Mods/ProfileAutoLoadMod.hpp"
#include "Mods/BootIntro.hpp"
#include "Mods/MissingFileLog.hpp"
#include "Mods/NativeBegin.hpp"
#include "Mods/NoteJudgedHook.hpp"
#include "Mods/CalibrationMod.hpp"
#include "Version.h"
#include "GitVersion.h"
#include "FrameProfiler.hpp"
#include "GameFolderPath.hpp"
#include "GameObjectChanges.hpp"
#include "GamePlayback.hpp"
#include "GameScreenFades.hpp"
#include "GameSoundDevices.hpp"
#include "PluginLoader.hpp"
#include "PluginHookWriter.hpp"
#include "PluginPatchWriter.hpp"
#include "ReferenceBuilderHook.hpp"
#include "SongSession.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/GameModes.hpp"
#include "Framework/SongFollower.hpp"
#include "GameReads/ChartReads.hpp"
#include "GameReads/HeardChordReads.hpp"
#include "GameReads/HeardNoteReads.hpp"
#include "SettingEdits.hpp"
#include "Lib/ImGUI/imgui_internal.h"

namespace Setting = Settings::Setting;

#if defined(_DEBUG) || defined(_WWISE_LOGS)
bool debug = true;
#else
bool debug = false;
#endif

#ifdef _WWISE_LOGS
bool wwiseLogging = true;
#else
bool wwiseLogging = false;
#endif

#ifndef _RSMODS_VERSION
#define _RSMODS_VERSION "RSMODS Version: " RSMODS_BUILD_VERSION_STRING ". DEBUG: " << std::boolalpha << debug << ". Wwise Logs: " << std::boolalpha << wwiseLogging << "."
#endif

// Mods get this long to finish OnShutdown, e.g. a recorder finalising its file, before the game's close goes on.
constexpr DWORD kModShutdownWaitMs = 10000;

// Set while MainThread runs its loop, so a close outside it isn't held for nothing.
static std::atomic_bool g_modsRunning = false;

// Signalled once Registry().Shutdown() has returned.
static HANDLE ModsShutDownEvent() {
	static const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	return event;
}

// The game exits soon after its window closes, which ends MainThread wherever it is. Holding the close until the
// mods have shut down lets each one finish OnShutdown; a hung mod holds it for at most the limit.
static void WaitForModShutdown() {
	const HANDLE done = ModsShutDownEvent();
	if (!g_modsRunning || !done)
		return;

	if (WaitForSingleObject(done, kModShutdownWaitMs) == WAIT_TIMEOUT)
		LOG_WARNING("[Framework] Mods were still shutting down after " << kModShutdownWaitMs / 1000 << " s; the game closes anyway" << std::endl);
}

const bool ensureForcedTopMode = false;

/// <summary>
/// Handle Keypress Inputs. Used to toggle mods on / off. WARNING: RUNS (almost) EVERY FRAME
/// </summary>
/// <param name="hWnd"> - ID of Rocksmith</param>
/// <param name="msg"> - Reason Function was called. KEYUP = Keypress | COPYDATA = Settings Update | CLOSE = Game Closing.</param>
/// <param name="keyPressed"> - Virtual Key of the key pressed. Reference here: https://docs.microsoft.com/en-us/windows/win32/inputdev/virtual-key-codes </param>
/// <param name="lParam"> - Data Sent</param>
/// <returns>Verification that message was sent.</returns>
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM keyPressed, LPARAM lParam) {
	const bool menuInput = Menu::InputWanted();
	const bool instrumentInput = Menu::ImGuiInit && CalibrationMod::InstrumentPanelWantsInput();
	if (instrumentInput)
		Framework::Input().SetMouseCaptured(true);
	const bool wantTextInput = Menu::ImGuiInit && ImGui::GetIO().WantTextInput;
	const bool calibrationVisible = CalibrationMod::OverlayVisible()
		|| CalibrationMod::InstrumentPanelVisible();
	if (menuInput && Menu::HandleMessage(hWnd, msg, keyPressed, lParam))
		return true;

	if (!menuInput) {
		bool sendToImGui = false;
		switch (msg) {
			case WM_CHAR:
			case WM_KEYDOWN:
			case WM_SYSKEYDOWN:
				sendToImGui = wantTextInput;
				break;
			case WM_MOUSEMOVE:
			case WM_MOUSEWHEEL:
			case WM_MOUSEHWHEEL:
			case WM_MOUSELEAVE:
			case WM_LBUTTONDOWN:
			case WM_LBUTTONDBLCLK:
			case WM_RBUTTONDOWN:
			case WM_RBUTTONDBLCLK:
			case WM_MBUTTONDOWN:
			case WM_MBUTTONDBLCLK:
			case WM_XBUTTONDOWN:
			case WM_XBUTTONDBLCLK:
				sendToImGui = calibrationVisible;
				break;
			case WM_LBUTTONUP:
			case WM_RBUTTONUP:
			case WM_MBUTTONUP:
			case WM_XBUTTONUP:
			case WM_KEYUP:
			case WM_SYSKEYUP:
			case WM_SETFOCUS:
			case WM_KILLFOCUS:
				sendToImGui = true;
				break;
		}
		if (sendToImGui && Menu::HandleMessage(hWnd, msg, keyPressed, lParam))
			return true;
	}

	// ImGui's handler reads mouse messages but returns 0 for them, so while it wants the mouse the game mustn't get them.
	if (Framework::Input().IsMouseCaptured() && msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
		return true;

	// Typing into a text field or nudging a slider mustn't also fire mod hotkeys. Not io.WantCaptureKeyboard:
	// with keyboard nav on it's true whenever the menu has focus, which would eat the key that closes it.
	if (Menu::ImGuiInit && ((menuInput && ImGui::IsAnyItemActive())
		|| wantTextInput)) {
		switch (msg) {
			case WM_KEYDOWN:
			case WM_KEYUP:
			case WM_SYSKEYDOWN:
			case WM_SYSKEYUP:
			case WM_CHAR:
				return true;
		}
	}

	// D3D9 minimizes an exclusive fullscreen window and restores the desktop mode when it sees the real
	// deactivation, so in that mode focus messages pass through unchanged.
	const bool hideFocusLoss = Settings::IsOn(Setting::PreventMidSongPause) && D3DHooks::cachedIsInSong
		&& !QualityOfLife::IsExclusiveFullscreen();

	// DXVK leaves the desktop at the game's resolution after minimizing; this restores it.
	if (msg == WM_ACTIVATEAPP && !hideFocusLoss)
		return QualityOfLife::ForwardActivateApp(hWnd, keyPressed, lParam);

	if (hideFocusLoss) {
		switch (msg) {
			case WM_NCACTIVATE:
			case WM_ACTIVATEAPP:
			case WM_ACTIVATE:
				return CallWindowProc(D3DHooks::oWndProc, hWnd, msg, TRUE, lParam);
			case WM_KILLFOCUS:
				return false;
		}
	}

	switch (msg) {
		case WM_SYSCOMMAND:
			// Makes ALT + ENTER cause F11 to be pressed.
			// This is mainly so a user can use a common shortcut, that works in most games now-a-days.
			if (keyPressed == SC_KEYMENU && lParam == VK_RETURN) {
				WndProc(hWnd, WM_KEYUP, VK_F11, 0);
				return true;
			}

			// Prevent a weird bug when trying to play Guitarcade or Score Attack with a key combination.
			if (keyPressed == SC_MOVE + 0x2 && GameState::Menus::IsInOnlineModes()) {
				return true;
			}

			break;
		case WM_KEYUP:
			Keybindings::HandleKeyUp(keyPressed, lParam);
			break;
		case WM_KEYDOWN:
			Keybindings::HandleKeyDown(keyPressed, lParam);
			break;
		case WM_CLOSE:
			GameState::GameClosing = true;
			Framework::Inbox().Wake();
			WaitForModShutdown();
			break;
		case WM_COPYDATA:
			Keybindings::UpdateSettingsOnGUIChange(lParam);
			break;

		default:
			Menu::UpdateMousePosition(hWnd);
			break;
	}

	return CallWindowProc(D3DHooks::oWndProc, hWnd, msg, keyPressed, lParam);
}

void UpdateGameWindowStacking() {
	if (Settings::IsOn(Setting::PreventMidSongPause)) {
		bool actuallyInSong = GameState::IsInSong();

		if (ensureForcedTopMode) {
			static bool lastState = false;
			if (actuallyInSong != lastState) {
				HWND position = actuallyInSong ? HWND_TOPMOST : HWND_NOTOPMOST;

				SetWindowPos(D3DHooks::GetGameWindow(), position, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

				lastState = actuallyInSong;
			}
		}
	
		D3DHooks::cachedIsInSong = actuallyInSong;
	}
}

static bool AnyKeyDown() {
	for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key) {
		if (ImGui::IsKeyDown(static_cast<ImGuiKey>(key)))
			return true;
	}

	return false;
}

/// <summary>
/// Keeps from the game the mouse and keyboard input that the ImGui frame just drawn wants.
/// </summary>
static void CaptureInputForImGui() {
	const ImGuiIO& io = ImGui::GetIO();
	const bool instrumentPanel = CalibrationMod::InstrumentPanelVisible();

	const bool mouseShared = Menu::InputWanted() || CalibrationMod::OverlayVisible() || instrumentPanel;
	Framework::Input().SetMouseCaptured((mouseShared && io.WantCaptureMouse) || CalibrationMod::InstrumentPanelWantsInput());

	const bool typing = (instrumentPanel || Framework::Input().OverlayWantsInput()) && io.WantTextInput;
	Framework::Input().UpdateKeyboardCapture(typing, AnyKeyDown());
}

// The device our overlay is being drawn to, for the plugins' ImGui callbacks; null the rest of the time.
static std::atomic<IDirect3DDevice9*> overlayDevice{ nullptr };

/// <summary>
/// Hook on game boot. Initialize all our own UI elements (text on screen, and ImGUI).
/// </summary>
/// <param name="pDevice"> - Device Pointer</param>
/// <returns>HRESULT of the official EndScene</returns>
HRESULT APIENTRY D3DHooks::Hook_EndScene(IDirect3DDevice9* pDevice) {
	HRESULT originalReturn = oEndScene(pDevice);
	if (Menu::IsOverlayCall()) {
		return originalReturn;
	}

	FrameProfiler::OnFrame();

	// Dispatch profile selection on the game thread.
	ProfileAutoLoadMod::OnFrame();
	BootIntro::OnFrame();
	MissingFileLog::NoteGameThread();
	GameObjectChanges::OnFrame();
	GameScreenFades::OnFrame();

	// Don't draw our overlay onto a lost / not-yet-reset device (e.g. mid Alt+Tab out of exclusive fullscreen).
	if (FAILED(pDevice->TestCooperativeLevel())) {
		return originalReturn;
	}

	Framework::Draw().RunFrame(pDevice); // Before the ImGui frame, so a mod's HUD layout change lands this frame.
	Menu::Init(pDevice, (LONG_PTR)WndProc);
	overlayDevice = pDevice;
	Menu::RenderImGuiMenu();
	overlayDevice = nullptr;
	CaptureInputForImGui();
	D3D::LoadTextures(pDevice);
	D3DHooks::CheckRecreateTextures(pDevice);
	Framework::Draw().RunPendingReleases();
	TwitchMod::RunPerFrameEffects(pDevice);
	UpdateGameWindowStacking();
	QualityOfLife::FixNonExclusiveFullscreen();
	// The mod HUD is drawn inside Menu::RenderImGuiMenu's ImGui frame (PrepareImGuiHud/DrawImGuiHud).

	return originalReturn;
}

/// <summary>
/// Reports a mod hook or command that has stopped returning. It can't unstick MainThread, only name the culprit in the log.
/// </summary>
/// <returns>NULL. Loops while game is open.</returns>
unsigned WINAPI StallMonitorThread() {
	while (!GameState::GameClosing) {
		Sleep(1000);

		const auto report = Framework::Stalls().Poll(std::chrono::steady_clock::now());
		if (!report) continue;

		if (report->kind == Framework::StallMonitor::ReportKind::Stuck) {
			LOG_ERROR("[Framework] " << report->owner << "::" << report->where << " has been running for "
				<< report->elapsedMs / 1000 << " s; MainThread is stuck - keybinds and every other mod are frozen until it returns" << std::endl);
		}
		else {
			LOG_WARNING("[Framework] " << report->owner << "::" << report->where << " returned after "
				<< report->elapsedMs << " ms; MainThread is running again" << std::endl);
		}
	}
	return 0;
}

static void* OverlayDevice() {
	return overlayDevice.load();
}

static void* CurrentImGuiContext() {
	return ImGui::GetCurrentContext();
}

static void ImGuiAllocators(void** allocFn, void** freeFn, void** user) {
	ImGuiMemAllocFunc allocate = nullptr;
	ImGuiMemFreeFunc release = nullptr;
	ImGui::GetAllocatorFunctions(&allocate, &release, user);

	*allocFn = reinterpret_cast<void*>(allocate);
	*freeFn = reinterpret_cast<void*>(release);
}

static Framework::PluginHost::PatchAccess PatchingForPlugins() {
	Framework::PluginHost::PatchAccess access;
	access.image = { GameVersion::Current(), GameVersion::ModuleBase(), GameVersion::Identity().sizeOfImage };
	access.read = &MemUtil::TryReadBytes;
	access.open = &PluginPatchWriter::Open;
	access.hook = &PluginHookWriter::Write;
	return access;
}

/// <summary>
/// Saves a plugin's setting the way the in-game settings window saves the player's change.
/// </summary>
static void SaveSettingForPlugin(const Framework::SettingDef& setting, std::string value) {
	const bool isInt = setting.type == Framework::SettingType::Int;
	SettingEdits::Apply({ setting.key, setting.ini.section, setting.ini.name, std::move(value), setting.label, isInt });
}

/// <summary>
/// What the game's note detection hears from a player, when a plugin asks.
/// </summary>
static std::optional<RSHeardNote> HeardForPlugins(std::uint32_t player) {
	static std::array<HeardNoteReads::Listener, HeardNoteReads::kPlayers> listeners;
	if (player >= listeners.size())
		return std::nullopt;

	const auto manager = Offsets::GameAddressOf(Offsets::ptr_guitarSpeak);
	const auto heard = listeners[player].Listen(MemUtil::LiveMemory(), manager, player);
	if (!heard)
		return std::nullopt;

	return RSHeardNote{ sizeof(RSHeardNote), heard->note, heard->pick, heard->pickedAgo };
}

/// <summary>
/// Whether the player just played a chord, when a plugin asks.
/// </summary>
static std::optional<bool> ChordPlayedForPlugins(std::uint32_t player, std::span<const std::int32_t> notes) {
	return HeardChordReads::WasPlayed(MemUtil::LiveMemory(), Offsets::GameAddressOf(Offsets::ptr_guitarSpeak), player, notes);
}

/// <summary>
/// Lets the plugins the player switched on register their mods, before InitializeMods reads the settings so theirs
/// load with every other mod's.
/// </summary>
static void LoadPlugins() {
	Framework::PluginHost::ProvideImGui({ IMGUI_VERSION_NUM, &CurrentImGuiContext, &ImGuiAllocators, &OverlayDevice,
		sizeof(ImGuiContext), sizeof(ImDrawVert), sizeof(ImDrawIdx) });
	Framework::PluginHost::ProvideSettings({ &SaveSettingForPlugin });
	Framework::PluginHost::ProvideDetection({ &ReferenceBuilderHook::Install, &HeardForPlugins, &ChordPlayedForPlugins });
	Framework::PluginHost::ProvideGameBuild(GameVersion::Current());
	Framework::PluginHost::ProvidePatching(PatchingForPlugins());
	Framework::PluginHost::ProvidePlayback({ &GamePlayback::Install, &GamePlayback::PauseSong, &GamePlayback::RestartSong,
		&GamePlayback::SongTime, &GamePlayback::SeekSong });
	Framework::PluginHost::ProvideNotes({ &NoteJudgedHook::Install });
	Framework::PluginHost::ProvideObjects({ &GameObjectChanges::Available });
	Framework::PluginHost::ProvideScreen({ &GameScreenFades::Available });
	Framework::PluginHost::ProvideDevices({ &GameSoundDevices::Install });
	PluginLoader::LoadEnabled(PathNextToGame(L"RSMods\\Plugins"), RSModsIniPath(), "RSMods " RSMODS_BUILD_VERSION_STRING);
}

// The chart's tuning: the pre-song tuner's targets, else the loaded arrangement's. Nullopt while it can't be read,
// which the tuner shows as strings far outside -24..24.
static std::optional<std::array<std::int8_t, 6>> ChartTuning(bool songTuner) {
	std::array<byte, 6> strings{};
	if (songTuner) {
		const Tuning tuner = SongTuning::GetTuningAtTuner(false);
		strings = { tuner.lowE, tuner.strA, tuner.strD, tuner.strG, tuner.strB, tuner.highE };
	}
	else if (const auto loaded = SongTuning::GetCurrentTuning())
		strings = *loaded;
	else
		return std::nullopt;

	std::array<std::int8_t, 6> tuning{};
	for (size_t string = 0; string < tuning.size(); ++string) {
		tuning[string] = static_cast<std::int8_t>(strings[string]);
		if (tuning[string] < -24 || tuning[string] > 24)
			return std::nullopt;
	}
	return tuning;
}

static RSPath PathForPlugins() {
	bool resolved = false;
	switch (SongTuning::GetPath(&resolved)) {
	case SongTuning::Path::Lead:
		return resolved ? RSPathLead : RSPathUnknown;
	case SongTuning::Path::Rhythm:
		return resolved ? RSPathRhythm : RSPathUnknown;
	case SongTuning::Path::Bass:
		return resolved ? RSPathBass : RSPathUnknown;
	default:
		return RSPathUnknown;
	}
}

static std::optional<Framework::PluginHost::SongReading> ReadSongForPlugins(Framework::GameModes::SongSource source) {
	const auto tuning = ChartTuning(source == Framework::GameModes::SongSource::Tuner);
	if (!tuning)
		return std::nullopt;

	// The game has none until note detection starts, which Disconnected mode never does.
	bool referenceRead = false;
	const float referenceHz = SongTuning::GetTrueTuningHz(&referenceRead);

	Framework::PluginHost::SongReading song;
	song.songKey = GameState::GetSongKey();
	song.path = PathForPlugins();
	song.tuning = *tuning;
	song.referenceHz = referenceRead ? referenceHz : 0.0f;
	return song;
}

/// <summary>
/// Reads what rsmods.game reports for this tick, once the game has loaded and only while a plugin was given it.
/// </summary>
static void PublishGameToPlugins() {
	if (!Framework::PluginHost::GameWanted())
		return;

	// The mixer and the chords list open over any song and keep its mode.
	static RSGameMode songMode = RSModeOther;
	const std::string_view menu = GameState::currentMenu;
	const RSGameMode mode = Framework::GameModes::ModeOfMenu(menu, songMode);
	if (Framework::GameModes::IsSongMode(mode))
		songMode = mode;

	Framework::PluginHost::GameReading game;
	game.mode = mode;
	game.paused = Framework::GameModes::IsPaused(menu);
	game.multiplayer = GameState::IsMultiplayer();
	game.songKey = GameState::GetSongKey();

	static Framework::GameModes::SongFollower follower;
	auto song = follower.Follow({ menu, mode, GameState::Menus::IsInSongModes(), game.songKey }, &ReadSongForPlugins);
	Framework::PluginHost::PublishGame(std::move(game), std::move(song));
}

/// <summary>
/// Hands each player's arrangement to the plugins, once the game has loaded it and a plugin has asked for one.
/// </summary>
static void PublishChartsToPlugins() {
	if (!Framework::PluginHost::ChartWanted())
		return;

	static std::array<ChartReads::Follower, 2> followers;
	static std::array<std::vector<int32_t>, 2> shownLevels;
	const Framework::GameMemory& memory = MemUtil::LiveMemory();
	for (unsigned player = 0; player < followers.size(); ++player) {
		const auto chart = followers[player].Follow(memory, static_cast<Framework::GameAddress>(SongSession::GetChart(player)));

		std::vector<int32_t>& levels = shownLevels[player];
		levels.clear();
		if (chart)
			ChartReads::ReadShownLevels(memory, static_cast<Framework::GameAddress>(SongSession::GetPhraseStates(player)), *chart, levels);
		Framework::PluginHost::PublishChart(player, chart, levels);
	}
}

static RSNoteJudged ToPluginNote(const NoteJudgedReads::NoteJudged& note) {
	// The game's own mark for a chord, which has no single string or fret.
	constexpr uint8_t kNone = 0xFF;

	RSNoteJudged converted{};
	converted.structSize = sizeof(converted);
	converted.player = note.playerIndex;
	converted.hit = note.hit ? 1 : 0;
	converted.counted = NoteJudgedReads::IsCounted(note) ? 1 : 0;
	converted.noteTime = note.noteTime;
	converted.hitTime = note.hitTime;
	converted.string = note.string == kNone ? -1 : note.string;
	converted.fret = note.fret == kNone ? -1 : note.fret;
	converted.chord = note.chordId;
	return converted;
}

/// <summary>
/// Hands this tick's judged notes to the plugins that listen for them.
/// </summary>
static void PublishNotesToPlugins() {
	std::vector<RSNoteJudged> notes;
	for (const auto& note : NoteJudgedHook::Latest())
		notes.push_back(ToPluginNote(note));

	Framework::PluginHost::PublishNotes(notes);
}

/// <summary>
/// Main Thread where we trigger the mods to startup.
/// </summary>
/// <returns>NULL. Loops while game is open.</returns>
unsigned WINAPI MainThread() {
	LOG_NOHEAD(_RSMODS_VERSION << std::endl);

	Keybindings::InitializeCommands();
	ModManager::InitializeConfiguration();
	Framework::Registry().InstantiatePending();
	LoadPlugins();
	ModManager::InitializeMods(debug);
	ModManager::ApplyStartupMods();
	Framework::Registry().DispatchInitialize();
	SettingsMenu::Register();

	auto nextModTick = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
	g_modsRunning = true;
	while (!GameState::GameClosing) {
		Framework::Inbox().WaitUntil(nextModTick);
		if (GameState::GameClosing) break;

		// Commands are drained independently of the maintenance tick. Both paths run on this
		// thread, so command actions and mod lifecycle/tick callbacks cannot race one another.
		const Framework::GamePhase commandPhase = !GameState::GameLoaded
			? Framework::GamePhase::Loading
			: GameState::IsInSong() ? Framework::GamePhase::Song : Framework::GamePhase::Menu;
		Framework::Registry().DispatchCommands(commandPhase, GameState::GameLoaded);

		const auto now = std::chrono::steady_clock::now();
		if (now < nextModTick) continue;

		DxvkFrameBudget::Enforce();
		Framework::RenderLog().Drain([](const char* owner, const char* text) {
			LOG_INFO("(" << owner << ") " << text << std::endl);
		});

		bool wantsFastTick = false;
		if (GameState::GameLoaded) {
			ModManager::HandlePostGameLoadedMods();
			PublishGameToPlugins();
			PublishChartsToPlugins();
			if (GameState::BootComplete)
				Framework::PluginHost::NoteMainMenu();
			NoteJudgedHook::Tick();
			PublishNotesToPlugins();
			ReferenceBuilderHook::Tick();
			GamePlayback::LogStatus();
			Framework::PluginHost::LogRefusedCalls(&PluginLoader::ModuleNameAt);
			wantsFastTick = Framework::Registry().Tick(GameState::Menus::IsInSongModes() ? Framework::GamePhase::Song : Framework::GamePhase::Menu);
		}
		else {
			ModManager::UpdateGameLoadingState();
			Framework::Registry().Tick(Framework::GamePhase::Loading);
		}

		// Adaptive maintenance cadence: tighten only while a mod is actively watching a deadline (e.g. a
		// loop end), otherwise idle at 250 ms. Missed deadlines are not replayed as a burst of catch-up ticks.
		const auto maintenanceInterval = wantsFastTick ? std::chrono::milliseconds(33)   // ~30 Hz while looping
														: std::chrono::milliseconds(250);
		nextModTick = std::chrono::steady_clock::now() + maintenanceInterval;
	}

	PluginLoader::EndRuns();
	CrowdControl::StopServer();
	Framework::Registry().Shutdown();
	if (const HANDLE done = ModsShutDownEvent())
		SetEvent(done);

	return 0;
}

static DWORD WINAPI ShowUnsupportedVersionNotice(LPVOID) {
	MessageBoxA(nullptr, "RSMods: this Rocksmith version is not supported. Mods are off.", "RSMods", MB_OK | MB_ICONWARNING);
	return 0;
}

/// <summary>
/// Boot patches and the mod threads, still under the loader lock: the contract is on DllMain.
/// </summary>
void Initialize() {
	LogSettings::startupTime = clock();
	// The identity reads the mapped headers and sums the executable file through imagehlp, an import mapped before DllMain.
	GameVersion::LogIdentity();
	if (GameVersion::Current() == Framework::GameVersion::Build::Unknown) {
		// MessageBox is user32 and would block this thread, so the notice gets its own; it starts once the lock drops.
		HANDLE notice = CreateThread(nullptr, 0, ShowUnsupportedVersionNotice, nullptr, 0, nullptr);
		if (notice)
			CloseHandle(notice);
		else
			LOG_ERROR("(STARTUP) Could not start the unsupported-version notice" << std::endl);
		return;
	}

	// Host detection and the first RSMods.ini read; a changed host queues a SettingEdits write on a worker thread
	// that starts once the lock drops. The boot patches below read memory, the cache file and d3d9.dll directly and
	// write through the engine's protection dispatch; none of it loads a DLL.
	MemUtil::LogMemoryProtectionPolicy();
	DirectInputComposite::Install();
	MissingFileLog::Install();
	UplayLoginMod::InstallMetadataGuard();
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::SignIn);
	if (MemUtil::BootPatchMember(Framework::BootPatch::Member::SourceSignIn))
		UplayLoginMod::Install();
	if (MemUtil::BootPatchMember(Framework::BootPatch::Member::ProfileCompletion))
		NativeBegin::InstallProfileCompletion();
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::BootLoft);
	if (MemUtil::BootPatchMember(Framework::BootPatch::Member::BootLoft))
		BootLoft::Install();
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::ProfileAutoLoad);
	if (MemUtil::BootPatchMember(Framework::BootPatch::Member::ProfileAutoLoad))
		ProfileAutoLoadMod::Install();
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	if (UltrafastLoad::Enabled()) {
		if (GameVersion::IsSeptember2022() || GameVersion::IsLearnAndPlay()) {
			if (MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch))
				BugPrevention::SkipDlcStorePrefetch();
			if (MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership))
				BugPrevention::DeferDlcOwnershipQueries();
		}
		if (MemUtil::BootPatchMember(Framework::BootPatch::Member::LazyVfs))
			LazyVfs::Install();
		// Automatic Begin only hands over to the replacement completion; without it the title waits for the player.
		if (MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::SignIn)
			&& MemUtil::BootPatchMember(Framework::BootPatch::Member::NativeBegin))
			NativeBegin::Install();
	}
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::BootIntro);
	if (UltrafastLoad::Enabled()
		&& MemUtil::BootPatchMember(Framework::BootPatch::Member::BootIntro))
		BootIntro::Remove();
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::TitleFade);
	if (UltrafastLoad::Enabled()
		&& MemUtil::BootPatchMember(Framework::BootPatch::Member::TitleFade))
		TitleFade::Install();
	MemUtil::CommitBootPatchBundle();

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::DxvkFrameBudget);
	if (MemUtil::BootPatchMember(Framework::BootPatch::Member::DxvkFrameBudget))
		DxvkFrameBudget::Install();
	MemUtil::CommitBootPatchBundle();

	Wwise::Exports::Initialize();

	// Created here, running once the lock drops; nothing in DllMain waits for them.
	std::thread(MainThread).detach(); // Mod Toggle based on menus
	std::thread(StallMonitorThread).detach(); // Logs a MainThread hook that never returns
}

/// <summary>
/// Build an absolute path to a file sitting next to the game executable.
/// SetupLogging() runs under the loader lock at DLL_PROCESS_ATTACH, where the
/// process working directory is not yet guaranteed to be the Rocksmith folder,
/// so a bare relative filename would resolve against the wrong directory.
/// </summary>
static std::string PathNextToExecutable(const std::string& fileName) {
	char executable[MAX_PATH]{};
	GetModuleFileNameA(NULL, executable, MAX_PATH);

	std::string path(executable);
	const size_t slash = path.find_last_of("\\/");
	if (slash != std::string::npos)
		path.resize(slash + 1);
	else
		path.clear();

	return path + fileName;
}

void SetupLogging() {
	// Start a fresh RSMods_debug.txt for every boot.
	const std::string debugLogPath = PathNextToExecutable("RSMods_debug.txt");

	// Debug only. kernel32 and the static CRT, both initialized before DllMain; nothing waits on the console host.
	if (debug) {
		AllocConsole();

		// Connect stdin, stdout to the debug console.
		FILE* streamRead = nullptr;
		FILE* streamConsole = nullptr;
		freopen_s(&streamRead, "CONIN$", "r", stdin);
		freopen_s(&streamConsole, "CONOUT$", "w", stdout);
	}

	Logger::GetInstance().InitFile(debugLogPath);
}

static bool IsRunningUnderGame() {
	char executable[MAX_PATH]{};
	GetModuleFileNameA(NULL, executable, MAX_PATH);
	std::string path(executable);
	std::string lower;
	for (char c : path) lower += static_cast<char>(tolower(c));
	return lower.find("rocksmith2014") != std::string::npos;
}

/// <summary>
/// Startup contract. The game LoadLibrary's this DLL from its input setup, after DirectInput8 exists, so this runs
/// under the loader lock with game threads alive and no earlier hook point: Initialize stays here to keep the patch
/// timing. Everything reachable from here is kernel32, the static CRT, file I/O, the patch engine and threads that
/// nothing here waits for. Never add LoadLibrary or FreeLibrary, registry or COM calls, a wait on another thread, or
/// an API that loads a DLL on its own (version, shell, WinHTTP); the system XInput loads on the first proxied call.
/// **DISPLAYS DEBUG CONSOLE ON DEBUG BUILD**
/// </summary>
/// <param name="hModule"></param>
/// <param name="dwReason"></param>
/// <param name="lpReserved"></param>
/// <returns>Always returns TRUE</returns>
BOOL APIENTRY DllMain(HMODULE hModule, uint32_t dwReason, LPVOID) {
	switch (dwReason) {
		case DLL_PROCESS_ATTACH:
			DisableThreadLibraryCalls(hModule); // Disables the DLL_THREAD_ATTACH and DLL_THREAD_DETACH notifications. | https://docs.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-disablethreadlibrarycalls
			if (!IsRunningUnderGame()) {
				// Running under rundll32 or a generator tool: do not hook the host process
				return TRUE;
			}
			SetupLogging();

			// The game FreeLibrary's xinput1_3 while shutting down its input service, but our hooks and threads stay live until it exits.
			// Unloading then would jump into freed code, and our std::jthread globals would join under the loader lock (hangs on close).
			// Pinning keeps us loaded until process exit, when the other threads are already gone.
			{
				HMODULE self = nullptr;
				GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&DllMain), &self);
			}
			Initialize(); // Inject our mod code.
			return TRUE;
		case DLL_PROCESS_DETACH:
			if (!IsRunningUnderGame()) {
				return TRUE;
			}
			DirectInputCapture::Shutdown();

			if (Menu::ImGuiInit)
			{
				ImGui_ImplWin32_Shutdown();
				ImGui_ImplDX9_Shutdown();
				ImGui::DestroyContext();
			}
			return TRUE;
		default:
			// Should never happen, but handle gracefully
			break;
	}
	
	return TRUE;
}

// The path rundll32 passes after the function name. It may be quoted, and rundll32 can add a trailing space,
// which would otherwise hide the closing quote.
static std::string RundllPath(LPCSTR commandLine) {
	std::string_view text = commandLine ? commandLine : "";
	const size_t first = text.find_first_not_of(" \t");
	if (first == std::string_view::npos)
		return {};

	text = text.substr(first, text.find_last_not_of(" \t") - first + 1);
	const bool quoted = text.size() >= 2 && text.front() == '"' && text.back() == '"';
	if (quoted)
		text = text.substr(1, text.size() - 2);

	return std::string(text);
}

/// <summary>
/// Rundll32-compatible entrypoint to dump the aggregate mod schema manifest to a JSON file.
/// Usage: rundll32 RSMods.dll,DumpManifest [path\to\mods.manifest.json]
/// </summary>
extern "C" __declspec(dllexport) void CALLBACK DumpManifest(HWND, HINSTANCE, LPSTR lpszCmdLine, int) {
	Framework::Registry().InstantiatePending();
	std::string outputPath = RundllPath(lpszCmdLine);
	if (outputPath.empty())
		outputPath = "mods.manifest.json";

	std::ofstream out(outputPath);
	if (out.is_open()) {
		out << Framework::SettingsSchema().DumpManifestJson() << std::endl;
	}
}

/// <summary>
/// Rundll32-compatible entrypoint for plugin authors: writes a plugin's settings beside it as &lt;Id&gt;.manifest.json,
/// which the configurator reads, and &lt;Id&gt;.requires.json, the interfaces the plugin was given. Only the plugin's mods
/// register, so the manifest holds only its settings.
/// Usage, with the 32-bit rundll32 in SysWOW64: rundll32 xinput1_3.dll,DumpPluginManifest path\to\&lt;Id&gt;.dll
/// </summary>
// Exported undecorated for rundll32 here rather than in xinput1_3.def, which the game's own exports depend on.
#pragma comment(linker, "/EXPORT:DumpPluginManifest=_DumpPluginManifest@16")
extern "C" void CALLBACK DumpPluginManifest(HWND, HINSTANCE, LPSTR lpszCmdLine, int) {
	const std::string pluginPath = RundllPath(lpszCmdLine);
	if (pluginPath.empty())
		return;

	const std::filesystem::path dll = std::filesystem::absolute(pluginPath);
	const std::string id = dll.stem().string();
	if (!PluginLoader::LoadPluginFile(dll, id, "RSMods " RSMODS_BUILD_VERSION_STRING))
		return;

	std::ofstream out(dll.parent_path() / (id + ".manifest.json"));
	out << Framework::SettingsSchema().DumpManifestJson() << std::endl;

	std::ofstream required(dll.parent_path() / (id + ".requires.json"));
	required << PluginLoader::RequiresJson(Framework::PluginHost::LastGranted()) << std::endl;
}
