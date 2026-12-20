#include "stdafx.h"
#include <algorithm>
#include <array>
#include "GameFolderPath.hpp"
#include "ModManager.hpp"
#include "Mods/CalibrationMod.hpp"

namespace Setting = Settings::Setting;

namespace {
	using DeviceVTable = std::array<void*, 119>;

	bool IsExecutable(const void* address) {
		constexpr DWORD executable = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
		MEMORY_BASIC_INFORMATION region{};
		return address && VirtualQuery(address, &region, sizeof(region)) == sizeof(region)
			&& region.State == MEM_COMMIT && (region.Protect & executable) && !(region.Protect & PAGE_GUARD);
	}

	/// <summary>
	/// Copies the vTable of the device the game created itself. Nothing is created, so d3d9's focus-window
	/// handling for the game's window stays as it is without the mod.
	/// </summary>
	/// <returns>False when the build has no checked site, the site differs, or no valid device showed up in time.</returns>
	bool ReadGameDeviceVTable(DeviceVTable& vTable) {
		static constexpr unsigned char deviceSite[] = { 0x8D, 0xBB, 0x5C, 0x01, 0x00, 0x00, 0x57 };
		const uintptr_t site = Offsets::ptr_rendererDeviceSite.GetValue();
		if (!site) {
			LOG_INFO("(D3D) This build has no checked renderer device site" << std::endl);
			return false;
		}
		if (!MemUtil::MatchesBytes(site, deviceSite)) {
			LOG_WARNING("(D3D) Renderer device site at 0x" << std::hex << site << std::dec << " does not match" << std::endl);
			return false;
		}

		// The renderer may create its device after d3d9.dll is loaded, so wait for it.
		const ULONGLONG start = GetTickCount64();
		do {
			uintptr_t renderer = 0, device = 0, table = 0;
			if (MemUtil::TryRead(Offsets::ptr_renderer.GetValue(), renderer) && renderer
				&& MemUtil::TryRead(renderer + Offsets::rendererDeviceOffset, device) && device
				&& MemUtil::TryRead(device, table) && table
				&& MemUtil::TryReadBytes(table, vTable.data(), sizeof(vTable))
				&& std::all_of(vTable.begin(), vTable.end(), IsExecutable)) {
				LOG_INFO("(D3D) Read the vTable from the game's device after " << GetTickCount64() - start << " ms" << std::endl);
				return true;
			}
			Sleep(50);
		} while (GetTickCount64() - start < 30000);

		LOG_WARNING("(D3D) The game's device did not show up within 30 s" << std::endl);
		vTable.fill(nullptr);
		return false;
	}

	/// <summary>
	/// Last resort: reads the vTable out of a throwaway device on a hidden window of our own, never the desktop.
	/// On native d3d9 this can still change how the game's window reacts to losing focus.
	/// </summary>
	/// <param name="d3d9Module"> - Handle of the d3d9.dll the game loaded.</param>
	/// <returns>False if no device could be created.</returns>
	bool ReadDummyDeviceVTable(HMODULE d3d9Module, DeviceVTable& vTable) {
		typedef IDirect3D9* (WINAPI* tDirect3DCreate9)(UINT SDKVersion);

		// Resolve the entry point out of the module the game already loaded, rather than importing it.
		tDirect3DCreate9 direct3DCreate9 = (tDirect3DCreate9)GetProcAddress(d3d9Module, "Direct3DCreate9");
		if (!direct3DCreate9) {
			LOG_ERROR("d3d9.dll does not export Direct3DCreate9." << std::endl);
			return false;
		}

		IDirect3D9* d3d9 = direct3DCreate9(D3D_SDK_VERSION);
		if (!d3d9) {
			LOG_ERROR("Direct3DCreate9 failed." << std::endl);
			return false;
		}

		HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
		if (!window) {
			LOG_ERROR("Could not create a window for the D3D9 dummy device." << std::endl);
			d3d9->Release();
			return false;
		}

		D3DPRESENT_PARAMETERS presentParameters{};
		presentParameters.Windowed = TRUE;
		presentParameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
		presentParameters.hDeviceWindow = window;

		IDirect3DDevice9* dummyDevice = NULL;
		HRESULT result = d3d9->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &presentParameters, &dummyDevice);

