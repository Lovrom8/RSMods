#include "stdafx.h"
#include "GameSoundDevices.hpp"

#include "Framework/PluginHost.hpp"
#include "LnpSiteCheck.hpp"

#include <array>
#include <cstring>
#include <mmdeviceapi.h>
#include <psapi.h>

namespace {
	using CreateInstance = HRESULT(STDMETHODCALLTYPE*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

	// The game's copy protection made `call [CoCreateInstance]` a call to a stub of its own and a filler byte, which the stub
	// skips. The two are replaced together, so nothing ever returns to the filler.
	constexpr std::size_t kCallSize = 6;
	constexpr LnpSites::Span kSteamCall = { 0xA75278, "E8 C2 23 57 00 96" };

	// What the game's call went to: Windows' function, or RS_ASIO's.
	CreateInstance g_create = &CoCreateInstance;

	HRESULT STDMETHODCALLTYPE CreateForGame(REFCLSID wanted, LPUNKNOWN outer, DWORD context, REFIID as, LPVOID* object) {
		const HRESULT result = g_create(wanted, outer, context, as, object);
		const bool isEnumerator = IsEqualCLSID(wanted, __uuidof(MMDeviceEnumerator)) && IsEqualIID(as, __uuidof(IMMDeviceEnumerator));
		if (FAILED(result) || !isEnumerator || !object || !*object)
			return result;

		if (void* replacement = Framework::PluginHost::DevicesInPlaceOf(*object)) {
			static_cast<IUnknown*>(*object)->Release();
			*object = replacement;
		}
		return result;
	}

	// RS_ASIO replaces the same call with `call <its function>; nop`. Null when the bytes at `site` aren't that.
	CreateInstance RsAsioFunctionAt(const std::uint8_t* site) {
		MODULEINFO rsAsio{};
		const HMODULE module = GetModuleHandleW(L"RS_ASIO.dll");
		if (!module || !GetModuleInformation(GetCurrentProcess(), module, &rsAsio, sizeof(rsAsio)))
			return nullptr;

		const bool isCall = site[0] == 0xE8 && site[5] == 0x90;
		std::int32_t distance = 0;
		memcpy(&distance, site + 1, sizeof(distance));
		const std::uintptr_t target = reinterpret_cast<std::uintptr_t>(site) + 5 + distance;

		const auto start = reinterpret_cast<std::uintptr_t>(rsAsio.lpBaseOfDll);
		const bool insideRsAsio = target >= start && target - start < rsAsio.SizeOfImage;
		return isCall && insideRsAsio ? reinterpret_cast<CreateInstance>(target) : nullptr;
	}

	std::array<std::uint8_t, kCallSize> CallTo(CreateInstance function, std::uintptr_t site) {
		const auto distance = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(function) - (site + 5));
		std::array<std::uint8_t, kCallSize> call{ 0xE8, 0, 0, 0, 0, 0x90 };
		memcpy(&call[1], &distance, sizeof(distance));
		return call;
	}

	bool TakeOverCall() {
		const bool known = GameVersion::IsSeptember2022() || GameVersion::IsLearnAndPlay();
		if (!known)
			return false;

		const LnpSites::Span& span = GameVersion::IsLearnAndPlay() ? LnpSites::kSoundDeviceList : kSteamCall;
		const std::uintptr_t site = LnpSites::At(span);
		std::array<std::uint8_t, kCallSize> current{};
		if (!MemUtil::TryReadBytes(site, current.data(), current.size())) {
			LOG_WARNING("(SOUND DEVICES) The game's call can't be read; plugins can't replace the devices" << std::endl);
			return false;
		}

		if (!LnpSites::Matches(span)) {
			const CreateInstance rsAsio = RsAsioFunctionAt(reinterpret_cast<const std::uint8_t*>(site));
			if (!rsAsio) {
				LOG_WARNING("(SOUND DEVICES) Something else has changed the game's call; plugins can't replace the devices" << std::endl);
				return false;
			}
			g_create = rsAsio;
		}

		const auto replacement = CallTo(&CreateForGame, site);
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(site);
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = current;
		request.replacementBytes = replacement;
		request.length = kCallSize;

		// Never freed, and never put back: without a plugin the call does what it did.
		auto* patches = new MemUtil::PreparedPatchSet();
		if (!patches->Prepare({ &request, 1 }) || patches->Commit() != MemUtil::PatchResult::Installed) {
			patches->Report("Sound device list");
			return false;
		}

		LOG_INFO("(SOUND DEVICES) Plugins can replace the sound devices" << (g_create == &CoCreateInstance ? "" : ", on top of RS_ASIO")
			<< std::endl);
		return true;
	}
}

bool GameSoundDevices::Install() {
	static const bool taken = TakeOverCall();
	return taken;
}
