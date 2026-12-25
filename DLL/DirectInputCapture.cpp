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
		constexpr uint32_t kMouseButtonCount = 8;
		constexpr DWORD kStuckReleaseGraceMs = 25;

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
		std::atomic<uint8_t> gameMouseButtonsDown{ 0 };
		std::atomic<DWORD> lastButtonDownTick[kMouseButtonCount]{};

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

		bool QueryLiveMouseButtonsMask(IUnknown* self, uint8_t& outMask)
		{
			const auto originalState = patcher.Original<GetDeviceStateFunction>(self, GET_DEVICE_STATE_SLOT);
			if (originalState == nullptr)
				return false;

			DIMOUSESTATE2 state2{};
			if (SUCCEEDED(originalState(self, sizeof(state2), &state2)))
			{
				uint8_t mask = 0;
				for (uint32_t i = 0; i < 8; ++i)
				{
					if ((state2.rgbButtons[i] & 0x80u) != 0)
						mask |= static_cast<uint8_t>(1u << i);
				}
				outMask = mask;
				return true;
			}

			DIMOUSESTATE state1{};
			if (SUCCEEDED(originalState(self, sizeof(state1), &state1)))
			{
				uint8_t mask = 0;
				for (uint32_t i = 0; i < 4; ++i)
				{
					if ((state1.rgbButtons[i] & 0x80u) != 0)
						mask |= static_cast<uint8_t>(1u << i);
				}
				outMask = mask;
				return true;
			}

			return false;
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

			const DWORD capacity = (itemCount != nullptr) ? *itemCount : 0;
			const HRESULT result = original(self, size, data, itemCount, flags);

			// A null buffer is a peek/flush; leave it alone.
			if (FAILED(result) || data == nullptr || itemCount == nullptr)
				return result;

			const auto& capture = Framework::Input();
			const DeviceKind kind = GetDeviceKind(self);
			if (capture.IsMouseCaptured() || capture.IsKeyboardCaptured())
			{
				static_assert(sizeof(DWORD) == sizeof(uint32_t));
				if (capture.FilterDeviceData(kind == DeviceKind::Mouse, reinterpret_cast<uint32_t*>(itemCount))
					|| capture.FilterKeyboardDeviceData(kind == DeviceKind::Keyboard, reinterpret_cast<uint32_t*>(itemCount)))
				{
					LogFirstBlock();
					return result;
				}
			}

			if (kind != DeviceKind::Mouse || (flags & DIGDD_PEEK) != 0 || size < sizeof(DIDEVICEOBJECTDATA))
				return result;

			const DWORD now = GetTickCount();
			DWORD count = *itemCount;
			auto* raw = reinterpret_cast<uint8_t*>(data);
			uint8_t mask = gameMouseButtonsDown.load(std::memory_order_relaxed);
			for (DWORD i = 0; i < count; ++i)
			{
				const auto* entry = reinterpret_cast<const DIDEVICEOBJECTDATA*>(raw + i * size);
				const DWORD ofs = entry->dwOfs;
				if (ofs >= DIMOFS_BUTTON0 && ofs <= DIMOFS_BUTTON7)
				{
					const uint32_t idx = ofs - DIMOFS_BUTTON0;
					const uint8_t bit = static_cast<uint8_t>(1u << idx);
					if ((entry->dwData & 0x80u) != 0)
					{
						mask |= bit;
						lastButtonDownTick[idx].store(now, std::memory_order_relaxed);
					}
					else
					{
						mask &= static_cast<uint8_t>(~bit);
					}
				}
			}

			// If a release was dropped by DI_BUFFEROVERFLOW during a scene-load freeze, verify against
			// live GetDeviceState and append the missing release whenever buffer capacity allows.
			if (mask != 0 && count < capacity)
			{
				uint8_t liveMask = 0;
				if (QueryLiveMouseButtonsMask(self, liveMask))
				{
					const uint8_t stuckMask = static_cast<uint8_t>(mask & ~liveMask);
					for (uint32_t idx = 0; idx < kMouseButtonCount && count < capacity; ++idx)
					{
						const uint8_t bit = static_cast<uint8_t>(1u << idx);
						if ((stuckMask & bit) == 0)
							continue;

						const DWORD downTick = lastButtonDownTick[idx].load(std::memory_order_relaxed);
						if (static_cast<DWORD>(now - downTick) < kStuckReleaseGraceMs)
							continue;

						auto* outEntry = reinterpret_cast<DIDEVICEOBJECTDATA*>(raw + count * size);
						std::memset(outEntry, 0, size);
						outEntry->dwOfs = DIMOFS_BUTTON0 + idx;
						outEntry->dwData = 0;
						outEntry->dwTimeStamp = now;
						++count;
						mask &= static_cast<uint8_t>(~bit);
					}
				}
			}

			gameMouseButtonsDown.store(mask, std::memory_order_relaxed);
			*itemCount = count;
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
		gameMouseButtonsDown.store(0, std::memory_order_relaxed);
		patcher.RestoreAll();
	}
}