		if (FAILED(result)) {
			result = d3d9->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &presentParameters, &dummyDevice);
		}

		// DXVK's NULLREF support is unreliable, so it is only worth trying once HAL has already failed.
		if (FAILED(result)) {
			LOG_WARNING("Could not create a HAL device (0x" << std::hex << result << std::dec << "). Retrying with NULLREF." << std::endl);
			result = d3d9->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_NULLREF, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &presentParameters, &dummyDevice);
		}

		bool found = false;
		if (SUCCEEDED(result) && dummyDevice) {
			void** rawVTable = *(void***)dummyDevice;
			if (rawVTable) {
				memcpy(vTable.data(), rawVTable, sizeof(vTable));
				found = true;
			}
			dummyDevice->Release();
		}
		else {
			LOG_ERROR("Could not create a D3D9 device to read the vTable from. Error: 0x" << std::hex << result << std::dec << std::endl);
		}

		d3d9->Release();
		DestroyWindow(window);
		return found;
	}

	/// <summary>
	/// Finds the IDirect3DDevice9 vTable, preferring the game's own device.
	/// </summary>
	/// <returns>std::array of device vTable function pointers, or empty array if failed.</returns>
	DeviceVTable GetD3D9DeviceVTable(HMODULE d3d9Module) {
		DeviceVTable vTable{};
		if (ReadGameDeviceVTable(vTable))
			return vTable;

		LOG_WARNING("(D3D) Falling back to a dummy device for the vTable" << std::endl);
		if (!ReadDummyDeviceVTable(d3d9Module, vTable))
			vTable.fill(nullptr);
		return vTable;
	}

	template <typename T>
	void InstallD3DHook(const char* name, PBYTE target, PBYTE hook, T& original) {
		static_assert(sizeof(T) == sizeof(uintptr_t));
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		MemUtil::TrampHook(target, hook, 5, &result, reinterpret_cast<uintptr_t*>(&original));

		switch (result) {
		case MemUtil::PatchResult::Installed:
			LOG_INFO("(D3D) " << name << " hook installed" << std::endl);
			break;
		case MemUtil::PatchResult::Original:
			LOG_WARNING("(D3D) " << name << " hook not installed; original bytes confirmed" << std::endl);
			break;
		case MemUtil::PatchResult::RollbackIncomplete:
			LOG_ERROR("(D3D) " << name << " hook outcome is indeterminate; original trampoline retained" << std::endl);
			break;
		}
	}
}

namespace ModManager {
	// An empty file loads as all defaults; a missing one makes ReadStringColors and GetCustomSongTitles return early
	// with empty tables, so the file has to exist.
	void InitializeConfiguration() {
		if (!(std::ifstream(RSModsIniPath()))) {
			std::ofstream RSModsFileOutput(RSModsIniPath());
			RSModsFileOutput.close();
		}
	}

	/// <summary>
	/// Applies bug prevention patches for game crashing bugs and similar issues that don't depend on a setting.
	/// Runs as soon as the offsets are known: PortAudio builds its device list inside Wwise init, 2-4 s into boot,
	/// so the audio patches have to be in before then to stop the crash on machines with many audio endpoints.
	/// </summary>
	void ApplyAlwaysOnBugPrevention() {
		BugPrevention::PreventToneBankRace();
		BugPrevention::PreventPnPCrash();
		BugPrevention::PreventPortAudioInDeviceCrash();
		BugPrevention::PreventExtraAudioDevicesCrash();
		BugPrevention::HideAudioExclusivityWarnings();
		BugPrevention::AllowComplexPasswords();
		BugPrevention::BypassSaveFilePlatformIdCheck();
		BugPrevention::PreventAdvancedDisplayCrash();
		BugPrevention::PreventControllerAxisOverflow();
		BugPrevention::PreventInvalidInputTreeRootCrash();
		BugPrevention::FixCalibrationSampleCount();
		BugPrevention::FixIndexKeyTableOverflow();
		BugPrevention::FixLyricsGlyphCountOverflow();
		BugPrevention::FixPhraseDifficultyCacheOverflow();
		AnchorPassSpeedup::Install();
		ChartPrepSpeedup::Install();
		LyricsRenderSpeedup::Install();
	}

