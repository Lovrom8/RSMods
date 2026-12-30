#include "../stdafx.h"
#include "TitleFade.hpp"
#include "MenuSpeedBytes.hpp"
#include "MenuSpeedMod.hpp"
#include "TitleFadeBytes.hpp"
#include "UltrafastLoadMod.hpp"
#include "../GameReads/EngineStringReads.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <string_view>

namespace {
	uintptr_t kFileOpenEx = 0;
	uintptr_t kFileRead = 0;
	// push ebp; mov ebp,esp; push esi; mov esi,ecx; cmp dword ptr [esi+8],0, the same on both builds.
	constexpr size_t kFileReadStolenBytes = 10;
	constexpr uintptr_t kFileNameOffset = 0x0C;
	constexpr size_t kMaxFileName = 1024;
	constexpr char kTitleFileToken[] = "titlescreen";
	constexpr char kMainMenuFileToken[] = "\\mainmenu.gfx";
	using FileReadFn = int(__thiscall*)(void* file, void* buffer, int length);
	using TellFn = int64_t(__thiscall*)(void*);
	using LengthFn = int(__thiscall*)(void*);
	using SeekFn = int(__thiscall*)(void*, int, int);
	uintptr_t g_fileTell = 0, g_fileLength = 0, g_fileSeek = 0;
	uintptr_t g_fileReadTrampoline = 0;
	std::atomic<unsigned int> g_patchedMask = 0;
	std::atomic<unsigned int> g_mainMenuPatchedMask = 0;
	std::atomic<unsigned int> g_titleOutPatchedMask = 0;
	std::atomic<bool> g_mainMenuDone = false;
	std::atomic<bool> g_loggedMainMenuReload = false;
	std::atomic<bool> g_loggedPositionLost = false;
	std::atomic<bool> g_loggedMenuSpeed = false;
	// The hook is shared with Menu Speed, so the fades have their own switch.
	bool g_fades = false;
	int g_menuSpeed = 1;


	unsigned char LowerAscii(unsigned char value) {
		return value >= 'A' && value <= 'Z' ? static_cast<unsigned char>(value + ('a' - 'A')) : value;
	}

	// The token is lowercase.
	bool NameContains(uintptr_t file, std::string_view token) {
		std::array<char, kMaxFileName + 1> buffer;
		const auto name = EngineStringReads::Read(MemUtil::LiveMemory(), file + kFileNameOffset, buffer);
		if (!name)
			return false;

		const auto matches = [](char character, char wanted) {
			return LowerAscii(static_cast<unsigned char>(character)) == static_cast<unsigned char>(wanted);
		};
		return std::search(name->begin(), name->end(), token.begin(), token.end(), matches) != name->end();
	}

	const GfxDurationBytes::Site* MovieSite(uintptr_t file) {
		if (!g_fades)
			return nullptr;
		if (NameContains(file, kTitleFileToken))
			return &TitleFadeBytes::kSite;
		if (NameContains(file, kMainMenuFileToken))
			return &MainMenuFadeBytes::kSite;
		return nullptr;
	}

