// MemUtil's page protection, patch transactions and thread exclusion, with the Win32 calls it makes replaced
// by counting and failure-injecting stand-ins. The old standalone program took a mode from its command line;
// each mode is a suite of its own here, named ...Isolated, so it runs in a fresh process as before: host
// detection and the syscall lookups are cached in function-local statics, and the thread cases count and
// suspend every thread in the process.
//
// This file textually includes MemUtil.cpp, Offsets.cpp, GameState.cpp, SongTuning.cpp, GameDumps.cpp and
// SongTimer.cpp and defines the SettingEdits, Settings, GameVersion::Current and VersioningStruct functions they
// call, so it owns those symbols: no other case and nothing in FrameworkLib may define them.
#if defined(_WIN32)
#if defined(_M_IX86)

#include "stdafx.h"
#include <new.h>
#include <new>
#include <stdexcept>
#include <utility>
#include <TlHelp32.h>
#include "DesktopModeRestore.hpp"
#include "SettingEdits.hpp"
#include "SongSession.hpp"
#include "Mods/MissedNoteDotsChart.hpp"
#include "Mods/InputGainMod.hpp"
#include "Mods/GuitarSpeak.hpp"
#include "Mods/MidiMod.hpp"
#include "Mods/ToneBankQueue.hpp"

namespace {
	std::atomic<bool> g_countingAllocations{ false };
	std::atomic<unsigned int> g_allocationCount{ 0 };

	// The CRT's own operator new, plus a count while a case asks for one. Only the Isolated suite below
	// sets g_countingAllocations, so every other case in this executable allocates exactly as without it.
	void* CountedAllocation(std::size_t size) {
		if (g_countingAllocations.load(std::memory_order_relaxed))
			g_allocationCount.fetch_add(1, std::memory_order_relaxed);

		for (;;) {
			if (void* allocation = std::malloc(size))
				return allocation;
			if (_callnewh(size) == 0)
				throw std::bad_alloc();
		}
	}
}

// Replacing the global operator new is link-wide; it stays a plain malloc unless counting is switched on.
void* operator new(std::size_t size) {
	return CountedAllocation(size);
}

void* operator new[](std::size_t size) {
	return CountedAllocation(size);
}

void operator delete(void* allocation) noexcept {
	std::free(allocation);
}

void operator delete[](void* allocation) noexcept {
	std::free(allocation);
}

void operator delete(void* allocation, std::size_t) noexcept {
	std::free(allocation);
}

void operator delete[](void* allocation, std::size_t) noexcept {
	std::free(allocation);
}

namespace SettingEdits {
	unsigned int writes = 0;
	std::string saved;
	void Apply(Edit edit) {
		++writes;
		saved = edit.value;
	}
}

static VersionType testVersion = VersionType::RemasteredSeptember2022;
template <> uintptr_t& VersioningStruct<uintptr_t>::Get() {
	return myVersions.at(static_cast<size_t>(testVersion));
}
template <> uintptr_t VersioningStruct<uintptr_t>::GetValue() { return Get(); }
#include "Offsets.cpp"
#include "GameState.cpp"
#include "SongTuning.cpp"
#include "GameDumps.cpp"
#include "SongTimer.cpp"

Framework::GameVersion::Build GameVersion::Current() {
	using Framework::GameVersion::Build;
	return testVersion == VersionType::LPDecember2024 ? Build::LearnAndPlayDec2024 : Build::September2022;
}

namespace Settings {
	bool IsOn(const std::string&) { return false; }
	int GetModSetting(const std::string&) { return 0; }
	std::string ReturnSettingValue(const std::string&) { return {}; }
}

// SongTuning.cpp asks ERMode for RSXR's string count; no RSXR is present here.
namespace ERMode {
	int GetRsxrPlayerStringCount(int) noexcept { return 0; }
}

namespace {
	const char* g_wineExport = "wine_get_build_id";
	const char* g_hostName = nullptr;
	const char* g_override = "auto";
	const char* g_savedHost = "";
	bool g_unresolveSyscalls = false;
	// Stands in for ntdll's NtProtectVirtualMemory when set.
	BYTE* g_protectStub = nullptr;
	void __cdecl TestHostVersion(const char** name, const char** release) {
		*name = g_hostName;
		*release = "test";
	}
	struct TestIni {
		void LoadFile(const wchar_t*) {}
		const char* GetValue(const char*, const char* key, const char* fallback) {
			(void)fallback;
			return strcmp(key, "HostOverride") == 0 ? g_override : g_savedHost;
		}
	};
	unsigned int g_protectCalls = 0;
	unsigned int g_openCalls = 0;
	unsigned int g_restoreCalls = 0;
	unsigned int g_queryCalls = 0;
	unsigned int g_failCall = 0;
	unsigned int g_failFrom = 0;
	bool g_failFlush = false;
	void* g_failFlushAddress = nullptr;
	unsigned int g_flushCalls = 0;
	unsigned int g_failFlushCall = 0;
	unsigned int g_failFlushFrom = 0;
	void* g_armRestoreFailureAddress = nullptr;
	void* g_failRestoreAddress = nullptr;
	bool g_slowCall = false;
	bool g_failQuery = false;
	int __cdecl Replacement() { return 7; }
	int __cdecl TestCallOriginal() { return 42; }
	std::vector<BYTE> MakeTestPe32() {
		std::vector<BYTE> image(0x400);
		IMAGE_DOS_HEADER dos{};
		dos.e_magic = IMAGE_DOS_SIGNATURE;
		dos.e_lfanew = 0x80;
		memcpy(image.data(), &dos, sizeof(dos));
		const DWORD signature = IMAGE_NT_SIGNATURE;
		memcpy(image.data() + dos.e_lfanew, &signature, sizeof(signature));
		IMAGE_FILE_HEADER fileHeader{};
		fileHeader.Machine = IMAGE_FILE_MACHINE_I386;
		fileHeader.NumberOfSections = 1;
		fileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
		memcpy(image.data() + dos.e_lfanew + sizeof(signature), &fileHeader, sizeof(fileHeader));
		IMAGE_OPTIONAL_HEADER32 optional{};
		optional.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
		optional.SizeOfImage = 0x2000;
		optional.SizeOfHeaders = 0x200;
		optional.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
		optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT] = { 0x1000, sizeof(IMAGE_EXPORT_DIRECTORY) };
		const size_t optionalOffset = dos.e_lfanew + sizeof(signature) + sizeof(fileHeader);
		memcpy(image.data() + optionalOffset, &optional, sizeof(optional));
		IMAGE_SECTION_HEADER section{};
		section.Misc.VirtualSize = 0x200;
		section.VirtualAddress = 0x1000;
		section.SizeOfRawData = 0x200;
		section.PointerToRawData = 0x200;
		const size_t sectionOffset = optionalOffset + sizeof(optional);
		memcpy(image.data() + sectionOffset, &section, sizeof(section));
		IMAGE_EXPORT_DIRECTORY exports{};
		exports.NumberOfFunctions = 1;
		exports.NumberOfNames = 1;
		exports.AddressOfNames = 0x1028;
		exports.AddressOfNameOrdinals = 0x102C;
		exports.AddressOfFunctions = 0x102E;
		memcpy(image.data() + 0x200, &exports, sizeof(exports));
		const DWORD nameRva = 0x1040;
		const WORD ordinal = 0;
		const DWORD functionRva = 0x1038;
		memcpy(image.data() + 0x228, &nameRva, sizeof(nameRva));
		memcpy(image.data() + 0x22C, &ordinal, sizeof(ordinal));
		memcpy(image.data() + 0x22E, &functionRva, sizeof(functionRva));
		image[0x238] = 0xB8;
		const uint32_t number = 0x12345678;
		memcpy(image.data() + 0x239, &number, sizeof(number));
		memcpy(image.data() + 0x240, "NtProtectVirtualMemory", sizeof("NtProtectVirtualMemory"));
		return image;
	}

	FARPROC WINAPI TestGetProcAddress(HMODULE module, LPCSTR name) {
		if (g_unresolveSyscalls
			&& (strcmp(name, "NtProtectVirtualMemory") == 0 || strcmp(name, "NtQueryVirtualMemory") == 0))
			return nullptr;
		if (g_protectStub && strcmp(name, "NtProtectVirtualMemory") == 0)
			return reinterpret_cast<FARPROC>(g_protectStub);
		if (strcmp(name, "wine_get_host_version") == 0 && strcmp(name, g_wineExport) == 0)
			return reinterpret_cast<FARPROC>(&TestHostVersion);
		if (strncmp(name, "wine_", 5) == 0)
			return strcmp(name, g_wineExport) == 0 ? reinterpret_cast<FARPROC>(1) : nullptr;
		return GetProcAddress(module, name);
	}
	UINT WINAPI TestGetSystemDirectoryA(LPSTR buffer, UINT size) {
		if (g_unresolveSyscalls) {
			SetLastError(ERROR_PATH_NOT_FOUND);
			return 0;
		}
		return GetSystemDirectoryA(buffer, size);
	}
	SIZE_T WINAPI TestVirtualQuery(LPCVOID address, PMEMORY_BASIC_INFORMATION info, SIZE_T size) {
		++g_queryCalls;
		if (g_failQuery) {
			SetLastError(ERROR_ACCESS_DENIED);
			return 0;
		}
		return VirtualQuery(address, info, size);
	}
	BOOL WINAPI TestVirtualProtect(LPVOID address, SIZE_T size, DWORD protection, PDWORD old) {
		++g_protectCalls;
		if (protection == PAGE_EXECUTE_READWRITE)
			++g_openCalls;
		else
			++g_restoreCalls;
		if (g_slowCall) {
			g_slowCall = false;
			Sleep(60);
		}
		if ((address == g_failRestoreAddress && protection == PAGE_READWRITE)
			|| g_protectCalls == g_failCall || (g_failFrom && g_protectCalls >= g_failFrom)) {
			SetLastError(ERROR_ACCESS_DENIED);
			return FALSE;
		}
		return VirtualProtect(address, size, protection, old);
	}
	BOOL WINAPI TestFlushInstructionCache(HANDLE process, LPCVOID address, SIZE_T size) {
		++g_flushCalls;
		if ((g_failFlush && (!g_failFlushAddress || address == g_failFlushAddress))
			|| g_flushCalls == g_failFlushCall || (g_failFlushFrom && g_flushCalls >= g_failFlushFrom))
			return FALSE;
		if (address == g_armRestoreFailureAddress) {
			g_failRestoreAddress = g_armRestoreFailureAddress;
			g_armRestoreFailureAddress = nullptr;
		}
		return FlushInstructionCache(process, address, size);
	}
	// A thread the Toolhelp snapshot leaves out, as it does 64-bit worker threads in a 32-bit process.
	DWORD g_unlistedThreadId = 0;
	BOOL WINAPI TestThread32Next(HANDLE snapshot, LPTHREADENTRY32 entry) {
		BOOL more = Thread32Next(snapshot, entry);
		while (more && g_unlistedThreadId && entry->th32ThreadID == g_unlistedThreadId)
			more = Thread32Next(snapshot, entry);
		return more;
	}
	DWORD ProtectionAt(const void* address) {
		MEMORY_BASIC_INFORMATION info{};
		EXPECT_TRUE(VirtualQuery(address, &info, sizeof(info)));
		return info.Protect;
	}
}

#define GetProcAddress TestGetProcAddress
#define GetSystemDirectoryA TestGetSystemDirectoryA
#define VirtualProtect TestVirtualProtect
#define VirtualQuery TestVirtualQuery
#define FlushInstructionCache TestFlushInstructionCache
#define Thread32Next TestThread32Next
#define CSimpleIniA TestIni
#define MEMUTIL_TESTING
#include "MemUtil.cpp"
#undef MEMUTIL_TESTING
#undef CSimpleIniA
#undef Thread32Next
#undef FlushInstructionCache
#undef VirtualQuery
#undef VirtualProtect
#undef GetProcAddress
#undef GetSystemDirectoryA

namespace {
	// A committed VirtualAlloc region, released (and the release checked) when it leaves scope or at Release().
	class TestPage {
	public:
		TestPage(size_t size, DWORD protection)
			: bytes(static_cast<unsigned char*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, protection))) {}
		// Starts the region with code and flushes the instruction cache over it.
		TestPage(size_t size, DWORD protection, std::span<const unsigned char> code)
			: TestPage(size, protection) {
			if (!bytes)
				return;
			memcpy(bytes, code.data(), code.size());
			EXPECT_TRUE(FlushInstructionCache(GetCurrentProcess(), bytes, code.size()));
		}
		TestPage(const TestPage&) = delete;
		TestPage& operator=(const TestPage&) = delete;
		~TestPage() { Release(); }

		void Release() {
			if (bytes)
				EXPECT_TRUE(VirtualFree(bytes, 0, MEM_RELEASE));
			bytes = nullptr;
		}
		unsigned char* get() const { return bytes; }
		operator unsigned char*() const { return bytes; }

	private:
		unsigned char* bytes;
	};

	MemUtil::PreparedPatchRequest BytesRequest(void* address, std::span<const unsigned char> replacement,
		std::span<const unsigned char> expected = {}) {
		MemUtil::PreparedPatchRequest request{};
		request.address = address;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = expected;
		request.replacementBytes = replacement;
		return request;
	}
}

