#include "../stdafx.h"
#include "TitleFade.hpp"
#include "TitleFadeBytes.hpp"
#include "GfxReadHook.hpp"
#include "UltrafastLoadMod.hpp"

#include <atomic>

namespace {
	constexpr uintptr_t kFileNameOffset = 0x0C;
	constexpr char kTitleFileToken[] = "titlescreen";
	constexpr char kMainMenuFileToken[] = "\\mainmenu.gfx";
	std::atomic<unsigned int> g_patchedMask = 0;
	std::atomic<unsigned int> g_mainMenuPatchedMask = 0;
	std::atomic<unsigned int> g_titleOutPatchedMask = 0;
	std::atomic<bool> g_mainMenuDone = false;
	std::atomic<bool> g_loggedMainMenuReload = false;
	std::atomic<bool> g_loggedPositionLost = false;


	unsigned char LowerAscii(unsigned char value) {
		return value >= 'A' && value <= 'Z' ? static_cast<unsigned char>(value + ('a' - 'A')) : value;
	}

	bool NameContains(uintptr_t file, const char* token, size_t tokenLength) {
		const uintptr_t name = file + kFileNameOffset;
		uintptr_t heap = 0, end = 0, storageEnd = 0;
		if (!MemUtil::TryRead(name, heap) || !MemUtil::TryRead(name + 0x10, end)
			|| !MemUtil::TryRead(name + 0x14, storageEnd))
			return false;

		const uintptr_t data = storageEnd == name + 0x10 ? name : heap;
		if (!data || end < data || end - data > 1024)
			return false;

		__try {
			const size_t length = static_cast<size_t>(end - data);
			const auto* path = reinterpret_cast<const unsigned char*>(data);
			for (size_t offset = 0; offset + tokenLength <= length; ++offset) {
				bool match = true;
				for (size_t i = 0; i < tokenLength && match; ++i)
					match = LowerAscii(path[offset + i]) == static_cast<unsigned char>(token[i]);
				if (match)
					return true;
			}
			return false;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	const GfxDurationBytes::Site* MovieSite(uintptr_t file) {
		if (NameContains(file, kTitleFileToken, sizeof(kTitleFileToken) - 1))
			return &TitleFadeBytes::kSite;
		if (NameContains(file, kMainMenuFileToken, sizeof(kMainMenuFileToken) - 1))
			return &MainMenuFadeBytes::kSite;
		return nullptr;
	}

	bool ReadPosition(void* file, const GfxDurationBytes::Site& site, int64_t& position) {
		__try {
			if (GfxReadHook::Length(file) != static_cast<int>(site.fileSize))
				return false;
			position = GfxReadHook::Tell(file);
			return position >= 0 && position <= site.fileSize;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	enum class SourceActionResult { Read, Unavailable, PositionLost };

	SourceActionResult ReadSourceAction(void* file, const GfxDurationBytes::Site& site, int64_t end,
		std::array<unsigned char, GfxDurationBytes::kActionSize>& action) {
		bool read = false, restored = false;
		__try {
			if (GfxReadHook::Tell(file) != end)
				return SourceActionResult::PositionLost;
			__try {
				if (GfxReadHook::Seek(file, static_cast<int>(site.actionOffset), 0) == 1
					&& GfxReadHook::Tell(file) == site.actionOffset) {
					read = GfxReadHook::OriginalRead(file,
						action.data(), static_cast<int>(action.size())) == static_cast<int>(action.size());
				}
			}
			__finally {
				restored = GfxReadHook::Seek(file, static_cast<int>(end), 0) == 1
					&& GfxReadHook::Tell(file) == end;
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			read = false;
		}
		if (!restored)
			return SourceActionResult::PositionLost;
		return read ? SourceActionResult::Read : SourceActionResult::Unavailable;
	}



	int OnGfxRead(void* file, void* buffer, int /*length*/, int result) {
		const GfxDurationBytes::Site* site = MovieSite(reinterpret_cast<uintptr_t>(file));
		const bool titleFile = site == &TitleFadeBytes::kSite;
		const bool mainMenuFile = site == &MainMenuFadeBytes::kSite;
		int64_t endPos = -1;
		const bool positioned = site && ReadPosition(file, *site, endPos) && endPos >= result;
		const int64_t start = positioned ? (endPos - result) : -1;

		if (!positioned || start + result > site->fileSize)
			return result;
		if (mainMenuFile && g_mainMenuDone.load()) {
			if (start < site->DurationOffset() + GfxDurationBytes::kDurationSize && start + result > site->DurationOffset()
				&& !g_loggedMainMenuReload.exchange(true))
				LOG_INFO("(MENU FADE) mainmenu.gfx read again; this and later loads keep the stock button fade" << std::endl);
			return result;
		}
		const GfxDurationBytes::Site* sites[2] = { site, titleFile ? &TitleOutBytes::kSite : nullptr };
		for (const GfxDurationBytes::Site* current : sites) {
			if (!current || start >= current->DurationOffset() + GfxDurationBytes::kDurationSize
				|| start + result <= current->DurationOffset())
				continue;
			std::array<unsigned char, GfxDurationBytes::kActionSize> action{};
			const auto source = ReadSourceAction(file, *current, start + result, action);
			if (source == SourceActionResult::PositionLost) {
				if (!g_loggedPositionLost.exchange(true)) {
					LOG_ERROR("(TITLE FADE) Stream position lost while validating source action; expected "
						<< start + result << "; returning native read failure" << std::endl);
				}
				return 0;
			}
			if (source != SourceActionResult::Read
				|| !GfxDurationBytes::PatchFragment(*current, { static_cast<unsigned char*>(buffer), static_cast<size_t>(result) },
					static_cast<uint32_t>(start), action))
				continue;
			const unsigned int bits = GfxDurationBytes::DurationMask(*current,
				static_cast<uint32_t>(start), static_cast<size_t>(result));
			const bool titleOut = current == &TitleOutBytes::kSite;
			std::atomic<unsigned int>& patched = mainMenuFile ? g_mainMenuPatchedMask : titleOut ? g_titleOutPatchedMask : g_patchedMask;
			const unsigned int mask = patched.fetch_or(bits) | bits;
			if (mask != GfxDurationBytes::kDurationFullMask)
				continue;
			patched.store(0);
			if (mainMenuFile) {
				g_mainMenuDone.store(true);
				LOG_INFO("(MENU FADE) Patched the first main menu's button fade, 0.2 s to 0.001 s, at file offset 0x1260C"
					<< " after validating the full source action; later loads stay stock" << std::endl);
			}
			else if (titleOut) {
				LOG_INFO("(TITLE FADE) Patched the title's out tween, 1 s to 0.001 s, at file offset 0x12463"
					<< " after validating the full source action; its onComplete retained" << std::endl);
			}
			else {
				LOG_INFO("(TITLE FADE) Patched duration at file offset 0x12258 after validating the full source action"
					<< "; original onComplete retained" << std::endl);
			}
		}
		return result;
	}
}

void TitleFade::Install() {
	if (!UltrafastLoad::Enabled())
		return;
	const bool supported = GameVersion::IsLearnAndPlay() || GameVersion::IsSeptember2022();
	if (!supported) {
		LOG_INFO("(TITLE FADE) Disabled on this build" << std::endl);
		return;
	}
	if (!GfxReadHook::Register("TITLE FADE", &OnGfxRead, true)) {
		MemUtil::FailBootPatchBundle();
		return;
	}
	LOG_INFO("(TITLE FADE) GFX read hook installed; validating source action for chunked reads" << std::endl);
}