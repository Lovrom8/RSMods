#include "stdafx.h"
#include "DirectInputCapture.hpp"
#include "Framework/InputCapture.hpp"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

// Hooking the game's DirectInput8Create never fires: the game creates its interface before we load.
// So we make throwaway mouse and keyboard devices of our own and patch GetDeviceState / GetDeviceData in
// dinput8.dll's device vtables, which every device object shares, the game's included.
namespace DirectInputCapture
{
	namespace
	{
		constexpr size_t GET_CAPABILITIES_SLOT = 3;
		constexpr size_t GET_DEVICE_STATE_SLOT = 9;
		constexpr size_t GET_DEVICE_DATA_SLOT = 10;

		using DirectInput8CreateFunction = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
		using GetCapabilitiesFunction = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, LPDIDEVCAPS);
		using GetDeviceStateFunction = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, DWORD, LPVOID);
		using GetDeviceDataFunction = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);

		// Local copies so we don't need dxguid.lib.
		const GUID DIRECT_INPUT8_A_GUID =
		{ 0xbf798031, 0x483a, 0x4da2, { 0xaa, 0x99, 0x5d, 0x64, 0xed, 0x36, 0x97, 0x00 } };
		const GUID DIRECT_INPUT8_W_GUID =
		{ 0xbf798030, 0x483a, 0x4da2, { 0xaa, 0x99, 0x5d, 0x64, 0xed, 0x36, 0x97, 0x00 } };
		const GUID SYS_MOUSE_GUID =
		{ 0x6f1d2b60, 0xd5a0, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
		const GUID SYS_KEYBOARD_GUID =
		{ 0x6f1d2b61, 0xd5a0, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };

		enum class DeviceKind { Other, Mouse, Keyboard };

		// The A and W device classes have their own vtables; the hooks go into both.
		MemUtil::VTablePatcher patcher;
		std::atomic<bool> loggedBlock{ false };

		// Cached per device object; the game keeps a handful for its whole life. GetCapabilities isn't
		// patched, so the vtable still holds the real one.
		DeviceKind GetDeviceKind(IUnknown* self)
		{
			thread_local struct { IUnknown* device; DeviceKind kind; } cache[8] = {};
			thread_local unsigned next = 0;

			for (const auto& entry : cache)
			{
				if (entry.device == self)
					return entry.kind;
			}

			const auto getCapabilities = reinterpret_cast<GetCapabilitiesFunction>(MemUtil::GetVTable(self)[GET_CAPABILITIES_SLOT]);
			DIDEVCAPS caps{};
			caps.dwSize = sizeof(caps);
			DeviceKind kind = DeviceKind::Other;
			if (SUCCEEDED(getCapabilities(self, &caps)))
			{
				const DWORD type = GET_DIDEVICE_TYPE(caps.dwDevType);
				if (type == DI8DEVTYPE_MOUSE)
					kind = DeviceKind::Mouse;
				else if (type == DI8DEVTYPE_KEYBOARD)
					kind = DeviceKind::Keyboard;
			}

			cache[next++ % 8] = { self, kind };
			return kind;
		}

		void LogFirstBlock()
		{
			if (!loggedBlock.exchange(true, std::memory_order_relaxed))
				LOG_INFO("[InputCapture] Blocking Rocksmith's DirectInput input under the overlay." << std::endl);
		}

		HRESULT STDMETHODCALLTYPE HookGetDeviceState(IUnknown* self, DWORD size, LPVOID data)
		{
			const auto original = patcher.Original<GetDeviceStateFunction>(self, GET_DEVICE_STATE_SLOT);
			if (original == nullptr)
				return DIERR_GENERIC;   // only patched vtables point here

			const HRESULT result = original(self, size, data);

			const auto& capture = Framework::Input();
			if (FAILED(result) || (!capture.IsMouseCaptured() && !capture.IsKeyboardCaptured()))
				return result;

			const DeviceKind kind = GetDeviceKind(self);
			if (capture.FilterDeviceState(kind == DeviceKind::Mouse, size, data)
				|| capture.FilterKeyboardDeviceState(kind == DeviceKind::Keyboard, size, data))
				LogFirstBlock();

			return result;
		}

		HRESULT STDMETHODCALLTYPE HookGetDeviceData(IUnknown* self, DWORD size, LPDIDEVICEOBJECTDATA data, LPDWORD itemCount, DWORD flags)
		{
			const auto original = patcher.Original<GetDeviceDataFunction>(self, GET_DEVICE_DATA_SLOT);
			if (original == nullptr)
				return DIERR_GENERIC;

			const HRESULT result = original(self, size, data, itemCount, flags);

			// A null buffer is a peek/flush; leave it alone.
			const auto& capture = Framework::Input();
			if (FAILED(result) || data == nullptr
				|| (!capture.IsMouseCaptured() && !capture.IsKeyboardCaptured()))
				return result;

			static_assert(sizeof(DWORD) == sizeof(uint32_t));
			const DeviceKind kind = GetDeviceKind(self);
			if (capture.FilterDeviceData(kind == DeviceKind::Mouse, reinterpret_cast<uint32_t*>(itemCount))
				|| capture.FilterKeyboardDeviceData(kind == DeviceKind::Keyboard, data, size, reinterpret_cast<uint32_t*>(itemCount)))
				LogFirstBlock();

			return result;
		}

		bool PatchDevice(DirectInput8CreateFunction create, const GUID& iid, const GUID& deviceGuid, const char* deviceName)
		{
			IDirectInput8A* directInput = nullptr;   // A and W share the layout of every slot used here
			if (FAILED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, iid, reinterpret_cast<LPVOID*>(&directInput), nullptr)) || directInput == nullptr)
			{
				LOG_ERROR("[InputCapture] Could not create a DirectInput interface to find the " << deviceName << " vtable." << std::endl);
				return false;
			}

			bool patched = false;
			IDirectInputDevice8A* device = nullptr;

			if (SUCCEEDED(directInput->CreateDevice(deviceGuid, &device, nullptr)) && device != nullptr)
			{
				void** vtable = MemUtil::GetVTable(device);
				patched = patcher.Patch(vtable, GET_DEVICE_STATE_SLOT, reinterpret_cast<void*>(&HookGetDeviceState))
					&& patcher.Patch(vtable, GET_DEVICE_DATA_SLOT, reinterpret_cast<void*>(&HookGetDeviceData));

				if (!patched)
					LOG_ERROR("[InputCapture] Could not patch the DirectInput " << deviceName << " vtable." << std::endl);

				device->Release();
			}
			else
			{
				LOG_ERROR("[InputCapture] Could not create a DirectInput " << deviceName << " device to find its vtable." << std::endl);
			}

			directInput->Release();
			return patched;
		}
	}

	bool Install()
	{
		HMODULE dinput = GetModuleHandleW(L"dinput8.dll");
		if (dinput == nullptr)
			dinput = LoadLibraryW(L"dinput8.dll");

		const auto create = dinput ? reinterpret_cast<DirectInput8CreateFunction>(GetProcAddress(dinput, "DirectInput8Create")) : nullptr;
		if (create == nullptr)
		{
			LOG_ERROR("[InputCapture] dinput8.dll is unavailable; overlay input will reach the game." << std::endl);
			return false;
		}

		// Both character sets and device types: the game may use any of their vtables.
		const bool ansiMouse = PatchDevice(create, DIRECT_INPUT8_A_GUID, SYS_MOUSE_GUID, "mouse");
		const bool wideMouse = PatchDevice(create, DIRECT_INPUT8_W_GUID, SYS_MOUSE_GUID, "mouse");
		const bool ansiKeyboard = PatchDevice(create, DIRECT_INPUT8_A_GUID, SYS_KEYBOARD_GUID, "keyboard");
		const bool wideKeyboard = PatchDevice(create, DIRECT_INPUT8_W_GUID, SYS_KEYBOARD_GUID, "keyboard");
		if ((!ansiMouse && !wideMouse) || (!ansiKeyboard && !wideKeyboard))
			return false;

		LOG_INFO("[InputCapture] DirectInput capture installed (mouse A: " << ansiMouse << ", W: " << wideMouse
			<< "; keyboard A: " << ansiKeyboard << ", W: " << wideKeyboard << ")." << std::endl);
		return true;
	}

	void Shutdown()
	{
		Framework::Input().SetMouseCaptured(false);
		Framework::Input().SetKeyboardCaptured(false);
		patcher.RestoreAll();
	}
}