static int __cdecl RunRealProtectionCases() {
	MemoryHostPolicy().useWineApis = false;
	auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	EXPECT_TRUE(page);
	if (!page)
		return 0;
	const unsigned char original = 0x31;
	const unsigned char replacement = 0x72;
	const unsigned int protectionCallsBeforeTransactions = g_protectCalls;
	for (unsigned int repeat = 0; repeat < 4; ++repeat) {
		page[0] = original;
		EXPECT_TRUE(MemUtil::WritePatch(page, &replacement, 1) == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(page[0] == replacement && ProtectionAt(page) == PAGE_READWRITE);

		page[16] = original;
		MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
		EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
		EXPECT_TRUE(MemUtil::PatchAdr(page + 16, &replacement, 1));
		EXPECT_TRUE(MemUtil::CommitBootPatchBundle());
		EXPECT_TRUE(page[16] == replacement && ProtectionAt(page + 16) == PAGE_READWRITE);

		page[32] = original;
		MemUtil::PreparedPatchRequest request{};
		request.address = page + 32;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchSet prepared;
		EXPECT_TRUE(prepared.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));
		EXPECT_TRUE(prepared.Commit() == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(page[32] == replacement && ProtectionAt(page + 32) == PAGE_READWRITE);
	}
	EXPECT_TRUE(g_protectCalls == protectionCallsBeforeTransactions);

	const unsigned int protectionCallsBeforeFailure = g_protectCalls;

	page[48] = original;
	MemUtil::PreparedPatchRequest failingRequest{};
	failingRequest.address = page + 48;
	failingRequest.kind = MemUtil::PreparedPatchKind::Bytes;
	failingRequest.replacementBytes = std::span<const unsigned char>(&replacement, 1);
	MemUtil::PreparedPatchSet failing;
	EXPECT_TRUE(failing.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&failingRequest, 1)));
	EXPECT_TRUE(VirtualFree(page, 0, MEM_RELEASE));
	EXPECT_TRUE(failing.Commit() == MemUtil::PatchResult::RollbackIncomplete);
	EXPECT_TRUE(failing.Outcome().bytes == MemUtil::PatchByteState::Unknown);
	EXPECT_TRUE(g_protectCalls == protectionCallsBeforeFailure);
	return 1;
}

namespace {
	unsigned int g_wineDispatcherCalls = 0;
	unsigned int g_refusedProtectCalls = 0;
	uintptr_t g_realDispatcher = 0;

	// The game's handler on the stub head: refuses every request.
	__declspec(naked) NTSTATUS NTAPI RefuseProtection(HANDLE, PVOID*, PSIZE_T, ULONG, PULONG) {
		__asm {
			inc dword ptr[g_refusedProtectCalls]
			mov eax, 0C0000022h
			ret 14h
		}
	}

	// Counts the call, then enters the real WoW64 dispatcher the stub tail would have called.
	__declspec(naked) void CountingDispatcher() {
		__asm {
			inc dword ptr[g_wineDispatcherCalls]
			jmp dword ptr[g_realDispatcher]
		}
	}

	// An executable copy of ntdll's NtProtectVirtualMemory. WoW64's stub has Wine's i386 layout:
	// mov eax, <number>; mov edx, <dispatcher>; call edx; ret 14h.
	BYTE* CopyProtectStub() {
		const auto* real = reinterpret_cast<const BYTE*>(
			GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtProtectVirtualMemory"));
		const unsigned char tail[] = { 0xFF, 0xD2, 0xC2, 0x14, 0x00 };
		const bool wineLayout = real && real[0] == 0xB8 && real[5] == 0xBA
			&& memcmp(real + 10, tail, sizeof(tail)) == 0;
		EXPECT_TRUE(wineLayout) << "these cases need 64-bit Windows 10 or later";
		if (!wineLayout)
			return nullptr;
		memcpy(&g_realDispatcher, real + 6, sizeof(g_realDispatcher));

		auto* stub = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		EXPECT_TRUE(stub);
		if (!stub)
			return nullptr;
		memcpy(stub, real, 15);
		return stub;
	}

	// The head jumps to a refusing handler, as the game leaves it on Wine; the tail counts its calls.
	BYTE* MakeHookedWineStub() {
		BYTE* stub = CopyProtectStub();
		if (!stub)
			return nullptr;
		const uint32_t toHandler = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&RefuseProtection)
			- (reinterpret_cast<uintptr_t>(stub) + 5));
		stub[0] = 0xE9;
		memcpy(stub + 1, &toHandler, sizeof(toHandler));

		const uintptr_t dispatcher = reinterpret_cast<uintptr_t>(&CountingDispatcher);
		memcpy(stub + 6, &dispatcher, sizeof(dispatcher));
		return stub;
	}

	// A stub whose tail is not Wine's, so a Wine host keeps the documented path.
	BYTE* MakeUnrecognisedStub() {
		BYTE* stub = CopyProtectStub();
		if (!stub)
			return nullptr;
		stub[5] = 0x90;
		return stub;
	}
}

