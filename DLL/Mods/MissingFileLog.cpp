#include "../stdafx.h"
#include "MissingFileLog.hpp"
#include "BootIntro.hpp"
#include "../LnpSiteCheck.hpp"

#include <atomic>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>

namespace {
	// Every archive and loose-file open goes through this one function. A file the game expects that is not there
	// at the moment it asks (an archive not mounted yet, a broken or replaced psarc) otherwise fails silently.
	uintptr_t vfsOpen = 0;
	constexpr unsigned char vfsOpenExpected[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x74 };

	using OpenFn = bool(__fastcall*)(void* fileSystem, void* edx, const char* path, void* out);
	OpenFn openOriginal = nullptr;

	// Misses a stock install has on every run. Checked against the shipped archives; none of them are a problem.
	enum class Match { Prefix, Contains, Suffix };
	struct ExpectedMiss {
		Match match;
		std::string_view pattern;
		std::string_view reason;
	};
	constexpr ExpectedMiss kExpectedMisses[] = {
		{ Match::Prefix,   "patchupdate/",                   "patch probes; no patch files are shipped" },
		{ Match::Contains, "/english(us)/",                  "language-specific sound banks; the shared copy is used instead" },
		{ Match::Contains, "shaders/generated/",             "shader caches; compiled and written at runtime" },
		{ Match::Prefix,   "cache5.0z",                      "cache chunk that the shipped cache.psarc does not contain" },
		{ Match::Suffix,   "\\rocksmith2014\\metadata",      "optional loose folder beside the executable" },
		{ Match::Suffix,   "\\gfxassets\\libs\\button_square_90pc.png.dds",      "asked for early in every stock boot; only static.psarc has it" },
		{ Match::Suffix,   "\\gfxassets\\libs\\button_square_down_90pc.png.dds", "asked for early in every stock boot; only static.psarc has it" },
	};

	bool IsExpected(std::string_view path) {
		for (const ExpectedMiss& miss : kExpectedMisses) {
			switch (miss.match) {
			case Match::Prefix:
				if (path.substr(0, miss.pattern.size()) == miss.pattern) return true;
				break;
			case Match::Contains:
				if (path.find(miss.pattern) != std::string_view::npos) return true;
				break;
			case Match::Suffix:
				if (path.size() >= miss.pattern.size() && path.substr(path.size() - miss.pattern.size()) == miss.pattern) return true;
				break;
			}
		}
		return false;
	}

	std::atomic<DWORD> gameThread{ 0 };
	constexpr size_t maxLoggedPaths = 200;
	constexpr USHORT callerFrames = 8;
	std::mutex loggedLock;
	std::unordered_set<std::string> loggedPaths;

	std::string Lowered(const char* path) {
		std::string name(path, strnlen(path, 260));
		for (char& c : name)
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
		return name;
	}

	// Callers as offsets into the game executable, so the same line reads the same on a relocated build.
	HMODULE ModuleOf(uintptr_t address) {
		HMODULE module = nullptr;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCSTR>(address), &module);
		return module;
	}

	std::string Callers() {
		void* frames[16]{};
		const USHORT count = RtlCaptureStackBackTrace(0, 16, frames, nullptr);
		const HMODULE self = ModuleOf(reinterpret_cast<uintptr_t>(&Callers));
		const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));
		std::ostringstream out;
		out << std::hex;
		USHORT written = 0;
		for (USHORT i = 0; i < count && written < callerFrames; ++i) {
			const uintptr_t address = reinterpret_cast<uintptr_t>(frames[i]);
			const HMODULE module = ModuleOf(address);
			if (module == self)
				continue; // this logger and the hook itself
			out << (written++ ? " < " : "");
			if (reinterpret_cast<uintptr_t>(module) == base)
				out << "+0x" << (address - base);
			else
				out << "0x" << address;
		}
		return out.str();
	}

	void NoteMissing(const char* path) {
		if (!path || MemUtil::IsBadReadPtr(path))
			return;
		const std::string name = Lowered(path);
		if (IsExpected(name))
			return;
		{
			std::lock_guard<std::mutex> guard(loggedLock);
			if (loggedPaths.size() >= maxLoggedPaths || !loggedPaths.insert(name).second)
				return;
		}
		const DWORD thread = GetCurrentThreadId();
		const DWORD main = gameThread.load(std::memory_order_relaxed);
		std::ostringstream where;
		where << (main == 0 ? "thread " + std::to_string(thread) : thread == main ? std::string("main") : std::string("worker"));
		int phase = 0, packageStep = 0;
		if (BootIntro::BootProgress(phase, packageStep))
			where << ", boot phase " << phase << " step " << packageStep;
		LOG_INFO("(VFS) File not found: " << std::string(path, strnlen(path, 260)) << " [" << where.str() << "] from Rocksmith2014.exe"
			<< Callers() << std::endl);
	}

	bool __fastcall OpenHook(void* fileSystem, void* edx, const char* path, void* out) {
		const bool opened = openOriginal(fileSystem, edx, path, out);
		if (!opened)
			NoteMissing(path);
		return opened;
	}
}

void MissingFileLog::NoteGameThread() {
	DWORD expected = 0;
	gameThread.compare_exchange_strong(expected, GetCurrentThreadId(), std::memory_order_relaxed);
}

void MissingFileLog::Install() {
	if (GameVersion::IsLearnAndPlay())
		vfsOpen = LnpSites::Matches(LnpSites::kVfsOpen) ? LnpSites::At(LnpSites::kVfsOpen) : 0;
	else if (GameVersion::IsSeptember2022())
		vfsOpen = GameVersion::CheckedSite("VFS", { "file open", 0x0089DA50, 0 }, vfsOpenExpected, nullptr, sizeof(vfsOpenExpected));
	if (!vfsOpen) {
		LOG_INFO("(VFS) Missing-file logging not available on this build" << std::endl);
		return;
	}
	openOriginal = reinterpret_cast<OpenFn>(MemUtil::TrampHook(reinterpret_cast<PBYTE>(vfsOpen),
		reinterpret_cast<PBYTE>(&OpenHook), sizeof(vfsOpenExpected)));
	if (!openOriginal)
		LOG_WARNING("(VFS) Missing-file logging could not be installed" << std::endl);
}