	/// <summary>
	/// Applies bug prevention patches the user turns on in RSMods.ini. Needs the settings read first.
	/// </summary>
	void ApplySettingBasedBugPrevention() {
		if (Settings::IsOn(Setting::FixBrokenTones)) {
			BugPrevention::PreventStuckTone();
		}
	}

	/// <summary>
	/// Hook Game Functions For Our Own Uses (On Alt-Tab, Draw UI, etc).
	/// </summary>
	void GUI() {
		HMODULE d3d9Module;

		// Wait for the game to load its Direct3D 9 implementation.
		while ((d3d9Module = GetModuleHandleA("d3d9.dll")) == NULL)
			Sleep(500);

		const auto vTable = GetD3D9DeviceVTable(d3d9Module);

		if (vTable[0] == nullptr) {
			LOG_ERROR("Could not find D3D device's vTable address." << std::endl);
			MessageBoxA(NULL, "Could not find D3D device's vTable address \n Restart the game and if you still get this error after a few tries, please report the error!", "Error", NULL);
			return;
		}

		// Publish each original before its hook can run.
		InstallD3DHook("SetVertexDeclaration", (PBYTE)vTable[D3DInfo::SetVertexDeclaration_Index], (PBYTE)D3DHooks::Hook_SetVertexDeclaration, oSetVertexDeclaration);
		InstallD3DHook("SetVertexShaderConstantF", (PBYTE)vTable[D3DInfo::SetVertexShaderConstantF_Index], (PBYTE)D3DHooks::Hook_SetVertexShaderConstantF, oSetVertexShaderConstantF);
		InstallD3DHook("Reset", (PBYTE)vTable[D3DInfo::Reset_Index], (PBYTE)D3DHooks::Hook_Reset, oReset);
		InstallD3DHook("SetVertexShader", (PBYTE)vTable[D3DInfo::SetVertexShader_Index], (PBYTE)D3DHooks::Hook_SetVertexShader, oSetVertexShader);
		InstallD3DHook("SetPixelShader", (PBYTE)vTable[D3DInfo::SetPixelShader_Index], (PBYTE)D3DHooks::Hook_SetPixelShader, oSetPixelShader);
		InstallD3DHook("SetStreamSource", (PBYTE)vTable[D3DInfo::SetStreamSource_Index], (PBYTE)D3DHooks::Hook_SetStreamSource, oSetStreamSource);
		InstallD3DHook("EndScene", (PBYTE)vTable[D3DInfo::EndScene_Index], (PBYTE)D3DHooks::Hook_EndScene, oEndScene);
		InstallD3DHook("DrawIndexedPrimitive", (PBYTE)vTable[D3DInfo::DrawIndexedPrimitive_Index], (PBYTE)D3DHooks::Hook_DIP, oDrawIndexedPrimitive);
		InstallD3DHook("DrawPrimitive", (PBYTE)vTable[D3DInfo::DrawPrimitive_Index], (PBYTE)D3DHooks::Hook_DP, oDrawPrimitive);
		InstallD3DHook("StretchRect", (PBYTE)vTable[D3DInfo::StretchRect_Index], (PBYTE)D3DHooks::Hook_StretchRect, oStretchRect);
		InstallD3DHook("SetScissorRect", (PBYTE)vTable[D3DInfo::SetScissorRect_Index], (PBYTE)D3DHooks::Hook_SetScissorRect, oSetScissorRect);
		InstallD3DHook("SetRenderTarget", (PBYTE)vTable[D3DInfo::SetRenderTarget_Index], (PBYTE)D3DHooks::Hook_SetRenderTarget, oSetRenderTarget);
		InstallD3DHook("SetTexture", (PBYTE)vTable[D3DInfo::SetTexture_Index], (PBYTE)D3DHooks::Hook_SetTexture, oSetTexture);
		InstallD3DHook("DrawPrimitiveUP", (PBYTE)vTable[D3DInfo::DrawPrimitiveUP_Index], (PBYTE)D3DHooks::Hook_DrawPrimitiveUP, oDrawPrimitiveUP);
		InstallD3DHook("DrawIndexedPrimitiveUP", (PBYTE)vTable[D3DInfo::DrawIndexedPrimitiveUP_Index], (PBYTE)D3DHooks::Hook_DrawIndexedPrimitiveUP, oDrawIndexedPrimitiveUP);

		D3DHooks::InitializeCrcProvider();
	}