static int __cdecl RunWineStubProtectionCases() {
	TestPage page(4096, PAGE_READWRITE);
	EXPECT_TRUE(page);
	if (!page)
		return 0;
	const unsigned char original = 0x31;
	const unsigned char replacement = 0x72;

	page[0] = original;
	EXPECT_TRUE(MemUtil::WritePatch(page, &replacement, 1) == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(page[0] == replacement && ProtectionAt(page) == PAGE_READWRITE);

	page[32] = original;
	const MemUtil::PreparedPatchRequest request = BytesRequest(page + 32, { &replacement, 1 });
	MemUtil::PreparedPatchSet prepared;
	EXPECT_TRUE(prepared.Prepare({ &request, 1 }));
	EXPECT_TRUE(prepared.Commit() == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(page[32] == replacement && ProtectionAt(page + 32) == PAGE_READWRITE);
	page.Release();

	// A hook's gateway is made executable through the stub tail as well.
	TestPage code(4096, PAGE_EXECUTE_READWRITE);
	EXPECT_TRUE(code);
	if (!code)
		return 0;
	const unsigned char prologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0xC3 };
	memcpy(code, prologue, sizeof(prologue));
	MemUtil::PatchResult result = MemUtil::PatchResult::Original;
	PBYTE gateway = MemUtil::TrampHook(code, reinterpret_cast<PBYTE>(&Replacement), 5, &result);
	EXPECT_TRUE(gateway && result == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(ProtectionAt(gateway) == PAGE_EXECUTE_READ);
	return 1;
}

using ProtectionCase = int(__cdecl*)();
static ProtectionCase g_protectionCase = RunRealProtectionCases;

static __declspec(naked) int __cdecl CheckProtectionAbi() {
	__asm {
		push ebp
		mov ebp, esp
		push ebx
		push esi
		push edi
		sub esp, 8
		mov dword ptr [ebp - 16], 8
		mov dword ptr [ebp - 20], esp
		mov ebx, 13579BDFh
		mov esi, 2468ACE0h
		mov edi, 0BADF00Dh
	check_again:
		call dword ptr [g_protectionCase]
		cmp esp, dword ptr [ebp - 20]
		jne check_failed
		test eax, eax
		jz check_failed
		cmp ebx, 13579BDFh
		jne check_failed
		cmp esi, 2468ACE0h
		jne check_failed
		cmp edi, 0BADF00Dh
		jne check_failed
		dec dword ptr [ebp - 16]
		jnz check_again
		mov eax, 1
		jmp check_done
	check_failed:
		xor eax, eax
	check_done:
		lea esp, [ebp - 12]
		pop edi
		pop esi
		pop ebx
		pop ebp
		ret
	}
}

namespace {
	using TestFunction = int(__cdecl*)();
	std::atomic<TestFunction> g_spinFunction{ nullptr };
	std::atomic<bool> g_spinStop{ false };
	std::atomic<bool> g_spinSawPartial{ false };
	std::atomic<unsigned int> g_spinCalls{ 0 };
	std::atomic<bool> g_workerRanWhileSuspended{ false };
	std::atomic<unsigned int> g_frozenChecks{ 0 };
	HANDLE g_recheckRelease = nullptr;
	HANDLE g_recheckCreatedThread = nullptr;
	bool g_recheckCreateFailed = false;
	DWORD g_resumeFailureThreadId = 0;
	std::atomic<bool> g_resumeWorkerStarted{ false };
	std::atomic<bool> g_resumeWorkerExited{ false };

	DWORD WINAPI SpinCodeWorker(void*) {
		const TestFunction function = g_spinFunction.load(std::memory_order_acquire);
		while (!g_spinStop.load(std::memory_order_acquire)) {
			const int value = function();
			if (value != 42 && value != 7)
				g_spinSawPartial.store(true, std::memory_order_release);
			g_spinCalls.fetch_add(1, std::memory_order_relaxed);
		}
		return 0;
	}

	DWORD WINAPI WaitForReleaseWorker(void*) {
		WaitForSingleObject(g_recheckRelease, INFINITE);
		return 0;
	}

	DWORD WINAPI ResumeFailureWorker(void*) {
		g_resumeWorkerStarted.store(true, std::memory_order_release);
		WaitForSingleObject(g_recheckRelease, INFINITE);
		g_resumeWorkerExited.store(true, std::memory_order_release);
		return 0;
	}

	DWORD WINAPI FailSelectedResume(HANDLE thread) {
		if (GetThreadId(thread) != g_resumeFailureThreadId)
			return ResumeThread(thread);
		g_resumeFailureThreadId = 0;
		SetLastError(ERROR_ACCESS_DENIED);
		return static_cast<DWORD>(-1);
	}

	void __cdecl CreateThreadBeforeSuspend() {
		if (g_recheckCreatedThread)
			return;
		g_recheckCreatedThread = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
		g_recheckCreateFailed = g_recheckCreatedThread == nullptr;
	}

	// Runs with every other thread suspended: no allocation, only a counter compare over a busy wait.
	void __cdecl CheckWorkerFrozen() {
		const unsigned int before = g_spinCalls.load(std::memory_order_relaxed);
		LARGE_INTEGER frequency{};
		LARGE_INTEGER start{};
		LARGE_INTEGER now{};
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&start);
		do
			QueryPerformanceCounter(&now);
		while (now.QuadPart - start.QuadPart < frequency.QuadPart / 200);
		if (g_spinCalls.load(std::memory_order_relaxed) != before)
			g_workerRanWhileSuspended.store(true, std::memory_order_relaxed);
		g_frozenChecks.fetch_add(1, std::memory_order_relaxed);
	}

	// The set gives up when the worker is stopped inside the span on every pass. It must then have
	// written nothing, and running it again is safe.
	template <typename Operation>
	MemUtil::PatchResult RetryWhenRefused(const MemUtil::PreparedPatchSet& patches, const unsigned char* site,
		Operation operation) {
		constexpr unsigned int kMaxAttempts = 5;
		std::array<unsigned char, 5> before{};
		memcpy(before.data(), site, before.size());

		MemUtil::PatchResult result = operation();
		for (unsigned int attempt = 1; attempt < kMaxAttempts && patches.ExclusionFailed(); ++attempt) {
			EXPECT_TRUE(memcmp(site, before.data(), before.size()) == 0);
			result = operation();
		}

		return result;
	}

	void TestExecutionSafePatch() {
		const unsigned char original[] = { 0xB8, 42, 0, 0, 0, 0xC3 };
		TestPage page(4096, PAGE_EXECUTE_READWRITE, original);
		ASSERT_TRUE(page);

		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = std::span<const unsigned char>(original, 5);
		request.replacementTarget = reinterpret_cast<uintptr_t>(&Replacement);
		request.length = 5;
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		g_spinFunction.store(reinterpret_cast<TestFunction>(page.get()), std::memory_order_release);
		g_spinStop.store(false, std::memory_order_release);
		g_spinSawPartial.store(false, std::memory_order_release);
		g_spinCalls.store(0, std::memory_order_relaxed);
		g_workerRanWhileSuspended.store(false, std::memory_order_relaxed);
		g_frozenChecks.store(0, std::memory_order_relaxed);
		HANDLE worker = CreateThread(nullptr, 0, SpinCodeWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(worker);
		while (g_spinCalls.load(std::memory_order_relaxed) < 1000)
			Sleep(0);
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(CheckWorkerFrozen);
		for (unsigned int round = 0; round < 50; ++round) {
			EXPECT_TRUE(RetryWhenRefused(patches, page, [&] { return patches.Commit(); })
				== MemUtil::PatchResult::Installed);
			EXPECT_TRUE(RetryWhenRefused(patches, page, [&] { return patches.Rollback(); })
				== MemUtil::PatchResult::Original);
		}
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(nullptr);
		const unsigned int callsAfterPatching = g_spinCalls.load(std::memory_order_relaxed);
		while (g_spinCalls.load(std::memory_order_relaxed) < callsAfterPatching + 1000)
			Sleep(0);
		g_spinStop.store(true, std::memory_order_release);
		EXPECT_TRUE(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(CloseHandle(worker));
		EXPECT_TRUE(g_frozenChecks.load(std::memory_order_relaxed) == 100);
		EXPECT_TRUE(!g_workerRanWhileSuspended.load(std::memory_order_relaxed));
		EXPECT_TRUE(!g_spinSawPartial.load(std::memory_order_acquire));
		EXPECT_TRUE(memcmp(page, original, sizeof(original)) == 0);
	}

	// A thread procedure that spins in a patchable five-byte span: jmp $, padding, then the exit behind
	// the span: xor eax, eax; ret 4.
	constexpr unsigned char kSpinLoop[] = { 0xEB, 0xFE, 0x90, 0x90, 0x90, 0x33, 0xC0, 0xC2, 0x04, 0x00 };
	constexpr std::span<const unsigned char> kSpinSpan{ kSpinLoop, 5 };

	// Points the jump at the exit until the thread has left. TerminateThread on a thread spinning in
	// emulated code leaves the process unable to exit on Windows on ARM.
	void EndSpinLoop(unsigned char* page, HANDLE worker) {
		const unsigned char spinning = page[1];
		page[1] = 0x03;
		EXPECT_TRUE(FlushInstructionCache(GetCurrentProcess(), page, 2));
		EXPECT_TRUE(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(CloseHandle(worker));
		page[1] = spinning;
	}

	// A thread that never leaves the span keeps every pass from committing; the set fails closed.
	void TestThreadInsideSpanFailsClosed() {
		const unsigned char replacement[] = { 0xEB, 0xFE, 0xCC, 0xCC, 0xCC };
		TestPage page(4096, PAGE_EXECUTE_READWRITE, kSpinLoop);
		ASSERT_TRUE(page);
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, replacement, kSpinSpan);
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));

		HANDLE worker = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(page.get()),
			nullptr, 0, nullptr);
		ASSERT_TRUE(worker);
		Sleep(20);
		EXPECT_TRUE(patches.Commit() == MemUtil::PatchResult::Original);
		EXPECT_TRUE(patches.ExclusionFailed());
		EXPECT_TRUE(memcmp(page, kSpinLoop, sizeof(kSpinLoop)) == 0);
		patches.Report("(TEST) Thread inside span");
		EndSpinLoop(page, worker);
		// With the thread gone the same set commits.
		EXPECT_TRUE(patches.Commit() == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(memcmp(page, replacement, sizeof(replacement)) == 0);
	}

	// Without the opt-in a set writes with other threads running, even one inside the span.
	void TestNoExclusionWithoutOptIn() {
		const unsigned char replacement[] = { 0xEB, 0xFE, 0xCC, 0xCC, 0xCC };
		TestPage page(4096, PAGE_EXECUTE_READWRITE, kSpinLoop);
		ASSERT_TRUE(page);
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, replacement, kSpinSpan);
		MemUtil::PreparedPatchSet patches;
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));

		HANDLE worker = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(page.get()),
			nullptr, 0, nullptr);
		ASSERT_TRUE(worker);
		Sleep(20);
		EXPECT_TRUE(patches.Commit() == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(!patches.ExclusionFailed());
		EXPECT_TRUE(memcmp(page, replacement, sizeof(replacement)) == 0);
		EndSpinLoop(page, worker);
	}

	void TestNewThreadRecheck() {
		TestPage page(4096, PAGE_READWRITE);
		ASSERT_TRUE(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, { &replacement, 1 });
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));

		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		ASSERT_TRUE(g_recheckRelease);
		HANDLE anchor = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(anchor);
		g_recheckCreatedThread = nullptr;
		g_recheckCreateFailed = false;
		const unsigned int untrackedBefore = MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest();
		MemUtil::Detail::SetExecutionSyncBeforeSuspendForTest(CreateThreadBeforeSuspend);
		const MemUtil::PatchResult result = patches.Commit();
		MemUtil::Detail::SetExecutionSyncBeforeSuspendForTest(nullptr);
		EXPECT_TRUE(result == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(!g_recheckCreateFailed && g_recheckCreatedThread);
		EXPECT_TRUE(MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest() > untrackedBefore);
		EXPECT_TRUE(page[0] == replacement);

		EXPECT_TRUE(SetEvent(g_recheckRelease));
		EXPECT_TRUE(WaitForSingleObject(anchor, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(WaitForSingleObject(g_recheckCreatedThread, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(CloseHandle(anchor));
		EXPECT_TRUE(CloseHandle(g_recheckCreatedThread));
		EXPECT_TRUE(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
	}

	DWORD WINAPI ExitAtOnceWorker(void*) {
		return 0;
	}

	// A thread that has exited while a handle to it stays open is still returned by NtGetNextThread
	// but not by the Toolhelp snapshot. It cannot run, so it must not block the commit.
	void TestExitedThreadWithOpenHandle() {
		HANDLE exited = CreateThread(nullptr, 0, ExitAtOnceWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(exited);
		EXPECT_TRUE(WaitForSingleObject(exited, INFINITE) == WAIT_OBJECT_0);
		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		ASSERT_TRUE(g_recheckRelease);
		HANDLE live = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(live);

		TestPage page(4096, PAGE_READWRITE);
		ASSERT_TRUE(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, { &replacement, 1 });
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));
		const unsigned int untrackedBefore = MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest();
		const MemUtil::PatchResult result = patches.Commit();
		if (result != MemUtil::PatchResult::Installed)
			patches.Report("(TEST) Exited thread with an open handle");
		EXPECT_TRUE(result == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest() == untrackedBefore);
		EXPECT_TRUE(page[0] == replacement);

		EXPECT_TRUE(SetEvent(g_recheckRelease));
		EXPECT_TRUE(WaitForSingleObject(live, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(CloseHandle(live));
		EXPECT_TRUE(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
		EXPECT_TRUE(CloseHandle(exited));
	}

	// A live thread that NtGetNextThread returns and Toolhelp does not is stopped like any other.
	void TestUnlistedThread() {
		TestPage page(4096, PAGE_READWRITE);
		ASSERT_TRUE(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, { &replacement, 1 });
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));

		g_spinFunction.store(&Replacement, std::memory_order_release);
		g_spinStop.store(false, std::memory_order_release);
		g_spinCalls.store(0, std::memory_order_relaxed);
		g_workerRanWhileSuspended.store(false, std::memory_order_relaxed);
		g_frozenChecks.store(0, std::memory_order_relaxed);
		HANDLE worker = CreateThread(nullptr, 0, SpinCodeWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(worker);
		while (g_spinCalls.load(std::memory_order_relaxed) < 1000)
			Sleep(0);

		g_unlistedThreadId = GetThreadId(worker);
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(CheckWorkerFrozen);
		const MemUtil::PatchResult result = patches.Commit();
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(nullptr);
		g_unlistedThreadId = 0;
		if (result != MemUtil::PatchResult::Installed)
			patches.Report("(TEST) Unlisted thread");
		EXPECT_TRUE(result == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(page[0] == replacement);
		EXPECT_TRUE(g_frozenChecks.load(std::memory_order_relaxed) == 1);
		EXPECT_TRUE(!g_workerRanWhileSuspended.load(std::memory_order_relaxed));

		g_spinStop.store(true, std::memory_order_release);
		EXPECT_TRUE(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(CloseHandle(worker));
	}

	void TestResumeThreadFailure() {
		TestPage page(4096, PAGE_READWRITE);
		ASSERT_TRUE(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		const MemUtil::PreparedPatchRequest request = BytesRequest(page, { &replacement, 1 });
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Prepare({ &request, 1 }));

		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		ASSERT_TRUE(g_recheckRelease);
		g_resumeWorkerStarted.store(false, std::memory_order_relaxed);
		g_resumeWorkerExited.store(false, std::memory_order_relaxed);
		HANDLE worker = CreateThread(nullptr, 0, ResumeFailureWorker, nullptr, 0, nullptr);
		ASSERT_TRUE(worker);
		while (!g_resumeWorkerStarted.load(std::memory_order_acquire))
			Sleep(0);
		g_resumeFailureThreadId = GetThreadId(worker);
		EXPECT_TRUE(g_resumeFailureThreadId);

		MemUtil::Detail::SetExecutionSyncResumeThreadForTest(FailSelectedResume);
		const MemUtil::PatchResult result = patches.Commit();
		MemUtil::Detail::SetExecutionSyncResumeThreadForTest(nullptr);
		EXPECT_TRUE(result == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(patches.ExclusionFailed());
		EXPECT_TRUE(page[0] == replacement);
		patches.Report("(TEST) Resume failure");

		EXPECT_TRUE(SetEvent(g_recheckRelease));
		Sleep(10);
		EXPECT_TRUE(!g_resumeWorkerExited.load(std::memory_order_acquire));
		EXPECT_TRUE(ResumeThread(worker) == 1);
		EXPECT_TRUE(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		EXPECT_TRUE(g_resumeWorkerExited.load(std::memory_order_acquire));
		EXPECT_TRUE(CloseHandle(worker));
		EXPECT_TRUE(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
	}

	// A refused Append keeps the set from committing the sites appended before it.
	void TestRefusedAppendBlocksCommit() {
		TestPage page(4096, PAGE_READWRITE);
		ASSERT_TRUE(page);
		page[0] = 1;
		page[16] = 3;
		const unsigned char replacement = 2;
		const unsigned char wrongExpected = 9;
		const MemUtil::PreparedPatchRequest first = BytesRequest(page, { &replacement, 1 });
		const MemUtil::PreparedPatchRequest second = BytesRequest(page + 16, { &replacement, 1 }, { &wrongExpected, 1 });
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		EXPECT_TRUE(patches.Append(first));
		EXPECT_TRUE(!patches.Append(second));
		EXPECT_TRUE(!patches.Append(first));
		EXPECT_TRUE(patches.Commit() == MemUtil::PatchResult::Original);
		EXPECT_TRUE(page[0] == 1 && page[16] == 3);
		EXPECT_TRUE(patches.Rollback() == MemUtil::PatchResult::Original);
		EXPECT_TRUE(page[0] == 1);
		patches.Report("(TEST) Refused append");
		patches.Reset();
		EXPECT_TRUE(patches.Append(first));
		EXPECT_TRUE(patches.Commit() == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(page[0] == replacement);
	}

	bool GatewayRefused(unsigned char* site, std::span<const unsigned char> bytes, size_t length) {
		memcpy(site, bytes.data(), bytes.size());
		MemUtil::PreparedPatchRequest request{};
		request.address = site;
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = bytes.subspan(0, length);
		request.length = length;
		request.replacementTarget = reinterpret_cast<uintptr_t>(&Replacement);
		request.captureNativeEntry = true;
		MemUtil::PreparedPatchSet patches;
		const bool refused = !patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1));
		return refused && memcmp(site, bytes.data(), bytes.size()) == 0;
	}

	void TestGatewayRefusals() {
		TestPage page(4096, PAGE_EXECUTE_READWRITE);
		ASSERT_TRUE(page);
		// call $+5; pop eax
		const unsigned char callNext[] = { 0xE8, 0x00, 0x00, 0x00, 0x00, 0x58 };
		EXPECT_TRUE(GatewayRefused(page, callNext, 5));
		// The requested length ends inside mov eax, imm32.
		const unsigned char splitInstruction[] = { 0x90, 0xB8, 0x2A, 0x00, 0x00, 0x00 };
		EXPECT_TRUE(GatewayRefused(page + 32, splitInstruction, 5));
		// je rel32
		const unsigned char nearJcc[] = { 0x0F, 0x84, 0x00, 0x01, 0x00, 0x00 };
		EXPECT_TRUE(GatewayRefused(page + 64, nearJcc, 6));
		// je rel8, widened by the decoder.
		const unsigned char shortJcc[] = { 0x74, 0x10, 0x90, 0x90, 0x90 };
		EXPECT_TRUE(GatewayRefused(page + 96, shortJcc, 5));
		// A later call to the next instruction, and one back into the replaced bytes.
		const unsigned char laterCallNext[] = { 0x90, 0xE8, 0x00, 0x00, 0x00, 0x00 };
		EXPECT_TRUE(GatewayRefused(page + 128, laterCallNext, 6));
		const unsigned char laterCallInside[] = { 0x90, 0xE8, 0xFA, 0xFF, 0xFF, 0xFF };
		EXPECT_TRUE(GatewayRefused(page + 144, laterCallInside, 6));
		// Longer than the gateway snapshot.
		std::array<unsigned char, Framework::Trampoline::kMaxSpan + 1> longSpan{};
		longSpan.fill(0x90);
		EXPECT_TRUE(GatewayRefused(page + 160, longSpan, longSpan.size()));

		// A vendor entry with unknown bytes spans to the next boundary and keeps whole instructions.
		const unsigned char prologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0xC3 };
		memcpy(page + 256, prologue, sizeof(prologue));
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		PBYTE gateway = MemUtil::TrampHook(page + 256, reinterpret_cast<PBYTE>(&Replacement), 5, &result);
		EXPECT_TRUE(gateway && result == MemUtil::PatchResult::Installed);
		EXPECT_TRUE(memcmp(gateway, prologue, 6) == 0 && gateway[6] == 0xE9);
		uint32_t back = 0;
		memcpy(&back, gateway + 7, sizeof(back));
		EXPECT_TRUE(reinterpret_cast<uintptr_t>(gateway) + 11 + back == reinterpret_cast<uintptr_t>(page + 262));
		EXPECT_TRUE(page[256] == 0xE9 && page[261] == 0x90 && page[262] == 0xC3);

		// The same entry with a conditional jump in it is refused and left alone.
		const unsigned char relativePrologue[] = { 0x55, 0x0F, 0x84, 0x00, 0x01, 0x00, 0x00 };
		memcpy(page + 288, relativePrologue, sizeof(relativePrologue));
		EXPECT_TRUE(!MemUtil::TrampHook(page + 288, reinterpret_cast<PBYTE>(&Replacement), 5, &result));
		EXPECT_TRUE(result == MemUtil::PatchResult::Original);
		EXPECT_TRUE(memcmp(page + 288, relativePrologue, sizeof(relativePrologue)) == 0);
	}
}

// Drives the NtGetNextThread syscall stub directly and through a suspended commit.
static int __cdecl RunNextThreadCases() {
	if (!MemUtil::Detail::ResolveNextThreadDispatch() || !MemUtil::Detail::useNextThreadSyscall)
		return 0;
	g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
	HANDLE worker = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
	if (!g_recheckRelease || !worker)
		return 0;
	const DWORD workerId = GetThreadId(worker);
	bool sawCurrent = false;
	bool sawWorker = false;
	HANDLE previous = nullptr;
	for (unsigned int count = 0; count < 4096; ++count) {
		HANDLE next = nullptr;
		const NTSTATUS status = MemUtil::Detail::Syscall_NtGetNextThread(GetCurrentProcess(), previous,
			THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &next);
		if (previous)
			CloseHandle(previous);
		previous = nullptr;
		if (status == static_cast<NTSTATUS>(0x8000001A))
			break;
		if (!NT_SUCCESS(status) || !next)
			return 0;
		const DWORD id = GetThreadId(next);
		sawCurrent = sawCurrent || id == GetCurrentThreadId();
		sawWorker = sawWorker || id == workerId;
		previous = next;
	}
	if (previous)
		CloseHandle(previous);

	auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	if (!page)
		return 0;
	page[0] = 1;
	const unsigned char replacement = 2;
	const MemUtil::PreparedPatchRequest request = BytesRequest(page, { &replacement, 1 });
	bool committed = false;
	{
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		committed = patches.Prepare({ &request, 1 })
			&& patches.Commit() == MemUtil::PatchResult::Installed && page[0] == replacement;
	}
	SetEvent(g_recheckRelease);
	WaitForSingleObject(worker, INFINITE);
	CloseHandle(worker);
	CloseHandle(g_recheckRelease);
	g_recheckRelease = nullptr;
	VirtualFree(page, 0, MEM_RELEASE);
	return sawCurrent && sawWorker && committed ? 1 : 0;
}

namespace {
	auto g_nextThreadStub = &MemUtil::Detail::Syscall_NtGetNextThread;
}

// One direct stub call with six pushed arguments must return with ESP exactly where it was and
// the nonvolatile registers intact; then the commit path runs eight times under the same canaries.
static __declspec(naked) int __cdecl CheckNextThreadAbi() {
	__asm {
		push ebp
		mov ebp, esp
		push ebx
		push esi
		push edi
		sub esp, 8
		mov dword ptr [ebp - 16], 0
		mov dword ptr [ebp - 20], esp
		mov ebx, 13579BDFh
		mov esi, 2468ACE0h
		mov edi, 0BADF00Dh
		lea eax, [ebp - 16]
		push eax
		push 0
		push 0
		push 1000h
		push 0
		push 0FFFFFFFFh
		call dword ptr [g_nextThreadStub]
		cmp esp, dword ptr [ebp - 20]
		jne check_failed
		test eax, eax
		jnz check_failed
		cmp ebx, 13579BDFh
		jne check_failed
		cmp esi, 2468ACE0h
		jne check_failed
		cmp edi, 0BADF00Dh
		jne check_failed
		mov eax, dword ptr [ebp - 16]
		test eax, eax
		jz check_failed
		push eax
		call dword ptr [CloseHandle]
		mov dword ptr [ebp - 16], 8
	check_again:
		call RunNextThreadCases
		cmp esp, dword ptr [ebp - 20]
		jne check_failed
		test eax, eax
		jz check_failed
		cmp ebx, 13579BDFh
		jne check_failed
		cmp esi, 2468ACE0h
		jne check_failed
		cmp edi, 0BADF00Dh
		jne check_failed
		dec dword ptr [ebp - 16]
		jnz check_again
		mov eax, 1
		jmp check_done
	check_failed:
		xor eax, eax
	check_done:
		lea esp, [ebp - 12]
		pop edi
		pop esi
		pop ebx
		pop ebp
		ret
	}
}

namespace {
	const float syntheticGain = 0.625f;

	__declspec(naked) void SyntheticGainGetter() {
		__asm {
			test ecx, ecx
			jnz other_player
			fld dword ptr [syntheticGain]
			ret
		other_player:
			fldz
			ret
		}
	}

	struct PrimaryGainCall {
		int stackDelta;
		unsigned int canary;
		float gain;
	};

	// Calls the getter the way the game's code does. The assembly stays in a function of its own: the
	// assertion macros make the compiler keep its frame in EBX, which the block below borrows.
	PrimaryGainCall CallPrimaryGainLikeTheGame() {
		using InputGain::ReadPrimaryGain;
		int stackDelta;
		unsigned int canary;
		float gain;
		__asm {
			push ebx
			mov ebx, esp
			push 13579BDFh
			push offset SyntheticGainGetter
			mov ecx, 1
			call ReadPrimaryGain
			add esp, 4

			mov edx, [esp]
			lea eax, [esp + 4]
			sub eax, ebx
			mov esp, ebx
			pop ebx
			mov stackDelta, eax
			mov canary, edx
			fstp gain
		}
		return { stackDelta, canary, gain };
	}

	void TestInputGainAbi() {
		using InputGain::ReadPrimaryGain;
		const auto [stackDelta, canary, gain] = CallPrimaryGainLikeTheGame();
		EXPECT_TRUE(stackDelta == 0 && canary == 0x13579BDF);
		EXPECT_TRUE(gain == syntheticGain);
		EXPECT_TRUE(ReadPrimaryGain(reinterpret_cast<uintptr_t>(&SyntheticGainGetter)) == syntheticGain);
	}
}

static void TestMultiplayerTransitions() {
	using GuitarSpeak::ShouldPause;
	EXPECT_TRUE(!ShouldPause("MainMenu", true, false));
	EXPECT_TRUE(!ShouldPause("SelectionListDialog", true, false));
	EXPECT_TRUE(ShouldPause("Split_Game", true, false));
	EXPECT_TRUE(ShouldPause("SelectionListDialog", true, true));
	EXPECT_TRUE(ShouldPause("LearnASong_PreSongTunerMP", true, false));
	EXPECT_TRUE(ShouldPause("LearnASong_PreSongTuner", false, false));
	EXPECT_TRUE(!ShouldPause("LearnASong_PreSongTuner", true, false));
	EXPECT_TRUE(!ShouldPause("MainMenu", true, true));

	using namespace MidiTuning;
	const int standard[6]{};
	const int dropD[6]{ -2 };
	const int flat[6]{ -1, -1, -1, -1, -1, -1 };
	const int bassFlat[6]{ -1, -1, -1, -1 };
	EXPECT_TRUE(!UniformChange(nullptr, standard, false));
	EXPECT_TRUE(!UniformChange(dropD, standard, false));
	EXPECT_TRUE(!UniformChange(standard, dropD, true));
	EXPECT_TRUE(UniformChange(standard, flat, false));
	EXPECT_TRUE(UniformChange(bassFlat, standard, true));
	EXPECT_TRUE(!UniformChange(bassFlat, standard, false));

	const int dropC[6]{ -4, -2, -2, -2, -2, -2 };
	const int openG[6]{ -2, -2, 0, 0, 0, -2 };
	const int bassDropD[6]{ -2, 0, 0, 0, 5, 5 };
	const int tooLow[6]{ -15, -13, -13, -13, -13, -13 };
	EXPECT_TRUE(!MidiTuning::StandardOrDropInRange(nullptr, false, 0));
	EXPECT_TRUE(MidiTuning::StandardOrDropInRange(standard, false, 0));
	EXPECT_TRUE(MidiTuning::StandardOrDropInRange(dropD, false, 0));
	EXPECT_TRUE(MidiTuning::StandardOrDropInRange(dropC, false, 0));
	EXPECT_TRUE(!MidiTuning::StandardOrDropInRange(openG, false, 0));
	EXPECT_TRUE(MidiTuning::StandardOrDropInRange(bassDropD, true, 0));
	EXPECT_TRUE(!MidiTuning::StandardOrDropInRange(bassDropD, false, 0));
	EXPECT_TRUE(!MidiTuning::StandardOrDropInRange(tooLow, false, 0));
	EXPECT_TRUE(MidiTuning::StandardOrDropInRange(tooLow, false, 1));

	EXPECT_TRUE(IsMultiplayerFlow("MP_Options", false));
	EXPECT_TRUE(IsMultiplayerFlow("LearnASong_Songs", true));
	EXPECT_TRUE(IsMultiplayerFlow("LearnASong_PreSongTunerMP", false));
	EXPECT_TRUE(IsMultiplayerFlow("SelectionListDialog", true));
	EXPECT_TRUE(!IsMultiplayerFlow("MainMenu", true));
	EXPECT_TRUE(!IsMultiplayerFlow("LearnASong_PreSongTuner", true));
	EXPECT_TRUE(DeferSongExit("SelectionListDialog"));
	EXPECT_TRUE(!DeferSongExit("LearnASong_Songs"));
	EXPECT_TRUE(AllowSongFallback(false));
	EXPECT_TRUE(!AllowSongFallback(true));
}

static void TestTunerSelector(uintptr_t& playerType) {
	std::vector<uint32_t> manager(0x350 / 4);
	uintptr_t address = reinterpret_cast<uintptr_t>(manager.data());
	auto& slot = Offsets::ptr_stringColor.Get();
	const auto original = slot;
	slot = reinterpret_cast<uintptr_t>(&address);

	auto& first = manager[0x348 / 4];
	auto& second = manager[0x34C / 4];
	EXPECT_EQ(0u, SongSession::GetCurrentPlayerPointer());
	for (const auto menu : { "LearnASong_PreSongTuner", "LearnASong_PreSongTunerMP" }) {
		GameState::currentMenu = menu;
		GameState::ToggleCB(true);
		EXPECT_EQ(1u, first);
		EXPECT_EQ(0u, second);
		GameState::ToggleCB(false);
		EXPECT_EQ(0u, first);
	}

	GameState::currentMenu = "LearnASong_PreSongTuner";
	GameState::ToggleCB(true, 1);
	EXPECT_EQ(0u, second);
	GameState::currentMenu = "NonStopPlay_PreSongTunerMP";
	GameState::ToggleCB(true, 1);
	EXPECT_EQ(0u, first);
	EXPECT_EQ(1u, second);
	GameState::ToggleCB(true);
	GameState::RestoreCB(1);
	EXPECT_EQ(1u, first);
	EXPECT_EQ(0u, second);
	GameState::RestoreCB();
	EXPECT_EQ(0u, first);

	GameState::currentMenu = "LearnASong_PauseTunerMP";
	GameState::ToggleCB(true);
	EXPECT_EQ(0u, first);

	GameState::currentMenu = "GuidedExperience_Game";
	first = 1;
	GameState::ToggleCB(false);
	EXPECT_EQ(0u, first);
	GameState::RestoreCB();
	EXPECT_EQ(1u, first);

	playerType = Offsets::ptr_lessonPlayerVTable.Get();
	first = 1;
	GameState::ToggleCB(false);
	EXPECT_EQ(0u, first);
	GameState::RestoreCB();
	slot = original;
}

static void TestSongSession(VersionType version) {
	testVersion = version;
	const bool remastered = version == VersionType::RemasteredSeptember2022;
	EXPECT_TRUE(Offsets::ptr_sessionRoot.Get() == (remastered ? 0x0135F54C : Offsets::baseHandle + 0xF6054C));
	EXPECT_TRUE(Offsets::ptr_learnASongPlayerVTable.Get() == (remastered ? 0x011D1430 : Offsets::baseHandle + 0xDD2C60));
	EXPECT_TRUE(Offsets::ptr_multiplayerLearnASongVTable.Get() == (remastered ? 0x011A0418 : Offsets::baseHandle + 0xDA1C30));
	EXPECT_TRUE(Offsets::ptr_timeStretchComponentVTable.Get() == (remastered ? 0x0119FE98 : Offsets::baseHandle + 0xDA16A8));

	uintptr_t service[8]{};
	uintptr_t session[24]{};
	uintptr_t split[16]{};
	uintptr_t player[0x580 / 4]{};
	const auto address = reinterpret_cast<uintptr_t>(player);
	service[0x10 / 4] = reinterpret_cast<uintptr_t>(session);
	session[0x50 / 4] = address;
	uintptr_t serviceAddress = reinterpret_cast<uintptr_t>(service);
	auto& serviceSlot = Offsets::ptr_sessionRoot.Get();
	const auto originalSlot = serviceSlot;
	serviceSlot = reinterpret_cast<uintptr_t>(&serviceAddress);
	TestTunerSelector(player[0]);

	const float seconds = 12.5f;
	memcpy(&player[0x3B4 / 4], &seconds, sizeof(seconds));
	for (auto type : { Offsets::ptr_songPlayerVTable.Get(), Offsets::ptr_learnASongPlayerVTable.Get(),
		Offsets::ptr_scoreAttackPlayerVTable.Get(), Offsets::ptr_lessonPlayerVTable.Get() }) {
		player[0] = type;
		EXPECT_TRUE(SongSession::GetCurrentPlayerPointer() == address);
		EXPECT_TRUE(SongSession::GetSongTime() == seconds);
		EXPECT_TRUE(SongSession::GetCurrentPlayerPointer(1) == 0);
		EXPECT_TRUE(SongSession::GetCurrentPlayerPointer(2) == 0);
	}

	session[0x50 / 4] = reinterpret_cast<uintptr_t>(split);
	split[0x30 / 4] = address;
	player[0] = Offsets::ptr_learnASongPlayerVTable.Get();
	for (auto type : { Offsets::ptr_multiplayerSessionVTable.Get(), Offsets::ptr_multiplayerLearnASongVTable.Get(),
		Offsets::ptr_multiplayerHeadToHeadVTable.Get(), Offsets::ptr_multiplayerDuetVTable.Get() }) {
		split[0] = type;
		EXPECT_TRUE(SongSession::GetCurrentPlayerPointer() == address);
	}

	uintptr_t second[0x580 / 4]{};
	second[0] = player[0];
	split[0x34 / 4] = reinterpret_cast<uintptr_t>(second);
	EXPECT_TRUE(SongSession::GetCurrentPlayerPointer(1) == reinterpret_cast<uintptr_t>(second));
	float time = -1.f;
	EXPECT_TRUE(SongSession::TryGetSongTime(time, 1) && time == 0.f);
	EXPECT_TRUE(SongSession::TryGetSongTimeForPlayer(address, time) && time == seconds);
	EXPECT_TRUE(!SongSession::TryGetSongTimeForPlayer(UINTPTR_MAX, time));
	EXPECT_TRUE(!SongSession::TryGetSongTimeForPlayer(0, time));
	SongTimer::SetGreyNoteTimer(6.5f);
	float greyTime;
	memcpy(&greyTime, &player[0x3DC / 4], sizeof(greyTime));
	EXPECT_TRUE(greyTime == 6.5f && second[0x3DC / 4] == 0);

	player[0x78 / 4] = 0x12340000;
	EXPECT_TRUE(SongSession::GetChart() == 0x12340000);
	GameState::currentMenu = "LearnASong_PreSongTunerMP";
	EXPECT_TRUE(!Contains(GameState::currentMenu, GameState::songModes));
	EXPECT_TRUE(SongSession::GetSongTime() == 0.f);
	EXPECT_TRUE(GameState::Menus::IsInMultiplayerTunerMenus());
	EXPECT_TRUE(!SongSession::TryGetSongTime(time));
	GameState::currentMenu = "LearnASong_PauseTunerMP";
	EXPECT_TRUE(GameState::Menus::IsInMultiplayerTunerMenus());
	EXPECT_TRUE(!GameState::Menus::IsInPreSongTuner());

	split[0] = Offsets::ptr_multiplayerLearnASongVTable.Get();
	GameState::currentMenu = "Split_Game";
	EXPECT_TRUE(Contains(GameState::currentMenu, GameState::songModes));
	EXPECT_TRUE(GameState::Menus::IsInLearnASongModes());
	EXPECT_TRUE(GameState::Menus::IsInLASPlayingModes());
	EXPECT_TRUE(GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	EXPECT_TRUE(!Contains(GameState::currentMenu, GameState::lasPauseMenus));
	EXPECT_TRUE(SongSession::GetSongTime() == seconds);

	// The old timer lookup treated these values as pointers.
	for (auto bad : { 0xF0u, 0x3F800000u }) {
		player[0x538 / 4] = bad;
		EXPECT_TRUE(SongSession::GetSongTime() == seconds);
	}

	uintptr_t chart[0x150 / 4]{};
	player[0x78 / 4] = reinterpret_cast<uintptr_t>(chart);
	EXPECT_TRUE(MissedNoteDots::GetSoloChart() == 0);
	session[0x50 / 4] = address;
	EXPECT_TRUE(MissedNoteDots::GetSoloChart() == reinterpret_cast<uintptr_t>(chart));
	session[0x50 / 4] = reinterpret_cast<uintptr_t>(split);
	std::vector<MissedNoteDots::PhraseTiming> phrases;
	phrases.reserve(MissedNoteDots::kMaxPhraseTimings);
	MissedNoteDots::PhraseTiming records[]{ { 0, 1.f, 6.f, {} }, { 1, 6.f, 12.f, {} } };
	chart[0x64 / 4] = reinterpret_cast<uintptr_t>(records);
	chart[0x68 / 4] = chart[0x6C / 4] = reinterpret_cast<uintptr_t>(records + 2);
	float length = 0.f;
	EXPECT_TRUE(!MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	memcpy(&chart[0x148 / 4], &seconds, sizeof(seconds));
	EXPECT_TRUE(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	EXPECT_TRUE(length == seconds && phrases.size() == 2 && phrases[1].start == 6.f);
	chart[0x68 / 4]--;
	EXPECT_TRUE(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	EXPECT_TRUE(phrases.empty() && length == seconds);
	chart[0x68 / 4]++;
	records[0].next = NAN;
	EXPECT_TRUE(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases) && phrases.empty());
	chart[0x148 / 4] = 0x7FC00000;
	EXPECT_TRUE(!MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases) && length == 0.f);
	second[0x78 / 4] = reinterpret_cast<uintptr_t>(chart);
	int16_t strings[]{ -9, -7, -7, -7, -7, -7 };
	chart[0x110 / 4] = reinterpret_cast<uintptr_t>(strings);
	chart[0x114 / 4] = chart[0x118 / 4] = reinterpret_cast<uintptr_t>(strings + 6);
	const auto tuning = SongTuning::GetCurrentTuning(false, 1);
	EXPECT_TRUE(tuning && static_cast<int8_t>((*tuning)[0]) == -9 && static_cast<int8_t>((*tuning)[5]) == -7);
	strings[2] = 300;
	EXPECT_TRUE(!SongTuning::GetCurrentTuning(false, 1));
	memset(strings, 0, sizeof(strings));
	EXPECT_TRUE(SongTuning::GetCurrentTuning(false, 1).has_value());
	chart[0x114 / 4] -= 2;
	EXPECT_TRUE(!SongTuning::GetCurrentTuning(false, 1));

	uintptr_t components[3]{};
	uintptr_t entries[34]{};
	uint32_t las[20]{};
	uint32_t sa[60]{};
	las[0] = Offsets::ptr_learnASongCountersVTable.Get();
	sa[0] = Offsets::ptr_scoreAttackCountersVTable.Get();
	las[3] = sa[3] = address;
	components[2] = reinterpret_cast<uintptr_t>(entries + std::size(entries));
	player[0x18 / 4] = reinterpret_cast<uintptr_t>(components);
	components[1] = reinterpret_cast<uintptr_t>(entries);
	entries[0x84 / 4] = reinterpret_cast<uintptr_t>(las);
	entries[0x4C / 4] = reinterpret_cast<uintptr_t>(sa);
	EXPECT_TRUE(SongSession::GetNoteData(false) == reinterpret_cast<uintptr_t>(las));
	uintptr_t otherEntries[34]{};
	uint32_t otherLas[20]{};
	otherLas[0] = las[0];
	otherLas[3] = split[0x34 / 4];
	otherEntries[0x84 / 4] = entries[0x84 / 4];
	otherEntries[0x74 / 4] = reinterpret_cast<uintptr_t>(otherLas);
	uintptr_t otherComponents[]{ 0, reinterpret_cast<uintptr_t>(otherEntries),
		reinterpret_cast<uintptr_t>(otherEntries + std::size(otherEntries)) };
	second[0x18 / 4] = reinterpret_cast<uintptr_t>(otherComponents);
	EXPECT_TRUE(SongSession::GetNoteData(false, 1) == reinterpret_cast<uintptr_t>(otherLas));
	otherEntries[0x74 / 4] = 0;
	EXPECT_TRUE(!SongSession::GetNoteData(false, 1));
	otherComponents[2]--;
	EXPECT_TRUE(!SongSession::GetNoteData(false, 1));
	EXPECT_TRUE(!SongSession::GetNoteData(true));
	GameState::currentMenu = "LearnASong_Pause";
	EXPECT_TRUE(GameState::Menus::IsInLearnASongPauseModes());
	EXPECT_TRUE(Contains(GameState::currentMenu, GameState::songModes));
	EXPECT_TRUE(GameState::Menus::IsInLearnASongModes());
	EXPECT_TRUE(GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	GameState::currentMenu = "SelectionListDialog";
	EXPECT_TRUE(!GameState::Menus::IsInTuningMenus() && !GameState::Menus::IsInPreSongTuner());
	EXPECT_TRUE(!Contains(GameState::currentMenu, GameState::songModes));
	EXPECT_TRUE(!GameState::Menus::IsInLearnASongModes());
	EXPECT_TRUE(!GameState::Menus::IsInLASPlayingModes());
	EXPECT_TRUE(!GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	las[0x34 / 4] = 257;
	sa[0x3C / 4] = 257;
	SongSession::ResetNoteStreak(GameState::currentMenu);
	EXPECT_TRUE(las[0x34 / 4] == 257 && sa[0x3C / 4] == 257);

	// A render-thread snapshot can differ from the menu cached by MainThread.
	SongSession::ResetNoteStreak("Split_Game");
	GameState::currentMenu = "Split_Game";
	EXPECT_TRUE(las[0x34 / 4] == 0 && sa[0x3C / 4] == 257);

	las[0x34 / 4] = 99;
	player[0] = Offsets::ptr_scoreAttackPlayerVTable.Get();
	for (const auto type : { Offsets::ptr_multiplayerHeadToHeadVTable.Get(), Offsets::ptr_multiplayerDuetVTable.Get() }) {
		split[0] = type;
		EXPECT_TRUE(GameState::Menus::IsInScoreAttackModes());
		EXPECT_TRUE(!GameState::Menus::IsInLearnASongModes());
		EXPECT_TRUE(!GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
		EXPECT_TRUE(!GameState::Menus::IsInLASPlayingModes());
		EXPECT_TRUE(SongSession::GetNoteData(true) == reinterpret_cast<uintptr_t>(sa));
	}
	GameState::currentMenu = "ScoreAttack_Game";
	SongSession::ResetNoteStreak(GameState::currentMenu);
	EXPECT_TRUE(las[0x34 / 4] == 99 && sa[0x3C / 4] == 0);
	GameState::currentMenu.clear();
	components[1] = 0;
	EXPECT_TRUE(SongSession::GetNoteData(false) == 0);

	player[0] = 0x12345678;
	EXPECT_TRUE(SongSession::GetCurrentPlayerPointer() == 0);
	split[0x30 / 4] = 0;
	EXPECT_TRUE(SongSession::GetCurrentPlayerPointer() == 0);
	session[0x50 / 4] = 0;
	EXPECT_TRUE(SongSession::GetSongTime() == 0.f);

	TestPage page(4096, PAGE_NOACCESS);
	ASSERT_TRUE(page);
	session[0x50 / 4] = reinterpret_cast<uintptr_t>(page.get());
	EXPECT_TRUE(SongSession::GetCurrentPlayerPointer() == 0);
	EXPECT_TRUE(SongSession::GetSongTime() == 0.f);
	serviceSlot = originalSlot;
}

// Stand in for the game's vector append, checking both its register and stack arguments.
static __declspec(naked) void RecordBankRequest() {
	__asm {
		mov edx, [esp + 4]
		mov [eax], edx
		ret 4
	}
}

static __declspec(naked) void __cdecl SubmitBankRequest(unsigned*, unsigned*) {
	__asm {
		push ebp
		mov ebp, esp
		sub esp, 28h
		push ebx
		push [ebp + 8]
		push 1234h
		mov eax, [ebp + 0Ch]
		push 5678h
		call ToneBankQueue::AppendIfPending
		pop ecx
		cmp ecx, 1234h
		je balanced
		int 3
	balanced:
		mov esp, ebp
		pop ebp
		ret
	}
}

static void TestToneBankQueue() {
	ToneBankQueue::appendRequest = reinterpret_cast<uintptr_t>(&RecordBankRequest);
	for (unsigned state = 0; state <= 3; ++state) {
		unsigned bank[] = { 7, state };
		unsigned request = 0;
		SubmitBankRequest(bank, &request);
		EXPECT_TRUE(bank[0] == 7);
		EXPECT_TRUE(bank[1] == (state == 2 ? 2u : 1u));
		EXPECT_TRUE(request == (state == 2 ? 0u : 0x5678u));
	}
}

namespace {
	// Every mode of the old program parsed these images first.
	void TestSyscallFromPe() {
		const std::vector<BYTE> validPe = MakeTestPe32();
		const auto syscallNumber = MemUtil::Detail::ExtractSyscallFromPE(validPe, "NtProtectVirtualMemory");
		EXPECT_TRUE(syscallNumber && *syscallNumber == 0x12345678);
		std::vector<BYTE> truncatedPe = validPe;
		truncatedPe.resize(sizeof(IMAGE_DOS_HEADER) - 1);
		EXPECT_TRUE(!MemUtil::Detail::ExtractSyscallFromPE(truncatedPe, "NtProtectVirtualMemory"));
		std::vector<BYTE> malformedPe = validPe;
		IMAGE_DOS_HEADER malformedDos{};
		memcpy(&malformedDos, malformedPe.data(), sizeof(malformedDos));
		malformedDos.e_lfanew = static_cast<LONG>(0x7fffffff);
		memcpy(malformedPe.data(), &malformedDos, sizeof(malformedDos));
		EXPECT_TRUE(!MemUtil::Detail::ExtractSyscallFromPE(malformedPe, "NtProtectVirtualMemory"));
		std::vector<BYTE> nonX86Pe = validPe;
		const WORD amd64 = IMAGE_FILE_MACHINE_AMD64;
		memcpy(nonX86Pe.data() + 0x84, &amd64, sizeof(amd64));
		EXPECT_TRUE(!MemUtil::Detail::ExtractSyscallFromPE(nonX86Pe, "NtProtectVirtualMemory"));
		std::vector<BYTE> truncatedCodePe = validPe;
		const DWORD shortCodeRva = 0x11FE;
		memcpy(truncatedCodePe.data() + 0x22E, &shortCodeRva, sizeof(shortCodeRva));
		EXPECT_TRUE(!MemUtil::Detail::ExtractSyscallFromPE(truncatedCodePe, "NtProtectVirtualMemory"));
	}

	void TestHookedWineStub() {
		g_protectStub = MakeHookedWineStub();
		if (!g_protectStub)
			return;
		EXPECT_TRUE(MemUtil::IsRunningOnWine() && MemoryHostPolicy().useWineApis);
		g_protectionCase = RunWineStubProtectionCases;
		EXPECT_TRUE(CheckProtectionAbi());
		EXPECT_TRUE(g_wineDispatcherCalls > 0 && g_refusedProtectCalls == 0 && g_protectCalls == 0);
	}

	// The old program's command line: the wine_ export the stand-in GetProcAddress answers, then optionally
	// HostOverride, wine_get_host_version's system name, and any fourth word for an already saved host.
	void TestDetection(std::initializer_list<const char*> arguments) {
		std::vector<const char*> argv{ "MemoryProtectionTests" };
		argv.insert(argv.end(), arguments);
		const size_t argc = argv.size();

		g_wineExport = argv[1];
		if (argc > 2)
			g_override = argv[2];
		if (argc > 3)
			g_hostName = argv[3];
		const char* expectedHost = strcmp(argv[1], "native") == 0 ? "Windows" : "Wine";
		if (g_hostName && strcmp(g_hostName, "Linux") == 0)
			expectedHost = "Wine-Linux";
		if (g_hostName && strcmp(g_hostName, "Darwin") == 0)
			expectedHost = "Wine-macOS";
		if (argc > 4)
			g_savedHost = expectedHost;
		const bool expectedWineApis = strcmp(g_override, "wine") == 0
			|| strcmp(expectedHost, "Windows") != 0;
		EXPECT_TRUE(MemUtil::IsRunningOnWine() == expectedWineApis);
		// Windows with DXVK: allowed on auto, denied once HostOverride says wine.
		EXPECT_TRUE(DesktopModeRestore::Applies(MemUtil::IsRunningOnWine(), true) == !expectedWineApis);
		EXPECT_TRUE(strcmp(MemUtil::DetectedHost(), expectedHost) == 0);
		EXPECT_TRUE(MemoryHostPolicy().useWineApis == expectedWineApis);
		g_override = "changed";
		g_hostName = "changed";
		EXPECT_TRUE(MemoryHostPolicy().useWineApis == expectedWineApis);
		EXPECT_TRUE(strcmp(MemUtil::DetectedHost(), expectedHost) == 0);
		MemUtil::LogMemoryProtectionPolicy();
		EXPECT_TRUE(SettingEdits::writes == (argc > 4 ? 0u : 1u));
		if (argc <= 4)
			EXPECT_TRUE(SettingEdits::saved == expectedHost);
		MemUtil::LogMemoryProtectionPolicy();
		EXPECT_TRUE(SettingEdits::writes == (argc > 4 ? 0u : 1u));
		if (!expectedWineApis) {
			TestPage memory(4096, PAGE_READWRITE);
			ASSERT_TRUE(memory);
			g_failQuery = true;
			MEMORY_BASIC_INFORMATION info{};
			EXPECT_TRUE(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(memory, &info, sizeof(info))));
			EXPECT_TRUE(info.Protect == PAGE_READWRITE);
			memory.Release();
			EXPECT_TRUE(CheckProtectionAbi());
			EXPECT_TRUE(MemUtil::Detail::ResolveNextThreadDispatch() && MemUtil::Detail::useNextThreadSyscall);
			EXPECT_TRUE(CheckNextThreadAbi());
		}
		if (expectedWineApis) {
			g_failQuery = true;
			MEMORY_BASIC_INFORMATION info{};
			EXPECT_TRUE(!NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(nullptr, &info, sizeof(info))));
		}
	}

	using Function = int(__cdecl*)();
	const unsigned char code[] = { 0xB8, 42, 0, 0, 0, 0xC3 };
}

// The old script's runs with arguments, in its order. Each suite is one run of the old program: a process of
// its own, so the host detection and the syscall lookups start uncached.
TEST(MemoryProtectionWineGetVersionIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_version" });
}

TEST(MemoryProtectionWineGetBuildIdIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_build_id" });
}

TEST(MemoryProtectionWineGetHostVersionIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_host_version" });
}

TEST(MemoryProtectionNativeIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "native" });
}

TEST(MemoryProtectionHookedWineStubIsolated, Run) {
	TestSyscallFromPe();
	TestHookedWineStub();
}

TEST(MemoryProtectionHostLinuxIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_host_version", "auto", "Linux" });
}

TEST(MemoryProtectionHostDarwinIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_host_version", "auto", "Darwin" });
}

TEST(MemoryProtectionHostUnknownIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_host_version", "auto", "unknown" });
}

TEST(MemoryProtectionHostSavedIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_host_version", "auto", "Linux", "same" });
}

TEST(MemoryProtectionWineOverrideWindowsIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "wine_get_version", "windows" });
}

TEST(MemoryProtectionNativeOverrideWineIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "native", "wine" });
}

TEST(MemoryProtectionNativeOverrideInvalidIsolated, Run) {
	TestSyscallFromPe();
	TestDetection({ "native", "invalid" });
}

namespace {
	// The old program without arguments. Its steps share the host it detects (Wine, from wine_get_build_id),
	// one test page and the stand-ins' counters, and run in the order they are written: run the whole suite.
	class MemoryProtectionIsolated : public testing::Test {
	protected:
		static inline unsigned char* page = nullptr;
		static constexpr unsigned char first = 3;
		static constexpr unsigned char second = 4;

		static void SetUpTestSuite() {
			Offsets::Initialize();
		}
	};
}

TEST_F(MemoryProtectionIsolated, ToneBankQueue) {
	TestToneBankQueue();
}

TEST_F(MemoryProtectionIsolated, MultiplayerTransitions) {
	TestMultiplayerTransitions();
}

TEST_F(MemoryProtectionIsolated, SyscallFromPe) {
	TestSyscallFromPe();
}

TEST_F(MemoryProtectionIsolated, InputGainAbi) {
	TestInputGainAbi();
}

TEST_F(MemoryProtectionIsolated, DocumentedFallback) {
	// The Wine-host cases below count VirtualProtect calls, so they run without a Wine stub tail.
	g_protectStub = MakeUnrecognisedStub();
	EXPECT_TRUE(MemUtil::IsRunningOnWine());
	MemUtil::LogMemoryProtectionPolicy();
	const bool configuredWineApis = MemoryHostPolicy().useWineApis;
	MemoryHostPolicy().useWineApis = false;
	g_unresolveSyscalls = true;
	TestPage fallbackMemory(4096, PAGE_READWRITE);
	ASSERT_TRUE(fallbackMemory);
	const unsigned char fallbackReplacement = 0x72;
	fallbackMemory[0] = 0x31;
	EXPECT_TRUE(MemUtil::WritePatch(fallbackMemory, &fallbackReplacement, 1) == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(fallbackMemory[0] == fallbackReplacement);
	EXPECT_TRUE(ProtectionAt(fallbackMemory) == PAGE_READWRITE && g_protectCalls == 2);
	const unsigned int queriesBeforeFallback = g_queryCalls;
	MEMORY_BASIC_INFORMATION fallbackInfo{};
	EXPECT_TRUE(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(fallbackMemory, &fallbackInfo, sizeof(fallbackInfo))));
	EXPECT_TRUE(fallbackInfo.Protect == PAGE_READWRITE && g_queryCalls == queriesBeforeFallback + 1);
	fallbackMemory.Release();
	g_unresolveSyscalls = false;
	MemoryHostPolicy().useWineApis = configuredWineApis;
	g_protectCalls = g_openCalls = g_restoreCalls = g_queryCalls = 0;
	MemUtil::LogMemoryProtectionPolicy();
	TestPage patternPages(8192, PAGE_READWRITE);
	ASSERT_TRUE(patternPages);
	const unsigned char signature[] = { 0xAA, 0xBB, 0xCC, 0xDD };
	DWORD fallbackOldProtection = 0;
	memcpy(patternPages + 64, signature, sizeof(signature));
	patternPages[4094] = signature[0];
	patternPages[4095] = signature[1];
	EXPECT_TRUE(VirtualProtect(patternPages + 4096, 4096, PAGE_NOACCESS, &fallbackOldProtection));
	EXPECT_TRUE(MemUtil::FindPattern<uint32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages + 4094)),
		2, const_cast<PBYTE>(signature), "xxxx") == 0);
	EXPECT_TRUE(MemUtil::FindPattern<uint32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages.get())),
		68, const_cast<PBYTE>(signature), "xxxx")
		== static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages + 64)));
}