	bool ReadPosition(void* file, const GfxDurationBytes::Site& site, int64_t& position) {
		__try {
			if (reinterpret_cast<LengthFn>(g_fileLength)(file) != static_cast<int>(site.fileSize))
				return false;
			position = reinterpret_cast<TellFn>(g_fileTell)(file);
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
			if (reinterpret_cast<TellFn>(g_fileTell)(file) != end)
				return SourceActionResult::PositionLost;
			__try {
				if (reinterpret_cast<SeekFn>(g_fileSeek)(file, static_cast<int>(site.actionOffset), 0) == 1
					&& reinterpret_cast<TellFn>(g_fileTell)(file) == site.actionOffset) {
					read = reinterpret_cast<FileReadFn>(g_fileReadTrampoline)(file,
						action.data(), static_cast<int>(action.size())) == static_cast<int>(action.size());
				}
			}
			__finally {
				restored = reinterpret_cast<SeekFn>(g_fileSeek)(file, static_cast<int>(end), 0) == 1
					&& reinterpret_cast<TellFn>(g_fileTell)(file) == end;
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			read = false;
		}
		if (!restored)
			return SourceActionResult::PositionLost;
		return read ? SourceActionResult::Read : SourceActionResult::Unavailable;
	}



	int ReadWithFades(void* file, void* buffer, int length) {
		const GfxDurationBytes::Site* site = MovieSite(reinterpret_cast<uintptr_t>(file));
		const bool titleFile = site == &TitleFadeBytes::kSite;
		const bool mainMenuFile = site == &MainMenuFadeBytes::kSite;
		int64_t start = -1;
		const bool positioned = site && ReadPosition(file, *site, start);
		const int result = reinterpret_cast<FileReadFn>(g_fileReadTrampoline)(file, buffer, length);
		if (result <= 0 || result > length)
			return result;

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

	const MenuSpeedBytes::Movie* MenuMovie(uintptr_t file) {
		if (g_menuSpeed <= 1)
			return nullptr;

		std::array<char, kMaxFileName + 1> buffer;
		const auto name = EngineStringReads::Read(MemUtil::LiveMemory(), file + kFileNameOffset, buffer);
		return name ? MenuSpeedBytes::Find(std::string_view(name->data(), name->size())) : nullptr;
	}

	// Scales whatever part of the movie's three tween clocks this read returned.
	int __fastcall FileRead(void* file, void*, void* buffer, int length) {
		const MenuSpeedBytes::Movie* movie = MenuMovie(reinterpret_cast<uintptr_t>(file));
		int64_t start = -1;
		const bool positioned = movie && ReadPosition(file, MenuSpeedBytes::Site(*movie, 0, 1), start);
		const int result = ReadWithFades(file, buffer, length);
		if (!positioned || result <= 0 || result > length || start + result > movie->fileSize)
			return result;

		for (size_t clock = 0; clock < movie->clocks.size(); ++clock) {
			const GfxDurationBytes::Site site = MenuSpeedBytes::Site(*movie, clock, g_menuSpeed);
			if (!GfxDurationBytes::DurationMask(site, static_cast<uint32_t>(start), static_cast<size_t>(result)))
				continue;

			std::array<unsigned char, GfxDurationBytes::kActionSize> action{};
			const auto source = ReadSourceAction(file, site, start + result, action);
			if (source == SourceActionResult::PositionLost) {
				if (!g_loggedPositionLost.exchange(true))
					LOG_ERROR("(MENU SPEED) Stream position lost; returning native read failure" << std::endl);
				return 0;
			}

			if (source == SourceActionResult::Read
				&& GfxDurationBytes::PatchFragment(site, { static_cast<unsigned char*>(buffer), static_cast<size_t>(result) },
					static_cast<uint32_t>(start), action)
				&& !g_loggedMenuSpeed.exchange(true))
				LOG_INFO("(MENU SPEED) Menu animations run at " << g_menuSpeed << "x" << std::endl);
		}

		return result;
	}
}

void TitleFade::Install() {
	g_fades = UltrafastLoad::Enabled();
	g_menuSpeed = MenuSpeed::Factor();
	if (!g_fades && g_menuSpeed <= 1)
        return;
    const bool supported = GameVersion::IsLearnAndPlay() || GameVersion::IsSeptember2022();
    if (!supported) {
        LOG_INFO("(TITLE FADE) Disabled on this build" << std::endl);
        return;
    }
    kFileOpenEx = GameVersion::CheckedSite("TITLE FADE", "GFX OpenEx", SeptSites::kGfxOpenEx, LnpSites::kGfxOpenEx);
    kFileRead = GameVersion::CheckedSite("TITLE FADE", "GFX Read", SeptSites::kGfxRead, LnpSites::kGfxRead);
    g_fileTell = GameVersion::CheckedSite("TITLE FADE", "GFX Tell", SeptSites::kGfxTell, LnpSites::kGfxTell);
    g_fileLength = GameVersion::CheckedSite("TITLE FADE", "GFX Length", SeptSites::kGfxLength, LnpSites::kGfxLength);
    g_fileSeek = GameVersion::CheckedSite("TITLE FADE", "GFX Seek", SeptSites::kGfxSeek, LnpSites::kGfxSeek);
    const bool allFound = kFileOpenEx && kFileRead && g_fileTell && g_fileLength && g_fileSeek;
    if (!allFound) {
        MemUtil::FailBootPatchBundle();
        return;
    }

	const auto readHook = MemUtil::InstallHook(kFileRead, &FileRead, kFileReadStolenBytes, g_fileReadTrampoline);
	if (readHook != MemUtil::PatchResult::Installed) {
		LOG_WARNING("(TITLE FADE) GFX read hook could not be installed" << std::endl);
		return;
	}
	LOG_INFO("(TITLE FADE) GFX read hook installed; validating source action for chunked reads" << std::endl);
}