	/// <summary>
	/// Update settings so users don't need to restart the game for every mod they want to toggle on / off.
	/// </summary>
	void UpdateSettings() {
		Settings::UpdateSettings();
		ApplySettingBasedBugPrevention();
		Sleep(500);
		CustomSongTitles::LoadSettings();
		Sleep(500);
		CustomSongTitles::HookSongListsKoko();
		Sleep(500);
	}

	/// <summary>
	/// Initializes all core mods and hooks.
	/// </summary>
	void InitializeMods(bool debug) {
		D3DHooks::debug = debug;
		Offsets::Initialize();
		BugPrevention::FixModifyingFunctions();
		ApplyAlwaysOnBugPrevention();
		QualityOfLife::LowerNoteDetectionFloor(); // Before note detection starts
		CalibrationMod::InstallSustainHold();
		QualityOfLife::RetryFastLoadUponSoftLock(); // Before the first menu loads
		// Before the guitar input starts
		QualityOfLife::SupportMonoToStereoChannel();
		// Before Non-Stop Play builds its menu or song pool
		ExtraSongLists::Install();
		Settings::Initialize();
		UpdateSettings();
		ERMode::Initialize();
		GUI();
		SongTuning::InstallTunerHook();
		Enumeration::HookEnumerationService();

		if (UltrafastLoad::Enabled()) {
			JsonNumberHash::Install();
			EnumerationDrain::Install();
			if (EnumerationDrain::IsInstalled())
				AssetLoadDrain::Install();
		}
		else if (GameVersion::Current() != Framework::GameVersion::Build::Unknown)
			LOG_INFO("(STARTUP) Ultrafast Load is off in RSMods.ini; the game scans its songs its own way" << std::endl);

		CrowdControl::StartServer();
	}

	/// <summary>
	/// Applies all mods and fixes that must run at startup.
	/// </summary>
	void ApplyStartupMods()
	{
		AudioDevices::SetupMicrophones();
		QualityOfLife::StopTwoRSInstances(); // Looks for the second instance's error dialog once, so it keeps its old timing
    ProfileSaveStreaming::Initialize();

		#ifdef _WWISE_LOGS
				Wwise::Logging::Init();
		#endif
	}

	/// <summary>
	/// Per-tick host game-state upkeep once the game has loaded, run before the mod registry ticks. All the
	/// song-side work this used to fan out to now lives in mods; only menu-side host upkeep remains here.
	/// </summary>
	void HandlePostGameLoadedMods()
	{
		CrowdControl::StartConnectedServicesIfReady();
		GameState::currentMenu = GameState::GetCurrentMenu(); // This loads without checking if memory is safe... This can cause crashes if used when GameLoaded is false.
		GameState::LessonMode = GameState::Menus::IsInLessonModes();

		if (GameState::IsInSong())
			return;

		GameState::previousMenu = GameState::currentMenu;
	}

	/// <summary>
	/// Refreshes host game state while the game is still loading, before the mod registry ticks.
	/// </summary>
	void UpdateGameLoadingState() {
		GameState::currentMenu = GameState::GetCurrentMenu(true); 	// This is the safe version of checking the current menu. It is only used while the game boots, else the game may crash.
		BootIntro::NoteMenu(GameState::currentMenu);

		CheckIfGameHasLoaded();
	}

	/// <summary>
	/// Checks if the game has finished loading or has the user opened a new user profile?
	/// This prevents the user from being locked in a loop.
	/// </summary>
	void CheckIfGameHasLoaded() {
		if (!GameState::GameLoaded && (GameState::currentMenu == "MainMenu" ||
			GameState::currentMenu == "PlayedRS1Select" ||
			GameState::currentMenu == "SimpleDialog")) {
			GameState::GameLoaded = true;
			LOG_INFO("Game loaded: menu detected as '" << GameState::currentMenu << "'" << std::endl);
		}
	}
}