// Selector writes need the protection stub installed by DocumentedFallback.
TEST_F(MemoryProtectionIsolated, SongSessionSeptember2022) {
	TestSongSession(VersionType::RemasteredSeptember2022);
}

TEST_F(MemoryProtectionIsolated, SongSessionLearnAndPlay) {
	TestSongSession(VersionType::LPDecember2024);
}

TEST_F(MemoryProtectionIsolated, PreparedSetWithoutAllocation) {
	const bool savedHostPolicy = MemoryHostPolicy().useWineApis;
	MemoryHostPolicy().useWineApis = true;
	TestPage preparedPage(4096, PAGE_READWRITE);
	ASSERT_TRUE(preparedPage);
	unsigned char originalA[] = { 0xE8, 0, 0, 0, 0 };
	const unsigned char originalB[] = { 6, 7, 8, 9, 10 };
	const uintptr_t originalCallTarget = reinterpret_cast<uintptr_t>(&TestCallOriginal);
	const uintptr_t firstPreparedSite = reinterpret_cast<uintptr_t>(preparedPage + 16);
	const uint32_t originalCallRelative = static_cast<uint32_t>(originalCallTarget - (firstPreparedSite + 5));
	memcpy(originalA + 1, &originalCallRelative, sizeof(originalCallRelative));
	memcpy(preparedPage + 16, originalA, sizeof(originalA));
	memcpy(preparedPage + 48, originalB, sizeof(originalB));
	const std::array<MemUtil::PreparedPatchRequest, 2> preparedRequests = {{
		MemUtil::CallRequest(firstPreparedSite, originalCallTarget, &Replacement),
		MemUtil::JumpRequest(reinterpret_cast<uintptr_t>(preparedPage + 48), originalB, &Replacement)
	}};
	const unsigned char mismatch[] = { 0xCC, 7, 8, 9, 10 };
	MemUtil::PreparedPatchRequest mismatchRequest = preparedRequests[1];
	mismatchRequest.expectedBytes = std::span<const unsigned char>(mismatch, sizeof(mismatch));
	MemUtil::PreparedPatchSet mismatchSet;
	const unsigned int mismatchOpens = g_openCalls;
	EXPECT_TRUE(!mismatchSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&mismatchRequest, 1)));
	EXPECT_TRUE(g_openCalls == mismatchOpens && memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	MemUtil::PreparedPatchSet preparedSet;
	const unsigned int queriesBeforePrepared = g_queryCalls;
	EXPECT_TRUE(preparedSet.Prepare(preparedRequests));
	EXPECT_TRUE(g_queryCalls - queriesBeforePrepared == 2);
	const unsigned int opensBeforePrepared = g_openCalls;
	const unsigned int restoresBeforePrepared = g_restoreCalls;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult preparedInstall = preparedSet.Commit();
	g_countingAllocations = false;
	EXPECT_TRUE(preparedInstall == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(g_allocationCount == 0);
	EXPECT_TRUE(g_openCalls - opensBeforePrepared == 1 && g_restoreCalls - restoresBeforePrepared == 1);
	uint32_t installedCallRelative = 0;
	memcpy(&installedCallRelative, preparedPage + 17, sizeof(installedCallRelative));
	EXPECT_TRUE(preparedPage[16] == 0xE8 && firstPreparedSite + 5 + installedCallRelative
		== reinterpret_cast<uintptr_t>(&Replacement));
	EXPECT_TRUE(preparedPage[48] == 0xE9);
	EXPECT_TRUE(!preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&mismatchRequest, 1)));
	EXPECT_TRUE(preparedSet.Size() == preparedRequests.size());
	EXPECT_TRUE(preparedSet.SiteAddress(0) == firstPreparedSite);
	EXPECT_TRUE(preparedSet.Outcome().bytes == MemUtil::PatchByteState::Replacement);
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult preparedRollback = preparedSet.Rollback();
	g_countingAllocations = false;
	EXPECT_TRUE(preparedRollback == MemUtil::PatchResult::Original && g_allocationCount == 0);
	EXPECT_TRUE(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);
	EXPECT_TRUE(memcmp(preparedPage + 48, originalB, sizeof(originalB)) == 0);

	EXPECT_TRUE(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failCall = g_protectCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult openFailure = preparedSet.Commit();
	g_countingAllocations = false;
	EXPECT_TRUE(openFailure == MemUtil::PatchResult::Original && g_allocationCount == 0);
	g_failCall = 0;
	EXPECT_TRUE(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	EXPECT_TRUE(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failFlushCall = g_flushCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult flushRollback = preparedSet.Commit();
	g_countingAllocations = false;
	EXPECT_TRUE(flushRollback == MemUtil::PatchResult::Original && g_allocationCount == 0);
	g_failFlushCall = 0;
	EXPECT_TRUE(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	EXPECT_TRUE(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failFlushFrom = g_flushCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult incompleteRollback = preparedSet.Commit();
	g_countingAllocations = false;
	EXPECT_TRUE(incompleteRollback == MemUtil::PatchResult::RollbackIncomplete && g_allocationCount == 0);
	g_failFlushFrom = 0;
	EXPECT_TRUE(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);
	preparedPage.Release();
	MemoryHostPolicy().useWineApis = savedHostPolicy;
	g_protectCalls = g_openCalls = g_restoreCalls = g_queryCalls = 0;
	g_failCall = g_failFrom = 0;
	g_failFlushCall = g_failFlushFrom = 0;
}

TEST_F(MemoryProtectionIsolated, BootBundles) {
	page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	ASSERT_TRUE(page);
	page[0] = 1;
	page[1] = 2;
	const unsigned int protectionsBeforeAllocationFailure = g_protectCalls;
	try {
		MemUtil::WritePatch(page, &first, static_cast<size_t>(-1));
		EXPECT_TRUE(false);
	}
	catch (const std::length_error&) {}
	EXPECT_TRUE(g_protectCalls == protectionsBeforeAllocationFailure);
	EXPECT_TRUE(ProtectionAt(page) == PAGE_READWRITE && page[0] == 1);

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page, &first, 1));
	EXPECT_TRUE(page[0] == 1);
	MemUtil::FailBootPatchBundle();
	EXPECT_TRUE(!MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(page[0] == 1 && g_protectCalls == 0);

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page, &first, 1));
	EXPECT_TRUE(!MemUtil::PatchAdr(page, &second, 1));
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(page[0] == 1 && g_protectCalls == 0);

	TestPage overflowPage(4096, PAGE_READWRITE);
	ASSERT_TRUE(overflowPage);
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	for (size_t i = 0; i < MemUtil::PreparedPatchSet::MaxSites; ++i)
		EXPECT_TRUE(MemUtil::PatchAdr(overflowPage + i, &first, 1));
	EXPECT_TRUE(!MemUtil::PatchAdr(overflowPage + MemUtil::PreparedPatchSet::MaxSites, &first, 1));
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
	EXPECT_TRUE(overflowPage[0] == 0 && overflowPage[MemUtil::PreparedPatchSet::MaxSites - 1] == 0);
	overflowPage.Release();

	// Shared members query once each and open and restore their common region once.
	const unsigned int queriesBeforeBundle = g_queryCalls;
	const unsigned int opensBeforeBundle = g_openCalls;
	const unsigned int restoresBeforeBundle = g_restoreCalls;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page, &first, 1));
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	EXPECT_TRUE(MemUtil::PatchAdr(page + 1, &second, 1));
	EXPECT_TRUE(MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(g_queryCalls - queriesBeforeBundle == 2);
	EXPECT_TRUE(g_openCalls - opensBeforeBundle == 1);
	EXPECT_TRUE(g_restoreCalls - restoresBeforeBundle == 1);
	page[0] = 1;
	page[1] = 2;
	void* pointerSlot = nullptr;
	void* pointerValue = reinterpret_cast<void*>(&Replacement);
	EXPECT_TRUE(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(&pointerSlot), pointerValue, 0));
	EXPECT_TRUE(pointerSlot == pointerValue);

	page[2] = 1;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page + 2, &first, 1));
	g_armRestoreFailureAddress = page + 2;
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
	EXPECT_TRUE(page[2] == first && ProtectionAt(page + 2) == PAGE_EXECUTE_READWRITE);
	g_failRestoreAddress = nullptr;
	DWORD restoredProtection = 0;
	EXPECT_TRUE(VirtualProtect(page, 4096, PAGE_READWRITE, &restoredProtection));
	page[2] = 1;

	// Fail each open and the final restore; a single restore failure is retried.
	for (unsigned int failure = 1; failure <= 2; ++failure) {
		g_protectCalls = 0;
		g_failCall = failure;
		MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
		EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
		EXPECT_TRUE(MemUtil::PatchAdr(page, &first, 1));
		EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
		EXPECT_TRUE(MemUtil::PatchAdr(page + 1, &second, 1));
		const bool enabled = MemUtil::CommitBootPatchBundle();
		EXPECT_TRUE(enabled == MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
		EXPECT_TRUE(enabled == (failure == 2));
		if (enabled) {
			EXPECT_TRUE(page[0] == first && page[1] == second);
			EXPECT_TRUE(ProtectionAt(page) == PAGE_READWRITE);
		}
		else {
			EXPECT_TRUE(page[0] == 1 && page[1] == 2);
		}
		page[0] = 1;
		page[1] = 2;
	}
	g_failCall = 0;

	g_protectCalls = 0;
	g_failCall = 0;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page, &first, 1));
	g_slowCall = true;
	EXPECT_TRUE(MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(page[0] == first && MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::SignIn);
	EXPECT_TRUE(MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::SignIn));
	EXPECT_TRUE(!MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::ProfileAutoLoad));
	EXPECT_TRUE(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::SignIn));
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::SourceSignIn));
	EXPECT_TRUE(MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(!MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::SignIn));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::ProfileAutoLoad);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::ProfileAutoLoad));
	MemUtil::FailBootPatchBundle();
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::SignIn));
	EXPECT_TRUE(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::ProfileAutoLoad));

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(page, &second, 1));
	page[0] = 9;
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(page[0] == 9);
}

