#include "stdafx.h"
#include "DirectInputComposite.hpp"
#include "Framework/CompositeGamepadPolicy.hpp"
#include "Framework/InstructionPatch.hpp"
#include "LnpSiteCheck.hpp"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <memory>

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")

namespace {
	using namespace Framework::CompositeGamepad;
	using Callback = BOOL (CALLBACK*)(const DIDEVICEINSTANCEA*, IDirectInputDevice8A*, DWORD, DWORD, void*);
	Callback g_original = nullptr;
	MemUtil::PreparedPatchSet g_patch;
	constexpr Framework::GameVersion::Site kCallbackSite{ "DirectInput semantics callback", 0x00C01D40, 0x800E60 };
	constexpr Framework::GameVersion::Site kCallSite{ "DirectInput semantics callback argument", 0x00C0200D, 0x80112D };
	static_assert(offsetof(DIDEVICEINSTANCEA, wUsagePage) == 576);
	static_assert(offsetof(DIDEVICEINSTANCEA, wUsage) == 578);
	static_assert(sizeof(DIDEVICEINSTANCEA) == 580);

	struct DeviceInfoSet {
		HDEVINFO value = INVALID_HANDLE_VALUE;
		~DeviceInfoSet() { if (value != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(value); }
	};

	bool ReadUsage(const wchar_t* path, USHORT& page, USHORT& usage) {
		const HANDLE device = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
			OPEN_EXISTING, 0, nullptr);
		if (device == INVALID_HANDLE_VALUE) return false;
		PHIDP_PREPARSED_DATA data = nullptr;
		bool ok = HidD_GetPreparsedData(device, &data) != FALSE;
		if (ok) {
			HIDP_CAPS caps{};
			ok = HidP_GetCaps(data, &caps) == HIDP_STATUS_SUCCESS;
			if (ok) { page = caps.UsagePage; usage = caps.Usage; }
			ok = HidD_FreePreparsedData(data) != FALSE && ok;
		}
		return CloseHandle(device) != FALSE && ok;
	}

	bool HasKeyboardOrMouseSibling(const Collection& device) {
		GUID hidClass{};
		HidD_GetHidGuid(&hidClass);
		DeviceInfoSet devices;
		devices.value = SetupDiGetClassDevsW(&hidClass, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
		if (devices.value == INVALID_HANDLE_VALUE) return false;
		bool found = false;
		for (DWORD index = 0;; ++index) {
			SP_DEVICE_INTERFACE_DATA entry{};
			entry.cbSize = sizeof(entry);
			if (!SetupDiEnumDeviceInterfaces(devices.value, nullptr, &hidClass, index, &entry)) {
				if (GetLastError() != ERROR_NO_MORE_ITEMS) return false;
				break;
			}
			DWORD required = 0;
			if (SetupDiGetDeviceInterfaceDetailW(devices.value, &entry, nullptr, 0, &required, nullptr)
				|| GetLastError() != ERROR_INSUFFICIENT_BUFFER
				|| required < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || required > 65536) return false;
			const auto buffer = std::make_unique<unsigned char[]>(required);
			auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.get());
			detail->cbSize = sizeof(*detail);
			if (!SetupDiGetDeviceInterfaceDetailW(devices.value, &entry, detail, required, nullptr, nullptr))
				return false;
			const size_t capacity = (required - offsetof(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath)) / sizeof(wchar_t);
			const size_t length = wcsnlen_s(detail->DevicePath, capacity);
			if (length == capacity) return false;
			Collection sibling{ { detail->DevicePath, length } };
			if (!Sibling(device.path, sibling.path)) continue;
			sibling.usageKnown = ReadUsage(detail->DevicePath, sibling.usagePage, sibling.usage);
			if (!sibling.usageKnown) return false;
			found = ShouldSkip(device, { &sibling, 1 }, true) || found;
		}
		const bool closed = SetupDiDestroyDeviceInfoList(devices.value) != FALSE;
		devices.value = INVALID_HANDLE_VALUE;
		return closed && found;
	}

