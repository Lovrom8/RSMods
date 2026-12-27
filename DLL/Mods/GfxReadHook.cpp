#include "../stdafx.h"
#include "GfxReadHook.hpp"
#include "VerifiedSites.hpp"

#include <array>
#include <atomic>

namespace {
	// push ebp; mov ebp,esp; push esi; mov esi,ecx; cmp dword ptr [esi+8],0, the same on both builds.
	constexpr size_t kFileReadStolenBytes = 10;
	constexpr size_t kMaxCallbacks = 4;

	using FileReadFn = int(__thiscall*)(void* file, void* buffer, int length);
	using TellFn = int64_t(__thiscall*)(void*);
	using LengthFn = int(__thiscall*)(void*);
	using SeekFn = int(__thiscall*)(void*, int, int);

	uintptr_t g_fileReadTrampoline = 0;
	uintptr_t g_fileTell = 0;
	uintptr_t g_fileLength = 0;
	uintptr_t g_fileSeek = 0;
	bool g_installed = false;
	bool g_hasOpenAndSeek = false;

	std::array<std::atomic<GfxReadHook::Callback>, kMaxCallbacks> g_callbacks{};

	int __fastcall DispatchFileRead(void* file, void*, void* buffer, int length) {
		int result = reinterpret_cast<FileReadFn>(g_fileReadTrampoline)(file, buffer, length);
		if (result <= 0 || result > length)
			return result;

		for (auto& slot : g_callbacks) {
			const auto cb = slot.load(std::memory_order_acquire);
			if (!cb)
				continue;
			result = cb(file, buffer, length, result);
			if (result <= 0)
				return result;
		}
		return result;
	}
}

namespace GfxReadHook {
	bool Register(const char* tag, Callback callback, bool requireOpenAndSeek) {
		if (!callback)
			return false;

		if (!g_installed) {
			const bool supported = GameVersion::IsLearnAndPlay() || GameVersion::IsSeptember2022();
			if (!supported)
				return false;

			const uintptr_t fileRead = GameVersion::CheckedSite(tag, "GFX Read", SeptSites::kGfxRead, LnpSites::kGfxRead);
			const uintptr_t fileTell = GameVersion::CheckedSite(tag, "GFX Tell", SeptSites::kGfxTell, LnpSites::kGfxTell);
			const uintptr_t fileLength = GameVersion::CheckedSite(tag, "GFX Length", SeptSites::kGfxLength, LnpSites::kGfxLength);
			const uintptr_t fileOpenEx = GameVersion::CheckedSite(tag, "GFX OpenEx", SeptSites::kGfxOpenEx, LnpSites::kGfxOpenEx);
			const uintptr_t fileSeek = GameVersion::CheckedSite(tag, "GFX Seek", SeptSites::kGfxSeek, LnpSites::kGfxSeek);

			if (!fileRead || !fileTell || !fileLength)
				return false;
			if (requireOpenAndSeek && (!fileOpenEx || !fileSeek))
				return false;

			g_fileTell = fileTell;
			g_fileLength = fileLength;
			g_fileSeek = fileSeek;
			g_hasOpenAndSeek = (fileOpenEx != 0 && fileSeek != 0);

			g_fileReadTrampoline = reinterpret_cast<uintptr_t>(MemUtil::TrampHook(
				reinterpret_cast<PBYTE>(fileRead),
				reinterpret_cast<PBYTE>(&DispatchFileRead),
				kFileReadStolenBytes));
			if (!g_fileReadTrampoline) {
				LOG_WARNING("(" << tag << ") Shared GFX read hook could not be installed" << std::endl);
				return false;
			}
			g_installed = true;
		}

		if (requireOpenAndSeek && !g_hasOpenAndSeek)
			return false;

		for (auto& slot : g_callbacks) {
			const auto existing = slot.load(std::memory_order_relaxed);
			if (existing == callback)
				return true;
			if (existing == nullptr) {
				slot.store(callback, std::memory_order_release);
				return true;
			}
		}
		return false;
	}

	int OriginalRead(void* file, void* buffer, int length) {
		return reinterpret_cast<FileReadFn>(g_fileReadTrampoline)(file, buffer, length);
	}

	int64_t Tell(void* file) {
		return reinterpret_cast<TellFn>(g_fileTell)(file);
	}

	int Length(void* file) {
		return reinterpret_cast<LengthFn>(g_fileLength)(file);
	}

	int Seek(void* file, int offset, int origin) {
		return reinterpret_cast<SeekFn>(g_fileSeek)(file, offset, origin);
	}
}