TEST_F(MemoryProtectionIsolated, TrampolineGateways) {
	// Trampolines are executable before publication, while the source stays untouched.
	g_failCall = 0;
	memcpy(page + 64, code, sizeof(code));
	DWORD previous = 0;
	MEMORY_BASIC_INFORMATION gatewayInfo{};
	EXPECT_TRUE(VirtualProtect(page, 4096, PAGE_EXECUTE_READWRITE, &previous));
	const auto original = reinterpret_cast<Function>(page + 64);
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE gateway = MemUtil::TrampHook(page + 64, reinterpret_cast<PBYTE>(&Replacement), 5);
	EXPECT_TRUE(gateway && original() == 42);
	EXPECT_TRUE(reinterpret_cast<Function>(gateway)() == 42);
	EXPECT_TRUE(MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(original() == 7 && reinterpret_cast<Function>(gateway)() == 42);
	EXPECT_TRUE(MemUtil::PatchAdr(page + 64, code, sizeof(code)));
	EXPECT_TRUE(VirtualQuery(gateway, &gatewayInfo, sizeof(gatewayInfo)));
	EXPECT_TRUE(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(gateway)() == 42);

	// A failed bundle keeps a staged gateway when its source write was attempted.
	memcpy(page + 96, code, sizeof(code));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE retainedGateway = MemUtil::TrampHook(page + 96,
		reinterpret_cast<PBYTE>(&Replacement), 5);
	ASSERT_TRUE(retainedGateway);
	g_failFlush = true;
	g_failFlushAddress = page + 96;
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	g_failFlush = false;
	g_failFlushAddress = nullptr;
	EXPECT_TRUE(VirtualQuery(retainedGateway, &gatewayInfo, sizeof(gatewayInfo)));
	EXPECT_TRUE(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(retainedGateway)() == 42);
	EXPECT_TRUE(memcmp(page + 96, code, sizeof(code)) == 0);

	// A bundle rejected before its first source write frees its staged gateway.
	memcpy(page + 112, code, sizeof(code));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE unpublishedGateway = MemUtil::TrampHook(page + 112,
		reinterpret_cast<PBYTE>(&Replacement), 5);
	ASSERT_TRUE(unpublishedGateway);
	page[112] = 0xCC;
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	EXPECT_TRUE(VirtualQuery(unpublishedGateway, &gatewayInfo, sizeof(gatewayInfo)));
	EXPECT_TRUE(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(unpublishedGateway)() == 42);
	memcpy(page + 112, code, sizeof(code));

	// The shared builder relocates relative calls and refuses partial or internal branch spans.
	const uintptr_t relativeCallSite = reinterpret_cast<uintptr_t>(page + 224);
	unsigned char relativeCall[] = { 0xE8, 0, 0, 0, 0, 0xC3 };
	const uint32_t relativeCallOffset = static_cast<uint32_t>(
		reinterpret_cast<uintptr_t>(&TestCallOriginal) - (relativeCallSite + 5));
	memcpy(relativeCall + 1, &relativeCallOffset, sizeof(relativeCallOffset));
	memcpy(page + 224, relativeCall, sizeof(relativeCall));
	MemUtil::PreparedPatchRequest relativeRequest{};
	relativeRequest.address = page + 224;
	relativeRequest.kind = MemUtil::PreparedPatchKind::Jump;
	relativeRequest.expectedBytes = std::span<const unsigned char>(relativeCall, 5);
	relativeRequest.replacementTarget = reinterpret_cast<uintptr_t>(&Replacement);
	relativeRequest.captureNativeEntry = true;
	MemUtil::PreparedPatchSet relativeSet;
	EXPECT_TRUE(relativeSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&relativeRequest, 1)));
	PBYTE relocatedCall = static_cast<PBYTE>(relativeSet.NativeEntry(0));
	EXPECT_TRUE(relocatedCall && reinterpret_cast<Function>(relocatedCall)() == 42);
	EXPECT_TRUE(relativeSet.Commit() == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(reinterpret_cast<Function>(page + 224)() == 7);
	EXPECT_TRUE(relativeSet.Rollback() == MemUtil::PatchResult::Original);
	EXPECT_TRUE(reinterpret_cast<Function>(page + 224)() == 42);
	EXPECT_TRUE(reinterpret_cast<Function>(relocatedCall)() == 42);

	unsigned char partialCall[] = { 0xE8, 0, 0, 0, 0, 0xB8, 1, 2, 3, 4 };
	const uintptr_t partialCallSite = reinterpret_cast<uintptr_t>(page + 256);
	const uint32_t partialCallOffset = static_cast<uint32_t>(
		reinterpret_cast<uintptr_t>(&TestCallOriginal) - (partialCallSite + 5));
	memcpy(partialCall + 1, &partialCallOffset, sizeof(partialCallOffset));
	memcpy(page + 256, partialCall, sizeof(partialCall));
	MemUtil::PreparedPatchRequest partialRequest = relativeRequest;
	partialRequest.address = page + 256;
	partialRequest.expectedBytes = std::span<const unsigned char>(partialCall, 6);
	MemUtil::PreparedPatchSet partialSet;
	EXPECT_TRUE(!partialSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&partialRequest, 1)));

	unsigned char internalBranch[] = { 0xEB, 0x00, 0x90, 0x90, 0x90 };
	memcpy(page + 288, internalBranch, sizeof(internalBranch));
	MemUtil::PreparedPatchRequest internalRequest = relativeRequest;
	internalRequest.address = page + 288;
	internalRequest.expectedBytes = std::span<const unsigned char>(internalBranch, sizeof(internalBranch));
	MemUtil::PreparedPatchSet internalSet;
	EXPECT_TRUE(!internalSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&internalRequest, 1)));
	EXPECT_TRUE(memcmp(page + 288, internalBranch, sizeof(internalBranch)) == 0);

	unsigned char internalCall[] = { 0xE8, 0xFB, 0xFF, 0xFF, 0xFF };
	memcpy(page + 304, internalCall, sizeof(internalCall));
	MemUtil::PreparedPatchRequest internalCallRequest = relativeRequest;
	internalCallRequest.address = page + 304;
	internalCallRequest.expectedBytes = std::span<const unsigned char>(internalCall, sizeof(internalCall));
	MemUtil::PreparedPatchSet internalCallSet;
	EXPECT_TRUE(!internalCallSet.Prepare(
		std::span<const MemUtil::PreparedPatchRequest>(&internalCallRequest, 1)));
	EXPECT_TRUE(memcmp(page + 304, internalCall, sizeof(internalCall)) == 0);

	unsigned char laterBranch[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0xEB, 0x00 };
	memcpy(page + 320, laterBranch, sizeof(laterBranch));
	MemUtil::PreparedPatchRequest laterBranchRequest = relativeRequest;
	laterBranchRequest.address = page + 320;
	laterBranchRequest.expectedBytes = std::span<const unsigned char>(laterBranch, sizeof(laterBranch));
	MemUtil::PreparedPatchSet laterBranchSet;
	EXPECT_TRUE(!laterBranchSet.Prepare(
		std::span<const MemUtil::PreparedPatchRequest>(&laterBranchRequest, 1)));
	EXPECT_TRUE(memcmp(page + 320, laterBranch, sizeof(laterBranch)) == 0);
}