	BOOL CALLBACK Enumerate(const DIDEVICEINSTANCEA* instance, IDirectInputDevice8A* device,
		DWORD flags, DWORD remaining, void* context) {
		Collection candidate;
		DIPROPGUIDANDPATH property{};
		property.diph.dwSize = sizeof(property);
		property.diph.dwHeaderSize = sizeof(property.diph);
		property.diph.dwHow = DIPH_DEVICE;
		const bool pathKnown = device && SUCCEEDED(device->GetProperty(DIPROP_GUIDANDPATH, &property.diph))
			&& wcsnlen_s(property.wszPath, MAX_PATH) < MAX_PATH;
		if (pathKnown) candidate.path = property.wszPath;
		candidate.usageKnown = instance && instance->dwSize >= offsetof(DIDEVICEINSTANCEA, wUsage) + sizeof(WORD);
		if (candidate.usageKnown) {
			candidate.usagePage = instance->wUsagePage;
			candidate.usage = instance->wUsage;
		}

		try {
			bool skip = false;
			if (IsGamepad(candidate) && Parse(candidate.path).valid)
				skip = HasKeyboardOrMouseSibling(candidate);

			const bool productKnown = instance
				&& instance->dwSize >= offsetof(DIDEVICEINSTANCEA, tszProductName) + MAX_PATH;
			const std::string product = productKnown
				? std::string(instance->tszProductName, strnlen_s(instance->tszProductName, MAX_PATH)) : "<unknown>";
			const bool idKnown = instance
				&& instance->dwSize >= offsetof(DIDEVICEINSTANCEA, dwDevType) + sizeof(DWORD)
				&& (instance->dwDevType & DIDEVTYPE_HID) != 0;
			const DWORD id = idKnown ? instance->guidProduct.Data1 : 0;
			std::ostringstream hardwareId;
			if (idKnown)
				hardwareId << "VID=" << std::hex << LOWORD(id) << " PID=" << HIWORD(id);
			else
				hardwareId << "VID=unknown PID=unknown";
			std::string path;
			for (wchar_t c : candidate.path) path.push_back(static_cast<char>(c));
			LOG_INFO("(DINPUT COMPOSITE) device product=\"" << product << "\" " << hardwareId.str()
				<< " usagePage=" << std::hex << candidate.usagePage
				<< " usage=" << candidate.usage << std::dec << " path=\"" << path
				<< "\" skipped=" << (skip ? "yes" : "no") << std::endl);
			if (skip) {
				LOG_INFO("(DINPUT COMPOSITE) skip: joystick/gamepad collection shares its HID interface with a keyboard or mouse" << std::endl);
				return DIENUM_CONTINUE;
			}
		}
		catch (...) {
			// Discovery or logging allocation failure leaves enumeration unchanged.
		}
		return g_original(instance, device, flags, remaining, context);
	}
}

void DirectInputComposite::Install() {
	const bool lp = GameVersion::IsLearnAndPlay();
	if (!lp && !GameVersion::IsSeptember2022()) return;
	const uintptr_t address = lp ? LnpSites::At(LnpSites::kDirectInputCallbackArgument)
		: GameVersion::Resolve(kCallSite);
	g_original = reinterpret_cast<Callback>(GameVersion::Resolve(kCallbackSite));
	std::vector<unsigned char> expected;
	if (!LnpSites::Expand(lp ? LnpSites::kDirectInputCallbackArgument.bytes
		: "68 40 1D C0 00 8D 96 8C 00 00 00 52 6A 00 50 8B 41 24 FF D0",
		static_cast<uint32_t>(LnpSites::Base()), expected) || expected.size() != 20) return;
	using namespace Framework::InstructionPatch;
	std::array<unsigned char, 20> bytes{};
	std::copy(expected.begin(), expected.end(), bytes.begin());
	auto replacement = bytes;
	const uintptr_t hook = reinterpret_cast<uintptr_t>(&Enumerate);
	memcpy(replacement.data() + 1, &hook, sizeof(hook));
	const VersionedPattern<20> pattern{ ExactPattern(bytes), ExactPattern(bytes) };
	const auto site = MakeSite("DirectInput callback argument", address, GameVersion::Current(), pattern, replacement);
	const auto captured = CaptureSites([](uintptr_t at, auto& original) {
		return MemUtil::TryRead(at, original);
	}, site);
	if (captured.failure != ValidationFailure::None) {
		LOG_WARNING("(DINPUT COMPOSITE) Callback argument mismatch; no changes made" << std::endl);
		return;
	}
	const auto& span = captured.sites.front();
	std::ostringstream originalBytes;
	for (unsigned char byte : span.original)
		originalBytes << std::hex << std::setfill('0') << std::setw(2) << static_cast<unsigned int>(byte) << ' ';
	LOG_INFO("(DINPUT COMPOSITE) Installing at 0x" << std::hex << address << std::dec
		<< " original=" << originalBytes.str() << std::endl);
	MemUtil::PreparedPatchRequest request;
	request.address = reinterpret_cast<void*>(address);
	request.kind = MemUtil::PreparedPatchKind::Bytes;
	request.expectedBytes = span.original;
	request.replacementBytes = span.replacement;
	if (!g_patch.Prepare({ &request, 1 }) || g_patch.Commit() != MemUtil::PatchResult::Installed) {
		g_patch.Report("DINPUT COMPOSITE");
		return;
	}
	LOG_INFO("(DINPUT COMPOSITE) Callback filter installed before input enumeration" << std::endl);
}