TEST_F(MemoryProtectionIsolated, PageSpanningPatches) {
	DWORD previous = 0;
	// A patch across two pages restores each page's own protection.
	TestPage pair(8192, PAGE_READWRITE);
	ASSERT_TRUE(pair);
	memset(pair, 0xCC, 8192);
	const uint64_t originalValue = 0x1122334455667788ULL;
	const uint64_t replacementValue = 0x8877665544332211ULL;
	memcpy(pair + 4092, &originalValue, sizeof(originalValue));
	EXPECT_TRUE(VirtualProtect(pair + 4096, 4096, PAGE_EXECUTE_READ, &previous));
	const unsigned char spanning[] = { 1, 2, 3, 4 };
	EXPECT_TRUE(MemUtil::WritePatch(pair + 4094, spanning, sizeof(spanning)) == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	EXPECT_TRUE(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	EXPECT_TRUE(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(pair + 4092), replacementValue, 1));
	EXPECT_TRUE(memcmp(pair + 4092, &replacementValue, sizeof(replacementValue)) == 0);
	EXPECT_TRUE(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	const uint64_t failedRestoreValue = 0xA1B2C3D4E5F60718ULL;
	g_failRestoreAddress = pair + 4092;
	EXPECT_TRUE(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(pair + 4092), failedRestoreValue, 1));
	g_failRestoreAddress = nullptr;
	EXPECT_TRUE(memcmp(pair + 4092, &failedRestoreValue, sizeof(failedRestoreValue)) == 0);
	EXPECT_TRUE(ProtectionAt(pair) == PAGE_EXECUTE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	EXPECT_TRUE(VirtualProtect(pair, 4096, PAGE_READWRITE, &previous));
	EXPECT_TRUE(MemUtil::WritePatch(pair + 4094, spanning, sizeof(spanning)) == MemUtil::PatchResult::Installed);

	// Opening the second page fails: the first page is restored and the bytes stay original.
	g_failCall = g_protectCalls + 2;
	const unsigned char other[] = { 5, 6, 7, 8 };
	EXPECT_TRUE(MemUtil::WritePatch(pair + 4094, other, sizeof(other)) == MemUtil::PatchResult::Original);
	EXPECT_TRUE(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	EXPECT_TRUE(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);

	// A failed rollback flush keeps the result incomplete even when bytes match.
	g_failCall = 0;
	g_failFlush = true;
	EXPECT_TRUE(MemUtil::WritePatch(pair + 4094, other, sizeof(other)) == MemUtil::PatchResult::RollbackIncomplete);
	g_failFlush = false;
	EXPECT_TRUE(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	EXPECT_TRUE(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
}

TEST_F(MemoryProtectionIsolated, MemberFailureRollback) {
	DWORD previous = 0;
	// A later member failure rolls earlier bytes back to their pre-install protection snapshots.
	TestPage firstPage(4096, PAGE_READWRITE);
	TestPage secondPage(4096, PAGE_READWRITE);
	ASSERT_TRUE(firstPage && secondPage);
	firstPage[0] = 11;
	secondPage[0] = 12;
	EXPECT_TRUE(VirtualProtect(secondPage, 4096, PAGE_EXECUTE_READ, &previous));
	const unsigned char firstReplacement = 21, secondReplacement = 22;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	EXPECT_TRUE(MemUtil::PatchAdr(firstPage, &firstReplacement, 1));
	EXPECT_TRUE(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	EXPECT_TRUE(MemUtil::PatchAdr(secondPage, &secondReplacement, 1));
	g_armRestoreFailureAddress = firstPage;
	g_failFlush = true;
	g_failFlushAddress = secondPage;
	EXPECT_TRUE(!MemUtil::CommitBootPatchBundle());
	g_failFlush = false;
	g_failFlushAddress = nullptr;
	g_failRestoreAddress = nullptr;
	EXPECT_TRUE(firstPage[0] == 11 && secondPage[0] == 12);
	EXPECT_TRUE(ProtectionAt(firstPage) == PAGE_EXECUTE_READWRITE);
	EXPECT_TRUE(ProtectionAt(secondPage) == PAGE_EXECUTE_READ);
	firstPage.Release();
}

TEST_F(MemoryProtectionIsolated, HookRestoreFailures) {
	DWORD previous = 0;
	// A written hook whose protection restore keeps failing stays installed with a live, sealed trampoline.
	memcpy(page + 128, code, sizeof(code));
	const auto standalone = reinterpret_cast<Function>(page + 128);
	EXPECT_TRUE(ProtectionAt(page) == PAGE_EXECUTE_READWRITE);
	EXPECT_TRUE(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &previous));
	g_failFrom = g_protectCalls + 3;
	MemUtil::PatchResult outcome = MemUtil::PatchResult::Original;
	uintptr_t published = 0;
	PBYTE live = MemUtil::TrampHook(page + 128, reinterpret_cast<PBYTE>(&Replacement), 5, &outcome, &published);
	g_failFrom = 0;
	EXPECT_TRUE(outcome == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(live && published == reinterpret_cast<uintptr_t>(live));
	EXPECT_TRUE(page[128] == 0xE9);
	EXPECT_TRUE(ProtectionAt(page) == PAGE_EXECUTE_READWRITE);
	EXPECT_TRUE(ProtectionAt(live) == PAGE_EXECUTE_READ);
	EXPECT_TRUE(standalone() == 7 && reinterpret_cast<Function>(live)() == 42);

	// A hook that never reached the source reports the original state.
	memcpy(page + 192, code, sizeof(code));
	g_failFrom = g_protectCalls + 2;
	PBYTE refused = MemUtil::TrampHook(page + 192, reinterpret_cast<PBYTE>(&Replacement), 5, &outcome);
	g_failFrom = 0;
	EXPECT_TRUE(!refused && outcome == MemUtil::PatchResult::Original);
	EXPECT_TRUE(memcmp(page + 192, code, sizeof(code)) == 0);
	EXPECT_TRUE(reinterpret_cast<Function>(page + 192)() == 42);

	MEMORY_BASIC_INFORMATION info{};
	EXPECT_TRUE(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(page, &info, sizeof(info))));
	EXPECT_TRUE(!NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(page, nullptr, 0)));
	EXPECT_TRUE(VirtualFree(page, 0, MEM_RELEASE));
}

TEST_F(MemoryProtectionIsolated, InstallHookStoresTheOriginalBeforeTheWrite) {
	// The refused case counts VirtualProtect calls, so it runs on the Wine path without a Wine stub tail.
	if (!g_protectStub)
		g_protectStub = MakeUnrecognisedStub();
	const bool savedHostPolicy = std::exchange(MemoryHostPolicy().useWineApis, true);
	TestPage hookPage(4096, PAGE_EXECUTE_READWRITE);
	ASSERT_TRUE(hookPage);
	memcpy(hookPage + 128, code, sizeof(code));
	Function original = nullptr;
	const uintptr_t hooked = reinterpret_cast<uintptr_t>(hookPage + 128);
	EXPECT_TRUE(MemUtil::InstallHook(hooked, &Replacement, 5, original) == MemUtil::PatchResult::Installed);
	EXPECT_TRUE(reinterpret_cast<Function>(hooked)() == 7);
	ASSERT_TRUE(original);
	EXPECT_TRUE(original() == 42);

	// A refused write leaves the game's code alone, but the original was already stored.
	memcpy(hookPage + 192, code, sizeof(code));
	Function refusedOriginal = nullptr;
	const uintptr_t refused = reinterpret_cast<uintptr_t>(hookPage + 192);
	g_failFrom = g_protectCalls + 2;
	const auto result = MemUtil::InstallHook(refused, &Replacement, 5, refusedOriginal);
	g_failFrom = 0;
	EXPECT_TRUE(result == MemUtil::PatchResult::Original);
	EXPECT_TRUE(reinterpret_cast<Function>(refused)() == 42);
	ASSERT_TRUE(refusedOriginal);
	EXPECT_TRUE(refusedOriginal() == 42);
	MemoryHostPolicy().useWineApis = savedHostPolicy;
}

TEST_F(MemoryProtectionIsolated, InstallHookMovesRelativeCallsAndJumps) {
	TestPage hookPage(4096, PAGE_EXECUTE_READWRITE);
	ASSERT_TRUE(hookPage);

	const auto hookAndRun = [](unsigned char* site, std::span<const unsigned char> bytes, size_t branch) {
		memcpy(site, bytes.data(), bytes.size());
		const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&TestCallOriginal)
			- (reinterpret_cast<uintptr_t>(site) + branch + 5));
		memcpy(site + branch + 1, &relative, sizeof(relative));
		const auto hooked = reinterpret_cast<Function>(site);
		EXPECT_TRUE(hooked() == 42);

		Function original = nullptr;
		const auto result = MemUtil::InstallHook(reinterpret_cast<uintptr_t>(site), &Replacement, 5, original);
		ASSERT_TRUE(result == MemUtil::PatchResult::Installed && original);
		EXPECT_TRUE(hooked() == 7);
		EXPECT_TRUE(original() == 42);
	};

	// push ebp; mov ebp, esp; pop ebp; jmp rel32
	const unsigned char laterJump[] = { 0x55, 0x8B, 0xEC, 0x5D, 0xE9, 0, 0, 0, 0 };
	hookAndRun(hookPage + 64, laterJump, 4);
	// push esi; mov esi, eax; call rel32; pop esi; ret
	const unsigned char laterCall[] = { 0x56, 0x8B, 0xF0, 0xE8, 0, 0, 0, 0, 0x5E, 0xC3 };
	hookAndRun(hookPage + 128, laterCall, 3);
	// push esi; mov esi, eax; push esi; call rel32; add esp, 4; pop esi; ret
	const unsigned char callWithArgument[] = { 0x56, 0x8B, 0xF0, 0x56, 0xE8, 0, 0, 0, 0, 0x83, 0xC4, 0x04, 0x5E, 0xC3 };
	hookAndRun(hookPage + 192, callWithArgument, 4);
}

TEST_F(MemoryProtectionIsolated, ExecutionSafePatch) {
	TestExecutionSafePatch();
}

TEST_F(MemoryProtectionIsolated, NewThreadRecheck) {
	TestNewThreadRecheck();
}

TEST_F(MemoryProtectionIsolated, ExitedThreadWithOpenHandle) {
	TestExitedThreadWithOpenHandle();
}

TEST_F(MemoryProtectionIsolated, UnlistedThread) {
	TestUnlistedThread();
}

TEST_F(MemoryProtectionIsolated, ResumeThreadFailure) {
	TestResumeThreadFailure();
}

TEST_F(MemoryProtectionIsolated, ThreadInsideSpanFailsClosed) {
	TestThreadInsideSpanFailsClosed();
}

TEST_F(MemoryProtectionIsolated, NoExclusionWithoutOptIn) {
	TestNoExclusionWithoutOptIn();
}

TEST_F(MemoryProtectionIsolated, RefusedAppendBlocksCommit) {
	TestRefusedAppendBlocksCommit();
}

TEST_F(MemoryProtectionIsolated, GatewayRefusals) {
	TestGatewayRefusals();
}

// LiveMemory reads this process the way the DLL reads the game: real pages, released and inaccessible ones
// included. It touches no shared state, so it runs in-process with the other cases.
namespace {
	// Two pages reserved together, so the second one can stay unmapped right after the first.
	class LiveMemory : public testing::Test {
	protected:
		void SetUp() override {
			SYSTEM_INFO system{};
			GetSystemInfo(&system);
			pageSize_ = system.dwPageSize;
			pages_ = static_cast<unsigned char*>(VirtualAlloc(nullptr, 2 * pageSize_, MEM_RESERVE, PAGE_NOACCESS));
			ASSERT_NE(pages_, nullptr);
		}

		void TearDown() override {
			if (pages_)
				VirtualFree(pages_, 0, MEM_RELEASE);
		}

		unsigned char* CommitFirstPage(DWORD protection) {
			return static_cast<unsigned char*>(VirtualAlloc(pages_, pageSize_, MEM_COMMIT, protection));
		}

		static Framework::GameAddress AddressOf(const void* pointer) {
			return static_cast<Framework::GameAddress>(reinterpret_cast<uintptr_t>(pointer));
		}

		unsigned char* pages_ = nullptr;
		size_t pageSize_ = 0;
	};
}

TEST_F(LiveMemory, ReadsACommittedPage) {
	unsigned char* page = CommitFirstPage(PAGE_READWRITE);
	ASSERT_NE(page, nullptr);
	const uint32_t value = 0x12345678;
	std::memcpy(page + 16, &value, sizeof(value));

	EXPECT_EQ(MemUtil::LiveMemory().Read<uint32_t>(AddressOf(page + 16)), value);
}

TEST_F(LiveMemory, FailsOnAReleasedPage) {
	ASSERT_NE(CommitFirstPage(PAGE_READWRITE), nullptr);
	const Framework::GameAddress address = AddressOf(pages_);
	VirtualFree(pages_, 0, MEM_RELEASE);
	pages_ = nullptr;

	EXPECT_EQ(MemUtil::LiveMemory().Read<uint32_t>(address), std::nullopt);
}

TEST_F(LiveMemory, FailsOnAnInaccessiblePage) {
	ASSERT_NE(CommitFirstPage(PAGE_NOACCESS), nullptr);

	EXPECT_EQ(MemUtil::LiveMemory().Read<uint32_t>(AddressOf(pages_)), std::nullopt);
}

TEST_F(LiveMemory, FailsOnAReadThatRunsIntoAnUnmappedPage) {
	unsigned char* page = CommitFirstPage(PAGE_READWRITE);
	ASSERT_NE(page, nullptr);
	const Framework::GameAddress lastWord = AddressOf(page + pageSize_ - 4);

	EXPECT_TRUE(MemUtil::LiveMemory().Read<uint32_t>(lastWord).has_value());
	EXPECT_EQ(MemUtil::LiveMemory().Read<uint64_t>(lastWord), std::nullopt);
}

#endif
#endif
