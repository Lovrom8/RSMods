#ifdef _WIN32
#include "../../../stdafx.h"
#include <cassert>
#include <new>
#include <stdexcept>
#include "../../../SettingEdits.hpp"
#include "../../../SongSession.hpp"
#include "../../../Mods/MissedNoteDotsChart.hpp"
#include "../../../Mods/InputGainMod.hpp"
#include "../../../Mods/GuitarSpeak.hpp"
#include "../../../Mods/MidiMod.hpp"
#include "../../../Mods/ToneBankQueue.hpp"

namespace {
	std::atomic<bool> g_countingAllocations{ false };
	std::atomic<unsigned int> g_allocationCount{ 0 };
}

void* operator new(std::size_t size) {
	if (g_countingAllocations.load(std::memory_order_relaxed))
		g_allocationCount.fetch_add(1, std::memory_order_relaxed);
	if (void* allocation = std::malloc(size))
		return allocation;
	throw std::bad_alloc();
}

void* operator new[](std::size_t size) {
	if (g_countingAllocations.load(std::memory_order_relaxed))
		g_allocationCount.fetch_add(1, std::memory_order_relaxed);
	if (void* allocation = std::malloc(size))
		return allocation;
	throw std::bad_alloc();
}

void operator delete(void* allocation) noexcept { std::free(allocation); }
void operator delete[](void* allocation) noexcept { std::free(allocation); }
void operator delete(void* allocation, std::size_t) noexcept { std::free(allocation); }
void operator delete[](void* allocation, std::size_t) noexcept { std::free(allocation); }

namespace SettingEdits {
	unsigned int writes = 0;
	std::string saved;
	void Apply(Edit edit) { ++writes; saved = edit.value; }
}

static VersionType testVersion = VersionType::RemasteredSeptember2022;
template <> uintptr_t& VersioningStruct<uintptr_t>::Get() {
	return myVersions.at(static_cast<size_t>(testVersion));
}
template <> uintptr_t VersioningStruct<uintptr_t>::GetValue() { return Get(); }
#include "../../../Offsets.cpp"
#include "../../../GameState.cpp"
#include "../../../SongTuning.cpp"
#include "../../../SongTimer.cpp"

Framework::GameVersion::Build GameVersion::Current() {
	using Framework::GameVersion::Build;
	return testVersion == VersionType::LPDecember2024 ? Build::LearnAndPlayDec2024 : Build::September2022;
}

namespace Settings {
	bool IsOn(const std::string&) { return false; }
	int GetModSetting(const std::string&) { return 0; }
	std::string ReturnSettingValue(const std::string&) { return {}; }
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
	DWORD ProtectionAt(const void* address) {
		MEMORY_BASIC_INFORMATION info{};
		assert(VirtualQuery(address, &info, sizeof(info)));
		return info.Protect;
	}
}

#define GetProcAddress TestGetProcAddress
#define GetSystemDirectoryA TestGetSystemDirectoryA
#define VirtualProtect TestVirtualProtect
#define VirtualQuery TestVirtualQuery
#define FlushInstructionCache TestFlushInstructionCache
#define CSimpleIniA TestIni
#define MEMUTIL_TESTING
#include "../../../MemUtil.cpp"
#undef MEMUTIL_TESTING
#undef CSimpleIniA
#undef FlushInstructionCache
#undef VirtualQuery
#undef VirtualProtect
#undef GetProcAddress
#undef GetSystemDirectoryA

extern "C" int __cdecl RunRealProtectionCases() {
	MemoryHostPolicy().useWineApis = false;
	auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(page);
	const unsigned char original = 0x31;
	const unsigned char replacement = 0x72;
	const unsigned int protectionCallsBeforeTransactions = g_protectCalls;
	for (unsigned int repeat = 0; repeat < 4; ++repeat) {
		page[0] = original;
		assert(MemUtil::WritePatch(page, &replacement, 1) == MemUtil::PatchResult::Installed);
		assert(page[0] == replacement && ProtectionAt(page) == PAGE_READWRITE);

		page[16] = original;
		MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
		assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
		assert(MemUtil::PatchAdr(page + 16, &replacement, 1));
		assert(MemUtil::CommitBootPatchBundle());
		assert(page[16] == replacement && ProtectionAt(page + 16) == PAGE_READWRITE);

		page[32] = original;
		MemUtil::PreparedPatchRequest request{};
		request.address = page + 32;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchSet prepared;
		assert(prepared.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));
		assert(prepared.Commit() == MemUtil::PatchResult::Installed);
		assert(page[32] == replacement && ProtectionAt(page + 32) == PAGE_READWRITE);
	}
	assert(g_protectCalls == protectionCallsBeforeTransactions);

	const unsigned int protectionCallsBeforeFailure = g_protectCalls;

	page[48] = original;
	MemUtil::PreparedPatchRequest failingRequest{};
	failingRequest.address = page + 48;
	failingRequest.kind = MemUtil::PreparedPatchKind::Bytes;
	failingRequest.replacementBytes = std::span<const unsigned char>(&replacement, 1);
	MemUtil::PreparedPatchSet failing;
	assert(failing.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&failingRequest, 1)));
	assert(VirtualFree(page, 0, MEM_RELEASE));
	assert(failing.Commit() == MemUtil::PatchResult::RollbackIncomplete);
	assert(failing.Outcome().bytes == MemUtil::PatchByteState::Unknown);
	assert(g_protectCalls == protectionCallsBeforeFailure);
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
		assert(wineLayout && "these cases need 64-bit Windows 10 or later");
		memcpy(&g_realDispatcher, real + 6, sizeof(g_realDispatcher));

		auto* stub = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		assert(stub);
		memcpy(stub, real, 15);
		return stub;
	}

	// The head jumps to a refusing handler, as the game leaves it on Wine; the tail counts its calls.
	BYTE* MakeHookedWineStub() {
		BYTE* stub = CopyProtectStub();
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
		stub[5] = 0x90;
		return stub;
	}
}

extern "C" int __cdecl RunWineStubProtectionCases() {
	auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(page);
	const unsigned char original = 0x31;
	const unsigned char replacement = 0x72;

	page[0] = original;
	assert(MemUtil::WritePatch(page, &replacement, 1) == MemUtil::PatchResult::Installed);
	assert(page[0] == replacement && ProtectionAt(page) == PAGE_READWRITE);

	page[32] = original;
	MemUtil::PreparedPatchRequest request{};
	request.address = page + 32;
	request.kind = MemUtil::PreparedPatchKind::Bytes;
	request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
	MemUtil::PreparedPatchSet prepared;
	assert(prepared.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));
	assert(prepared.Commit() == MemUtil::PatchResult::Installed);
	assert(page[32] == replacement && ProtectionAt(page + 32) == PAGE_READWRITE);
	assert(VirtualFree(page, 0, MEM_RELEASE));

	// A hook's gateway is made executable through the stub tail as well.
	auto* code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	assert(code);
	const unsigned char prologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0xC3 };
	memcpy(code, prologue, sizeof(prologue));
	MemUtil::PatchResult result = MemUtil::PatchResult::Original;
	PBYTE gateway = MemUtil::TrampHook(code, reinterpret_cast<PBYTE>(&Replacement), 5, &result);
	assert(gateway && result == MemUtil::PatchResult::Installed);
	assert(ProtectionAt(gateway) == PAGE_EXECUTE_READ);
	assert(VirtualFree(code, 0, MEM_RELEASE));
	return 1;
}

using ProtectionCase = int(__cdecl*)();
ProtectionCase g_protectionCase = RunRealProtectionCases;

extern "C" __declspec(naked) int __cdecl CheckProtectionAbi() {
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

	void TestExecutionSafePatch() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		assert(page);
		const unsigned char original[] = { 0xB8, 42, 0, 0, 0, 0xC3 };
		memcpy(page, original, sizeof(original));
		assert(FlushInstructionCache(GetCurrentProcess(), page, sizeof(original)));

		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = std::span<const unsigned char>(original, 5);
		request.replacementTarget = reinterpret_cast<uintptr_t>(&Replacement);
		request.length = 5;
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		g_spinFunction.store(reinterpret_cast<TestFunction>(page), std::memory_order_release);
		g_spinStop.store(false, std::memory_order_release);
		g_spinSawPartial.store(false, std::memory_order_release);
		g_spinCalls.store(0, std::memory_order_relaxed);
		g_workerRanWhileSuspended.store(false, std::memory_order_relaxed);
		g_frozenChecks.store(0, std::memory_order_relaxed);
		HANDLE worker = CreateThread(nullptr, 0, SpinCodeWorker, nullptr, 0, nullptr);
		assert(worker);
		while (g_spinCalls.load(std::memory_order_relaxed) < 1000)
			Sleep(0);
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(CheckWorkerFrozen);
		for (unsigned int round = 0; round < 50; ++round) {
			assert(patches.Commit() == MemUtil::PatchResult::Installed);
			assert(patches.Rollback() == MemUtil::PatchResult::Original);
		}
		MemUtil::Detail::SetExecutionSyncWhileSuspendedForTest(nullptr);
		const unsigned int callsAfterPatching = g_spinCalls.load(std::memory_order_relaxed);
		while (g_spinCalls.load(std::memory_order_relaxed) < callsAfterPatching + 1000)
			Sleep(0);
		g_spinStop.store(true, std::memory_order_release);
		assert(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		assert(CloseHandle(worker));
		assert(g_frozenChecks.load(std::memory_order_relaxed) == 100);
		assert(!g_workerRanWhileSuspended.load(std::memory_order_relaxed));
		assert(!g_spinSawPartial.load(std::memory_order_acquire));
		assert(memcmp(page, original, sizeof(original)) == 0);
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	// A thread that never leaves the span keeps every pass from committing; the set fails closed.
	void TestThreadInsideSpanFailsClosed() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		assert(page);
		const unsigned char loop[] = { 0xEB, 0xFE, 0x90, 0x90, 0x90 };
		const unsigned char replacement[] = { 0xEB, 0xFE, 0xCC, 0xCC, 0xCC };
		memcpy(page, loop, sizeof(loop));
		assert(FlushInstructionCache(GetCurrentProcess(), page, sizeof(loop)));
		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = std::span<const unsigned char>(loop, sizeof(loop));
		request.replacementBytes = std::span<const unsigned char>(replacement, sizeof(replacement));
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		HANDLE worker = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(page),
			nullptr, 0, nullptr);
		assert(worker);
		Sleep(20);
		assert(patches.Commit() == MemUtil::PatchResult::Original);
		assert(patches.ExclusionFailed());
		assert(memcmp(page, loop, sizeof(loop)) == 0);
		patches.Report("(TEST) Thread inside span");
		assert(TerminateThread(worker, 0));
		assert(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		assert(CloseHandle(worker));
		// With the thread gone the same set commits.
		assert(patches.Commit() == MemUtil::PatchResult::Installed);
		assert(memcmp(page, replacement, sizeof(replacement)) == 0);
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	// Without the opt-in a set writes with other threads running, even one inside the span.
	void TestNoExclusionWithoutOptIn() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		assert(page);
		const unsigned char loop[] = { 0xEB, 0xFE, 0x90, 0x90, 0x90 };
		const unsigned char replacement[] = { 0xEB, 0xFE, 0xCC, 0xCC, 0xCC };
		memcpy(page, loop, sizeof(loop));
		assert(FlushInstructionCache(GetCurrentProcess(), page, sizeof(loop)));
		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = std::span<const unsigned char>(loop, sizeof(loop));
		request.replacementBytes = std::span<const unsigned char>(replacement, sizeof(replacement));
		MemUtil::PreparedPatchSet patches;
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		HANDLE worker = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(page),
			nullptr, 0, nullptr);
		assert(worker);
		Sleep(20);
		assert(patches.Commit() == MemUtil::PatchResult::Installed);
		assert(!patches.ExclusionFailed());
		assert(memcmp(page, replacement, sizeof(replacement)) == 0);
		assert(TerminateThread(worker, 0));
		assert(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		assert(CloseHandle(worker));
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	void TestNewThreadRecheck() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		assert(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		assert(g_recheckRelease);
		HANDLE anchor = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
		assert(anchor);
		g_recheckCreatedThread = nullptr;
		g_recheckCreateFailed = false;
		const unsigned int untrackedBefore = MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest();
		MemUtil::Detail::SetExecutionSyncBeforeSuspendForTest(CreateThreadBeforeSuspend);
		const MemUtil::PatchResult result = patches.Commit();
		MemUtil::Detail::SetExecutionSyncBeforeSuspendForTest(nullptr);
		assert(result == MemUtil::PatchResult::Installed);
		assert(!g_recheckCreateFailed && g_recheckCreatedThread);
		assert(MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest() > untrackedBefore);
		assert(page[0] == replacement);

		assert(SetEvent(g_recheckRelease));
		assert(WaitForSingleObject(anchor, INFINITE) == WAIT_OBJECT_0);
		assert(WaitForSingleObject(g_recheckCreatedThread, INFINITE) == WAIT_OBJECT_0);
		assert(CloseHandle(anchor));
		assert(CloseHandle(g_recheckCreatedThread));
		assert(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	DWORD WINAPI ExitAtOnceWorker(void*) {
		return 0;
	}

	// A thread that has exited while a handle to it stays open is still returned by NtGetNextThread
	// but not by the Toolhelp snapshot. It cannot run, so it must not block the commit.
	void TestExitedThreadWithOpenHandle() {
		HANDLE exited = CreateThread(nullptr, 0, ExitAtOnceWorker, nullptr, 0, nullptr);
		assert(exited);
		assert(WaitForSingleObject(exited, INFINITE) == WAIT_OBJECT_0);
		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		assert(g_recheckRelease);
		HANDLE live = CreateThread(nullptr, 0, WaitForReleaseWorker, nullptr, 0, nullptr);
		assert(live);

		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		assert(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));
		const unsigned int untrackedBefore = MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest();
		const MemUtil::PatchResult result = patches.Commit();
		if (result != MemUtil::PatchResult::Installed)
			patches.Report("(TEST) Exited thread with an open handle");
		assert(result == MemUtil::PatchResult::Installed);
		assert(MemUtil::Detail::ExecutionSyncUntrackedThreadsForTest() == untrackedBefore);
		assert(page[0] == replacement);

		assert(SetEvent(g_recheckRelease));
		assert(WaitForSingleObject(live, INFINITE) == WAIT_OBJECT_0);
		assert(CloseHandle(live));
		assert(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
		assert(CloseHandle(exited));
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	void TestResumeThreadFailure() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		assert(page);
		page[0] = 1;
		const unsigned char replacement = 2;
		MemUtil::PreparedPatchRequest request{};
		request.address = page;
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1)));

		g_recheckRelease = CreateEvent(nullptr, TRUE, FALSE, nullptr);
		assert(g_recheckRelease);
		g_resumeWorkerStarted.store(false, std::memory_order_relaxed);
		g_resumeWorkerExited.store(false, std::memory_order_relaxed);
		HANDLE worker = CreateThread(nullptr, 0, ResumeFailureWorker, nullptr, 0, nullptr);
		assert(worker);
		while (!g_resumeWorkerStarted.load(std::memory_order_acquire))
			Sleep(0);
		g_resumeFailureThreadId = GetThreadId(worker);
		assert(g_resumeFailureThreadId);

		MemUtil::Detail::SetExecutionSyncResumeThreadForTest(FailSelectedResume);
		const MemUtil::PatchResult result = patches.Commit();
		MemUtil::Detail::SetExecutionSyncResumeThreadForTest(nullptr);
		assert(result == MemUtil::PatchResult::Installed);
		assert(patches.ExclusionFailed());
		assert(page[0] == replacement);
		patches.Report("(TEST) Resume failure");

		assert(SetEvent(g_recheckRelease));
		Sleep(10);
		assert(!g_resumeWorkerExited.load(std::memory_order_acquire));
		assert(ResumeThread(worker) == 1);
		assert(WaitForSingleObject(worker, INFINITE) == WAIT_OBJECT_0);
		assert(g_resumeWorkerExited.load(std::memory_order_acquire));
		assert(CloseHandle(worker));
		assert(CloseHandle(g_recheckRelease));
		g_recheckRelease = nullptr;
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}

	// A refused Append keeps the set from committing the sites appended before it.
	void TestRefusedAppendBlocksCommit() {
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		assert(page);
		page[0] = 1;
		page[16] = 3;
		const unsigned char replacement = 2;
		const unsigned char wrongExpected = 9;
		MemUtil::PreparedPatchRequest first{};
		first.address = page;
		first.kind = MemUtil::PreparedPatchKind::Bytes;
		first.replacementBytes = std::span<const unsigned char>(&replacement, 1);
		MemUtil::PreparedPatchRequest second = first;
		second.address = page + 16;
		second.expectedBytes = std::span<const unsigned char>(&wrongExpected, 1);
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		assert(patches.Append(first));
		assert(!patches.Append(second));
		assert(!patches.Append(first));
		assert(patches.Commit() == MemUtil::PatchResult::Original);
		assert(page[0] == 1 && page[16] == 3);
		assert(patches.Rollback() == MemUtil::PatchResult::Original);
		assert(page[0] == 1);
		patches.Report("(TEST) Refused append");
		patches.Reset();
		assert(patches.Append(first));
		assert(patches.Commit() == MemUtil::PatchResult::Installed);
		assert(page[0] == replacement);
		assert(VirtualFree(page, 0, MEM_RELEASE));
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
		auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		assert(page);
		// call $+5; pop eax
		const unsigned char callNext[] = { 0xE8, 0x00, 0x00, 0x00, 0x00, 0x58 };
		assert(GatewayRefused(page, callNext, 5));
		// The requested length ends inside mov eax, imm32.
		const unsigned char splitInstruction[] = { 0x90, 0xB8, 0x2A, 0x00, 0x00, 0x00 };
		assert(GatewayRefused(page + 32, splitInstruction, 5));
		// je rel32
		const unsigned char nearJcc[] = { 0x0F, 0x84, 0x00, 0x01, 0x00, 0x00 };
		assert(GatewayRefused(page + 64, nearJcc, 6));
		// je rel8, widened by the decoder.
		const unsigned char shortJcc[] = { 0x74, 0x10, 0x90, 0x90, 0x90 };
		assert(GatewayRefused(page + 96, shortJcc, 5));
		// A call after the first instruction.
		const unsigned char laterCall[] = { 0x90, 0xE8, 0x10, 0x00, 0x00, 0x00 };
		assert(GatewayRefused(page + 128, laterCall, 6));
		// Longer than the gateway snapshot.
		std::array<unsigned char, Framework::Trampoline::kMaxSpan + 1> longSpan{};
		longSpan.fill(0x90);
		assert(GatewayRefused(page + 160, longSpan, longSpan.size()));

		// A vendor entry with unknown bytes spans to the next boundary and keeps whole instructions.
		const unsigned char prologue[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0xC3 };
		memcpy(page + 256, prologue, sizeof(prologue));
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		PBYTE gateway = MemUtil::TrampHook(page + 256, reinterpret_cast<PBYTE>(&Replacement), 5, &result);
		assert(gateway && result == MemUtil::PatchResult::Installed);
		assert(memcmp(gateway, prologue, 6) == 0 && gateway[6] == 0xE9);
		uint32_t back = 0;
		memcpy(&back, gateway + 7, sizeof(back));
		assert(reinterpret_cast<uintptr_t>(gateway) + 11 + back == reinterpret_cast<uintptr_t>(page + 262));
		assert(page[256] == 0xE9 && page[261] == 0x90 && page[262] == 0xC3);

		// The same entry with a relative call in it is refused and left alone.
		const unsigned char relativePrologue[] = { 0x55, 0xE8, 0x00, 0x01, 0x00, 0x00 };
		memcpy(page + 288, relativePrologue, sizeof(relativePrologue));
		assert(!MemUtil::TrampHook(page + 288, reinterpret_cast<PBYTE>(&Replacement), 5, &result));
		assert(result == MemUtil::PatchResult::Original);
		assert(memcmp(page + 288, relativePrologue, sizeof(relativePrologue)) == 0);
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}
}

// Drives the NtGetNextThread syscall stub directly and through a suspended commit.
extern "C" int __cdecl RunNextThreadCases() {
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
	MemUtil::PreparedPatchRequest request{};
	request.address = page;
	request.kind = MemUtil::PreparedPatchKind::Bytes;
	request.replacementBytes = std::span<const unsigned char>(&replacement, 1);
	bool committed = false;
	{
		MemUtil::PreparedPatchSet patches;
		patches.RequireThreadExclusion();
		committed = patches.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&request, 1))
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
extern "C" __declspec(naked) int __cdecl CheckNextThreadAbi() {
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

	void TestInputGainAbi() {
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
		assert(stackDelta == 0 && canary == 0x13579BDF);
		assert(gain == syntheticGain);
		assert(ReadPrimaryGain(reinterpret_cast<uintptr_t>(&SyntheticGainGetter)) == syntheticGain);
		puts("Primary input gain getter stack and ST0 return PASS");
	}
}

static void TestMultiplayerTransitions() {
	using GuitarSpeak::ShouldPause;
	assert(!ShouldPause("MainMenu", true, false));
	assert(!ShouldPause("SelectionListDialog", true, false));
	assert(ShouldPause("Split_Game", true, false));
	assert(ShouldPause("SelectionListDialog", true, true));
	assert(ShouldPause("LearnASong_PreSongTunerMP", true, false));
	assert(ShouldPause("LearnASong_PreSongTuner", false, false));
	assert(!ShouldPause("LearnASong_PreSongTuner", true, false));
	assert(!ShouldPause("MainMenu", true, true));

	using namespace MidiTuning;
	const int standard[6]{};
	const int dropD[6]{ -2 };
	const int flat[6]{ -1, -1, -1, -1, -1, -1 };
	const int bassFlat[6]{ -1, -1, -1, -1 };
	assert(!UniformChange(nullptr, standard, false));
	assert(!UniformChange(dropD, standard, false));
	assert(!UniformChange(standard, dropD, true));
	assert(UniformChange(standard, flat, false));
	assert(UniformChange(bassFlat, standard, true));
	assert(!UniformChange(bassFlat, standard, false));

	assert(IsMultiplayerFlow("MP_Options", false));
	assert(IsMultiplayerFlow("LearnASong_Songs", true));
	assert(IsMultiplayerFlow("LearnASong_PreSongTunerMP", false));
	assert(IsMultiplayerFlow("SelectionListDialog", true));
	assert(!IsMultiplayerFlow("MainMenu", true));
	assert(!IsMultiplayerFlow("LearnASong_PreSongTuner", true));
	assert(DeferSongExit("SelectionListDialog"));
	assert(!DeferSongExit("LearnASong_Songs"));
	assert(AllowSongFallback(false, false));
	assert(!AllowSongFallback(false, true));
	assert(!AllowSongFallback(true, false));
}

static void TestSongSession(VersionType version) {
	testVersion = version;
	const bool remastered = version == VersionType::RemasteredSeptember2022;
	assert(Offsets::ptr_sessionRoot.Get() == (remastered ? 0x0135F54C : Offsets::baseHandle + 0xF6054C));
	assert(Offsets::ptr_learnASongPlayerVTable.Get() == (remastered ? 0x011D1430 : Offsets::baseHandle + 0xDD2C60));
	assert(Offsets::ptr_multiplayerLearnASongVTable.Get() == (remastered ? 0x011A0418 : Offsets::baseHandle + 0xDA1C30));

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

	const float seconds = 12.5f;
	memcpy(&player[0x3B4 / 4], &seconds, sizeof(seconds));
	for (auto type : { Offsets::ptr_songPlayerVTable.Get(), Offsets::ptr_learnASongPlayerVTable.Get(),
		Offsets::ptr_scoreAttackPlayerVTable.Get(), Offsets::ptr_lessonPlayerVTable.Get() }) {
		player[0] = type;
		assert(SongSession::GetCurrentPlayerPointer() == address);
		assert(SongSession::GetSongTime() == seconds);
		assert(SongSession::GetCurrentPlayerPointer(1) == 0);
		assert(SongSession::GetCurrentPlayerPointer(2) == 0);
	}

	session[0x50 / 4] = reinterpret_cast<uintptr_t>(split);
	split[0x30 / 4] = address;
	player[0] = Offsets::ptr_learnASongPlayerVTable.Get();
	for (auto type : { Offsets::ptr_multiplayerSessionVTable.Get(), Offsets::ptr_multiplayerLearnASongVTable.Get(),
		Offsets::ptr_multiplayerHeadToHeadVTable.Get(), Offsets::ptr_multiplayerDuetVTable.Get() }) {
		split[0] = type;
		assert(SongSession::GetCurrentPlayerPointer() == address);
	}

	uintptr_t second[0x580 / 4]{};
	second[0] = player[0];
	split[0x34 / 4] = reinterpret_cast<uintptr_t>(second);
	assert(SongSession::GetCurrentPlayerPointer(1) == reinterpret_cast<uintptr_t>(second));
	float time = -1.f;
	assert(SongSession::TryGetSongTime(time, 1) && time == 0.f);
	assert(SongSession::TryGetSongTimeForPlayer(address, time) && time == seconds);
	assert(!SongSession::TryGetSongTimeForPlayer(UINTPTR_MAX, time));
	assert(!SongSession::TryGetSongTimeForPlayer(0, time));
	SongTimer::SetGreyNoteTimer(6.5f);
	float greyTime;
	memcpy(&greyTime, &player[0x3DC / 4], sizeof(greyTime));
	assert(greyTime == 6.5f && second[0x3DC / 4] == 0);

	player[0x78 / 4] = 0x12340000;
	assert(SongSession::GetChart() == 0x12340000);
	GameState::currentMenu = "LearnASong_PreSongTunerMP";
	assert(!Contains(GameState::currentMenu, GameState::songModes));
	assert(SongSession::GetSongTime() == 0.f);
	assert(GameState::Menus::IsInMultiplayerTunerMenus());
	assert(!SongSession::TryGetSongTime(time));
	GameState::currentMenu = "LearnASong_PauseTunerMP";
	assert(GameState::Menus::IsInMultiplayerTunerMenus());
	assert(!GameState::Menus::IsInPreSongTuner());

	split[0] = Offsets::ptr_multiplayerLearnASongVTable.Get();
	GameState::currentMenu = "Split_Game";
	assert(Contains(GameState::currentMenu, GameState::songModes));
	assert(GameState::Menus::IsInLearnASongModes());
	assert(GameState::Menus::IsInLASPlayingModes());
	assert(GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	assert(!Contains(GameState::currentMenu, GameState::lasPauseMenus));
	assert(SongSession::GetSongTime() == seconds);

	// The old timer lookup treated these values as pointers.
	for (auto bad : { 0xF0u, 0x3F800000u }) {
		player[0x538 / 4] = bad;
		assert(SongSession::GetSongTime() == seconds);
	}

	uintptr_t chart[0x150 / 4]{};
	player[0x78 / 4] = reinterpret_cast<uintptr_t>(chart);
	assert(MissedNoteDots::GetSoloChart() == 0);
	session[0x50 / 4] = address;
	assert(MissedNoteDots::GetSoloChart() == reinterpret_cast<uintptr_t>(chart));
	session[0x50 / 4] = reinterpret_cast<uintptr_t>(split);
	std::vector<MissedNoteDots::PhraseTiming> phrases;
	phrases.reserve(MissedNoteDots::kMaxPhraseTimings);
	MissedNoteDots::PhraseTiming records[]{ { 0, 1.f, 6.f, {} }, { 1, 6.f, 12.f, {} } };
	chart[0x64 / 4] = reinterpret_cast<uintptr_t>(records);
	chart[0x68 / 4] = chart[0x6C / 4] = reinterpret_cast<uintptr_t>(records + 2);
	float length = 0.f;
	assert(!MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	memcpy(&chart[0x148 / 4], &seconds, sizeof(seconds));
	assert(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	assert(length == seconds && phrases.size() == 2 && phrases[1].start == 6.f);
	chart[0x68 / 4]--;
	assert(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases));
	assert(phrases.empty() && length == seconds);
	chart[0x68 / 4]++;
	records[0].next = NAN;
	assert(MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases) && phrases.empty());
	chart[0x148 / 4] = 0x7FC00000;
	assert(!MissedNoteDots::ReadChart(SongSession::GetChart(), length, phrases) && length == 0.f);
	second[0x78 / 4] = reinterpret_cast<uintptr_t>(chart);
	int16_t strings[]{ -9, -7, -7, -7, -7, -7 };
	chart[0x110 / 4] = reinterpret_cast<uintptr_t>(strings);
	chart[0x114 / 4] = chart[0x118 / 4] = reinterpret_cast<uintptr_t>(strings + 6);
	const auto tuning = SongTuning::GetCurrentTuning(false, 1);
	assert(tuning && static_cast<int8_t>((*tuning)[0]) == -9 && static_cast<int8_t>((*tuning)[5]) == -7);
	strings[2] = 300;
	assert(!SongTuning::GetCurrentTuning(false, 1));
	memset(strings, 0, sizeof(strings));
	assert(SongTuning::GetCurrentTuning(false, 1).has_value());
	chart[0x114 / 4] -= 2;
	assert(!SongTuning::GetCurrentTuning(false, 1));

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
	assert(SongSession::GetNoteData(false) == reinterpret_cast<uintptr_t>(las));
	uintptr_t otherEntries[34]{};
	uint32_t otherLas[20]{};
	otherLas[0] = las[0];
	otherLas[3] = split[0x34 / 4];
	otherEntries[0x84 / 4] = entries[0x84 / 4];
	otherEntries[0x74 / 4] = reinterpret_cast<uintptr_t>(otherLas);
	uintptr_t otherComponents[]{ 0, reinterpret_cast<uintptr_t>(otherEntries),
		reinterpret_cast<uintptr_t>(otherEntries + std::size(otherEntries)) };
	second[0x18 / 4] = reinterpret_cast<uintptr_t>(otherComponents);
	assert(SongSession::GetNoteData(false, 1) == reinterpret_cast<uintptr_t>(otherLas));
	otherEntries[0x74 / 4] = 0;
	assert(!SongSession::GetNoteData(false, 1));
	otherComponents[2]--;
	assert(!SongSession::GetNoteData(false, 1));
	assert(!SongSession::GetNoteData(true));
	GameState::currentMenu = "LearnASong_Pause";
	assert(GameState::Menus::IsInLearnASongPauseModes());
	assert(Contains(GameState::currentMenu, GameState::songModes));
	assert(GameState::Menus::IsInLearnASongModes());
	assert(GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	GameState::currentMenu = "SelectionListDialog";
	assert(!GameState::Menus::IsInTuningMenus() && !GameState::Menus::IsInPreSongTuner());
	assert(!Contains(GameState::currentMenu, GameState::songModes));
	assert(!GameState::Menus::IsInLearnASongModes());
	assert(!GameState::Menus::IsInLASPlayingModes());
	assert(!GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
	las[0x34 / 4] = 257;
	sa[0x3C / 4] = 257;
	SongSession::ResetNoteStreak(GameState::currentMenu);
	assert(las[0x34 / 4] == 257 && sa[0x3C / 4] == 257);

	// A render-thread snapshot can differ from the menu cached by MainThread.
	SongSession::ResetNoteStreak("Split_Game");
	GameState::currentMenu = "Split_Game";
	assert(las[0x34 / 4] == 0 && sa[0x3C / 4] == 257);

	las[0x34 / 4] = 99;
	player[0] = Offsets::ptr_scoreAttackPlayerVTable.Get();
	for (const auto type : { Offsets::ptr_multiplayerHeadToHeadVTable.Get(), Offsets::ptr_multiplayerDuetVTable.Get() }) {
		split[0] = type;
		assert(GameState::Menus::IsInScoreAttackModes());
		assert(!GameState::Menus::IsInLearnASongModes());
		assert(!GameState::Menus::IsInModesWithAllowedFastRiffRepeater());
		assert(!GameState::Menus::IsInLASPlayingModes());
		assert(SongSession::GetNoteData(true) == reinterpret_cast<uintptr_t>(sa));
	}
	GameState::currentMenu = "ScoreAttack_Game";
	SongSession::ResetNoteStreak(GameState::currentMenu);
	assert(las[0x34 / 4] == 99 && sa[0x3C / 4] == 0);
	GameState::currentMenu.clear();
	components[1] = 0;
	assert(SongSession::GetNoteData(false) == 0);

	player[0] = 0x12345678;
	assert(SongSession::GetCurrentPlayerPointer() == 0);
	split[0x30 / 4] = 0;
	assert(SongSession::GetCurrentPlayerPointer() == 0);
	session[0x50 / 4] = 0;
	assert(SongSession::GetSongTime() == 0.f);

	void* page = VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
	assert(page);
	session[0x50 / 4] = reinterpret_cast<uintptr_t>(page);
	assert(SongSession::GetCurrentPlayerPointer() == 0);
	assert(SongSession::GetSongTime() == 0.f);
	serviceSlot = originalSlot;
	assert(VirtualFree(page, 0, MEM_RELEASE));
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
		assert(bank[0] == 7);
		assert(bank[1] == (state == 2 ? 2u : 1u));
		assert(request == (state == 2 ? 0u : 0x5678u));
	}
}

int main(int argc, char** argv) {
	if (argc == 1) {
		Offsets::Initialize();
		TestToneBankQueue();
		TestMultiplayerTransitions();
		TestSongSession(VersionType::RemasteredSeptember2022);
		TestSongSession(VersionType::LPDecember2024);
	}

	const std::vector<BYTE> validPe = MakeTestPe32();
	const auto syscallNumber = MemUtil::Detail::ExtractSyscallFromPE(validPe, "NtProtectVirtualMemory");
	assert(syscallNumber && *syscallNumber == 0x12345678);
	std::vector<BYTE> truncatedPe = validPe;
	truncatedPe.resize(sizeof(IMAGE_DOS_HEADER) - 1);
	assert(!MemUtil::Detail::ExtractSyscallFromPE(truncatedPe, "NtProtectVirtualMemory"));
	std::vector<BYTE> malformedPe = validPe;
	IMAGE_DOS_HEADER malformedDos{};
	memcpy(&malformedDos, malformedPe.data(), sizeof(malformedDos));
	malformedDos.e_lfanew = static_cast<LONG>(0x7fffffff);
	memcpy(malformedPe.data(), &malformedDos, sizeof(malformedDos));
	assert(!MemUtil::Detail::ExtractSyscallFromPE(malformedPe, "NtProtectVirtualMemory"));
	std::vector<BYTE> nonX86Pe = validPe;
	const WORD amd64 = IMAGE_FILE_MACHINE_AMD64;
	memcpy(nonX86Pe.data() + 0x84, &amd64, sizeof(amd64));
	assert(!MemUtil::Detail::ExtractSyscallFromPE(nonX86Pe, "NtProtectVirtualMemory"));
	std::vector<BYTE> truncatedCodePe = validPe;
	const DWORD shortCodeRva = 0x11FE;
	memcpy(truncatedCodePe.data() + 0x22E, &shortCodeRva, sizeof(shortCodeRva));
	assert(!MemUtil::Detail::ExtractSyscallFromPE(truncatedCodePe, "NtProtectVirtualMemory"));
	if (argc == 2 && strcmp(argv[1], "hooked_wine_stub") == 0) {
		g_protectStub = MakeHookedWineStub();
		assert(MemUtil::IsRunningOnWine() && MemoryHostPolicy().useWineApis);
		g_protectionCase = RunWineStubProtectionCases;
		assert(CheckProtectionAbi());
		assert(g_wineDispatcherCalls > 0 && g_refusedProtectCalls == 0 && g_protectCalls == 0);
		puts("Hooked Wine stub tail ABI PASS");
		return 0;
	}
	if (argc > 1) {
		g_wineExport = argv[1];
		if (argc > 2) g_override = argv[2];
		if (argc > 3) g_hostName = argv[3];
		const char* expectedHost = strcmp(argv[1], "native") == 0 ? "Windows" : "Wine";
		if (g_hostName && strcmp(g_hostName, "Linux") == 0) expectedHost = "Wine-Linux";
		if (g_hostName && strcmp(g_hostName, "Darwin") == 0) expectedHost = "Wine-macOS";
		if (argc > 4) g_savedHost = expectedHost;
		assert(MemUtil::IsRunningOnWine() == (strcmp(argv[1], "native") != 0));
		assert(strcmp(MemUtil::DetectedHost(), expectedHost) == 0);
		const bool expectedWineApis = strcmp(g_override, "wine") == 0
			|| strcmp(expectedHost, "Windows") != 0;
		assert(MemoryHostPolicy().useWineApis == expectedWineApis);
		g_override = "changed";
		g_hostName = "changed";
		assert(MemoryHostPolicy().useWineApis == expectedWineApis);
		assert(strcmp(MemUtil::DetectedHost(), expectedHost) == 0);
		MemUtil::LogMemoryProtectionPolicy();
		assert(SettingEdits::writes == (argc > 4 ? 0u : 1u));
		if (argc <= 4) assert(SettingEdits::saved == expectedHost);
		MemUtil::LogMemoryProtectionPolicy();
		assert(SettingEdits::writes == (argc > 4 ? 0u : 1u));
		if (!expectedWineApis) {
			void* memory = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
			assert(memory);
			g_failQuery = true;
			MEMORY_BASIC_INFORMATION info{};
			assert(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(memory, &info, sizeof(info))));
			assert(info.Protect == PAGE_READWRITE);
			assert(VirtualFree(memory, 0, MEM_RELEASE));
			assert(CheckProtectionAbi());
			assert(MemUtil::Detail::ResolveNextThreadDispatch() && MemUtil::Detail::useNextThreadSyscall);
			assert(CheckNextThreadAbi());
			puts("Windows NtGetNextThread syscall ABI PASS");
			puts("Windows transaction protection ABI PASS");
			puts("Windows syscall first PASS");
		}
		if (expectedWineApis) {
			g_failQuery = true;
			MEMORY_BASIC_INFORMATION info{};
			assert(!NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(nullptr, &info, sizeof(info))));
		}
		puts("Detection PASS");
		return 0;
	}
	// The Wine-host cases below count VirtualProtect calls, so they run without a Wine stub tail.
	g_protectStub = MakeUnrecognisedStub();
	TestInputGainAbi();
	assert(MemUtil::IsRunningOnWine());
	MemUtil::LogMemoryProtectionPolicy();
	const bool configuredWineApis = MemoryHostPolicy().useWineApis;
	MemoryHostPolicy().useWineApis = false;
	g_unresolveSyscalls = true;
	void* fallbackMemory = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	assert(fallbackMemory);
	const unsigned char fallbackReplacement = 0x72;
	static_cast<unsigned char*>(fallbackMemory)[0] = 0x31;
	assert(MemUtil::WritePatch(fallbackMemory, &fallbackReplacement, 1) == MemUtil::PatchResult::Installed);
	assert(static_cast<unsigned char*>(fallbackMemory)[0] == fallbackReplacement);
	assert(ProtectionAt(fallbackMemory) == PAGE_READWRITE && g_protectCalls == 2);
	const unsigned int queriesBeforeFallback = g_queryCalls;
	MEMORY_BASIC_INFORMATION fallbackInfo{};
	assert(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(fallbackMemory, &fallbackInfo, sizeof(fallbackInfo))));
	assert(fallbackInfo.Protect == PAGE_READWRITE && g_queryCalls == queriesBeforeFallback + 1);
	assert(VirtualFree(fallbackMemory, 0, MEM_RELEASE));
	g_unresolveSyscalls = false;
	MemoryHostPolicy().useWineApis = configuredWineApis;
	g_protectCalls = g_openCalls = g_restoreCalls = g_queryCalls = 0;
	MemUtil::LogMemoryProtectionPolicy();
	auto* patternPages = static_cast<unsigned char*>(VirtualAlloc(nullptr, 8192,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(patternPages);
	const unsigned char signature[] = { 0xAA, 0xBB, 0xCC, 0xDD };
	DWORD fallbackOldProtection = 0;
	memcpy(patternPages + 64, signature, sizeof(signature));
	patternPages[4094] = signature[0];
	patternPages[4095] = signature[1];
	assert(VirtualProtect(patternPages + 4096, 4096, PAGE_NOACCESS, &fallbackOldProtection));
	assert(MemUtil::FindPattern<uint32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages + 4094)),
		2, const_cast<PBYTE>(signature), "xxxx") == 0);
	assert(MemUtil::FindPattern<uint32_t>(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages)),
		68, const_cast<PBYTE>(signature), "xxxx")
		== static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patternPages + 64)));
	assert(VirtualFree(patternPages, 0, MEM_RELEASE));

	const bool savedHostPolicy = MemoryHostPolicy().useWineApis;
	MemoryHostPolicy().useWineApis = true;
	auto* preparedPage = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(preparedPage);
	unsigned char originalA[] = { 0xE8, 0, 0, 0, 0 };
	const unsigned char originalB[] = { 6, 7, 8, 9, 10 };
	const uintptr_t originalCallTarget = reinterpret_cast<uintptr_t>(&TestCallOriginal);
	const uintptr_t firstPreparedSite = reinterpret_cast<uintptr_t>(preparedPage + 16);
	const uint32_t originalCallRelative = static_cast<uint32_t>(originalCallTarget - (firstPreparedSite + 5));
	memcpy(originalA + 1, &originalCallRelative, sizeof(originalCallRelative));
	memcpy(preparedPage + 16, originalA, sizeof(originalA));
	memcpy(preparedPage + 48, originalB, sizeof(originalB));
	const std::array<MemUtil::PreparedPatchRequest, 2> preparedRequests = {{
		{ preparedPage + 16, MemUtil::PreparedPatchKind::Call,
			{}, originalCallTarget,
			reinterpret_cast<uintptr_t>(&Replacement), false },
		{ preparedPage + 48, MemUtil::PreparedPatchKind::Jump,
			std::span<const unsigned char>(originalB, sizeof(originalB)), 0,
			reinterpret_cast<uintptr_t>(&Replacement), false }
	}};
	const unsigned char mismatch[] = { 0xCC, 7, 8, 9, 10 };
	MemUtil::PreparedPatchRequest mismatchRequest = preparedRequests[1];
	mismatchRequest.expectedBytes = std::span<const unsigned char>(mismatch, sizeof(mismatch));
	MemUtil::PreparedPatchSet mismatchSet;
	const unsigned int mismatchOpens = g_openCalls;
	assert(!mismatchSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&mismatchRequest, 1)));
	assert(g_openCalls == mismatchOpens && memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	MemUtil::PreparedPatchSet preparedSet;
	const unsigned int queriesBeforePrepared = g_queryCalls;
	assert(preparedSet.Prepare(preparedRequests));
	assert(g_queryCalls - queriesBeforePrepared == 2);
	const unsigned int opensBeforePrepared = g_openCalls;
	const unsigned int restoresBeforePrepared = g_restoreCalls;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult preparedInstall = preparedSet.Commit();
	g_countingAllocations = false;
	assert(preparedInstall == MemUtil::PatchResult::Installed);
	assert(g_allocationCount == 0);
	assert(g_openCalls - opensBeforePrepared == 1 && g_restoreCalls - restoresBeforePrepared == 1);
	uint32_t installedCallRelative = 0;
	memcpy(&installedCallRelative, preparedPage + 17, sizeof(installedCallRelative));
	assert(preparedPage[16] == 0xE8 && firstPreparedSite + 5 + installedCallRelative
		== reinterpret_cast<uintptr_t>(&Replacement));
	assert(preparedPage[48] == 0xE9);
	assert(!preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&mismatchRequest, 1)));
	assert(preparedSet.Size() == preparedRequests.size());
	assert(preparedSet.SiteAddress(0) == firstPreparedSite);
	assert(preparedSet.Outcome().bytes == MemUtil::PatchByteState::Replacement);
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult preparedRollback = preparedSet.Rollback();
	g_countingAllocations = false;
	assert(preparedRollback == MemUtil::PatchResult::Original && g_allocationCount == 0);
	assert(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);
	assert(memcmp(preparedPage + 48, originalB, sizeof(originalB)) == 0);

	assert(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failCall = g_protectCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult openFailure = preparedSet.Commit();
	g_countingAllocations = false;
	assert(openFailure == MemUtil::PatchResult::Original && g_allocationCount == 0);
	g_failCall = 0;
	assert(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	assert(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failFlushCall = g_flushCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult flushRollback = preparedSet.Commit();
	g_countingAllocations = false;
	assert(flushRollback == MemUtil::PatchResult::Original && g_allocationCount == 0);
	g_failFlushCall = 0;
	assert(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);

	assert(preparedSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(preparedRequests.data(), 1)));
	g_failFlushFrom = g_flushCalls + 1;
	g_allocationCount = 0;
	g_countingAllocations = true;
	const MemUtil::PatchResult incompleteRollback = preparedSet.Commit();
	g_countingAllocations = false;
	assert(incompleteRollback == MemUtil::PatchResult::RollbackIncomplete && g_allocationCount == 0);
	g_failFlushFrom = 0;
	assert(memcmp(preparedPage + 16, originalA, sizeof(originalA)) == 0);
	assert(VirtualFree(preparedPage, 0, MEM_RELEASE));
	MemoryHostPolicy().useWineApis = savedHostPolicy;
	g_protectCalls = g_openCalls = g_restoreCalls = g_queryCalls = 0;
	g_failCall = g_failFrom = 0;
	g_failFlushCall = g_failFlushFrom = 0;

	auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(page);
	page[0] = 1;
	page[1] = 2;
	const unsigned char first = 3, second = 4;
	const unsigned int protectionsBeforeAllocationFailure = g_protectCalls;
	try {
		MemUtil::WritePatch(page, &first, static_cast<size_t>(-1));
		assert(false);
	}
	catch (const std::length_error&) {}
	assert(g_protectCalls == protectionsBeforeAllocationFailure);
	assert(ProtectionAt(page) == PAGE_READWRITE && page[0] == 1);

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page, &first, 1));
	assert(page[0] == 1);
	MemUtil::FailBootPatchBundle();
	assert(!MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	assert(!MemUtil::CommitBootPatchBundle());
	assert(page[0] == 1 && g_protectCalls == 0);

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page, &first, 1));
	assert(!MemUtil::PatchAdr(page, &second, 1));
	assert(!MemUtil::CommitBootPatchBundle());
	assert(page[0] == 1 && g_protectCalls == 0);

	auto* overflowPage = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(overflowPage);
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	for (size_t i = 0; i < MemUtil::PreparedPatchSet::MaxSites; ++i)
		assert(MemUtil::PatchAdr(overflowPage + i, &first, 1));
	assert(!MemUtil::PatchAdr(overflowPage + MemUtil::PreparedPatchSet::MaxSites, &first, 1));
	assert(!MemUtil::CommitBootPatchBundle());
	assert(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
	assert(overflowPage[0] == 0 && overflowPage[MemUtil::PreparedPatchSet::MaxSites - 1] == 0);
	assert(VirtualFree(overflowPage, 0, MEM_RELEASE));

	// Shared members query once each and open and restore their common region once.
	const unsigned int queriesBeforeBundle = g_queryCalls;
	const unsigned int opensBeforeBundle = g_openCalls;
	const unsigned int restoresBeforeBundle = g_restoreCalls;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page, &first, 1));
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	assert(MemUtil::PatchAdr(page + 1, &second, 1));
	assert(MemUtil::CommitBootPatchBundle());
	assert(g_queryCalls - queriesBeforeBundle == 2);
	assert(g_openCalls - opensBeforeBundle == 1);
	assert(g_restoreCalls - restoresBeforeBundle == 1);
	page[0] = 1;
	page[1] = 2;
	void* pointerSlot = nullptr;
	void* pointerValue = reinterpret_cast<void*>(&Replacement);
	assert(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(&pointerSlot), pointerValue, 0));
	assert(pointerSlot == pointerValue);

	page[2] = 1;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page + 2, &first, 1));
	g_armRestoreFailureAddress = page + 2;
	assert(!MemUtil::CommitBootPatchBundle());
	assert(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
	assert(page[2] == first && ProtectionAt(page + 2) == PAGE_EXECUTE_READWRITE);
	g_failRestoreAddress = nullptr;
	DWORD restoredProtection = 0;
	assert(VirtualProtect(page, 4096, PAGE_READWRITE, &restoredProtection));
	page[2] = 1;

	// Fail each open and the final restore; a single restore failure is retried.
	for (unsigned int failure = 1; failure <= 2; ++failure) {
		g_protectCalls = 0;
		g_failCall = failure;
		MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
		assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
		assert(MemUtil::PatchAdr(page, &first, 1));
		assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
		assert(MemUtil::PatchAdr(page + 1, &second, 1));
		const bool enabled = MemUtil::CommitBootPatchBundle();
		assert(enabled == MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));
		assert(enabled == (failure == 2));
		if (enabled) {
			assert(page[0] == first && page[1] == second);
			assert(ProtectionAt(page) == PAGE_READWRITE);
		}
		else {
			assert(page[0] == 1 && page[1] == 2);
		}
		page[0] = 1;
		page[1] = 2;
	}
	g_failCall = 0;

	g_protectCalls = 0;
	g_failCall = 0;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page, &first, 1));
	g_slowCall = true;
	assert(MemUtil::CommitBootPatchBundle());
	assert(page[0] == first && MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::UltrafastCore));

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::SignIn);
	assert(MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::SignIn));
	assert(!MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::ProfileAutoLoad));
	assert(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::SignIn));
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::SourceSignIn));
	assert(MemUtil::CommitBootPatchBundle());
	assert(!MemUtil::BootPatchBundleStaging(Framework::BootPatch::Bundle::SignIn));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::ProfileAutoLoad);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::ProfileAutoLoad));
	MemUtil::FailBootPatchBundle();
	assert(!MemUtil::CommitBootPatchBundle());
	assert(MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::SignIn));
	assert(!MemUtil::BootPatchBundleEnabled(Framework::BootPatch::Bundle::ProfileAutoLoad));

	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(page, &second, 1));
	page[0] = 9;
	assert(!MemUtil::CommitBootPatchBundle());
	assert(page[0] == 9);

	// Trampolines are executable before publication, while the source stays untouched.
	g_failCall = 0;
	const unsigned char code[] = { 0xB8, 42, 0, 0, 0, 0xC3 };
	memcpy(page + 64, code, sizeof(code));
	DWORD previous = 0;
	MEMORY_BASIC_INFORMATION gatewayInfo{};
	assert(VirtualProtect(page, 4096, PAGE_EXECUTE_READWRITE, &previous));
	using Function = int(__cdecl*)();
	const auto original = reinterpret_cast<Function>(page + 64);
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE gateway = MemUtil::TrampHook(page + 64, reinterpret_cast<PBYTE>(&Replacement), 5);
	assert(gateway && original() == 42);
	assert(reinterpret_cast<Function>(gateway)() == 42);
	assert(MemUtil::CommitBootPatchBundle());
	assert(original() == 7 && reinterpret_cast<Function>(gateway)() == 42);
	assert(MemUtil::PatchAdr(page + 64, code, sizeof(code)));
	assert(VirtualQuery(gateway, &gatewayInfo, sizeof(gatewayInfo)));
	assert(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(gateway)() == 42);

	// A failed bundle keeps a staged gateway when its source write was attempted.
	memcpy(page + 96, code, sizeof(code));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE retainedGateway = MemUtil::TrampHook(page + 96,
		reinterpret_cast<PBYTE>(&Replacement), 5);
	assert(retainedGateway);
	g_failFlush = true;
	g_failFlushAddress = page + 96;
	assert(!MemUtil::CommitBootPatchBundle());
	g_failFlush = false;
	g_failFlushAddress = nullptr;
	assert(VirtualQuery(retainedGateway, &gatewayInfo, sizeof(gatewayInfo)));
	assert(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(retainedGateway)() == 42);
	assert(memcmp(page + 96, code, sizeof(code)) == 0);

	// A bundle rejected before its first source write frees its staged gateway.
	memcpy(page + 112, code, sizeof(code));
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	PBYTE unpublishedGateway = MemUtil::TrampHook(page + 112,
		reinterpret_cast<PBYTE>(&Replacement), 5);
	assert(unpublishedGateway);
	page[112] = 0xCC;
	assert(!MemUtil::CommitBootPatchBundle());
	assert(VirtualQuery(unpublishedGateway, &gatewayInfo, sizeof(gatewayInfo)));
	assert(gatewayInfo.State == MEM_COMMIT && reinterpret_cast<Function>(unpublishedGateway)() == 42);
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
	assert(relativeSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&relativeRequest, 1)));
	PBYTE relocatedCall = static_cast<PBYTE>(relativeSet.NativeEntry(0));
	assert(relocatedCall && reinterpret_cast<Function>(relocatedCall)() == 42);
	assert(relativeSet.Commit() == MemUtil::PatchResult::Installed);
	assert(reinterpret_cast<Function>(page + 224)() == 7);
	assert(relativeSet.Rollback() == MemUtil::PatchResult::Original);
	assert(reinterpret_cast<Function>(page + 224)() == 42);
	assert(reinterpret_cast<Function>(relocatedCall)() == 42);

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
	assert(!partialSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&partialRequest, 1)));

	unsigned char internalBranch[] = { 0xEB, 0x00, 0x90, 0x90, 0x90 };
	memcpy(page + 288, internalBranch, sizeof(internalBranch));
	MemUtil::PreparedPatchRequest internalRequest = relativeRequest;
	internalRequest.address = page + 288;
	internalRequest.expectedBytes = std::span<const unsigned char>(internalBranch, sizeof(internalBranch));
	MemUtil::PreparedPatchSet internalSet;
	assert(!internalSet.Prepare(std::span<const MemUtil::PreparedPatchRequest>(&internalRequest, 1)));
	assert(memcmp(page + 288, internalBranch, sizeof(internalBranch)) == 0);

	unsigned char internalCall[] = { 0xE8, 0xFB, 0xFF, 0xFF, 0xFF };
	memcpy(page + 304, internalCall, sizeof(internalCall));
	MemUtil::PreparedPatchRequest internalCallRequest = relativeRequest;
	internalCallRequest.address = page + 304;
	internalCallRequest.expectedBytes = std::span<const unsigned char>(internalCall, sizeof(internalCall));
	MemUtil::PreparedPatchSet internalCallSet;
	assert(!internalCallSet.Prepare(
		std::span<const MemUtil::PreparedPatchRequest>(&internalCallRequest, 1)));
	assert(memcmp(page + 304, internalCall, sizeof(internalCall)) == 0);

	unsigned char laterBranch[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0xEB, 0x00 };
	memcpy(page + 320, laterBranch, sizeof(laterBranch));
	MemUtil::PreparedPatchRequest laterBranchRequest = relativeRequest;
	laterBranchRequest.address = page + 320;
	laterBranchRequest.expectedBytes = std::span<const unsigned char>(laterBranch, sizeof(laterBranch));
	MemUtil::PreparedPatchSet laterBranchSet;
	assert(!laterBranchSet.Prepare(
		std::span<const MemUtil::PreparedPatchRequest>(&laterBranchRequest, 1)));
	assert(memcmp(page + 320, laterBranch, sizeof(laterBranch)) == 0);

	// A patch across two pages restores each page's own protection.
	auto* pair = static_cast<unsigned char*>(VirtualAlloc(nullptr, 8192,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(pair);
	memset(pair, 0xCC, 8192);
	const uint64_t originalValue = 0x1122334455667788ULL;
	const uint64_t replacementValue = 0x8877665544332211ULL;
	memcpy(pair + 4092, &originalValue, sizeof(originalValue));
	assert(VirtualProtect(pair + 4096, 4096, PAGE_EXECUTE_READ, &previous));
	const unsigned char spanning[] = { 1, 2, 3, 4 };
	assert(MemUtil::WritePatch(pair + 4094, spanning, sizeof(spanning)) == MemUtil::PatchResult::Installed);
	assert(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	assert(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	assert(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(pair + 4092), replacementValue, 1));
	assert(memcmp(pair + 4092, &replacementValue, sizeof(replacementValue)) == 0);
	assert(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	const uint64_t failedRestoreValue = 0xA1B2C3D4E5F60718ULL;
	g_failRestoreAddress = pair + 4092;
	assert(MemUtil::SetStaticValue(reinterpret_cast<uintptr_t>(pair + 4092), failedRestoreValue, 1));
	g_failRestoreAddress = nullptr;
	assert(memcmp(pair + 4092, &failedRestoreValue, sizeof(failedRestoreValue)) == 0);
	assert(ProtectionAt(pair) == PAGE_EXECUTE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	assert(VirtualProtect(pair, 4096, PAGE_READWRITE, &previous));
	assert(MemUtil::WritePatch(pair + 4094, spanning, sizeof(spanning)) == MemUtil::PatchResult::Installed);

	// Opening the second page fails: the first page is restored and the bytes stay original.
	g_failCall = g_protectCalls + 2;
	const unsigned char other[] = { 5, 6, 7, 8 };
	assert(MemUtil::WritePatch(pair + 4094, other, sizeof(other)) == MemUtil::PatchResult::Original);
	assert(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	assert(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);

	// A failed rollback flush keeps the result incomplete even when bytes match.
	g_failCall = 0;
	g_failFlush = true;
	assert(MemUtil::WritePatch(pair + 4094, other, sizeof(other)) == MemUtil::PatchResult::RollbackIncomplete);
	g_failFlush = false;
	assert(memcmp(pair + 4094, spanning, sizeof(spanning)) == 0);
	assert(ProtectionAt(pair) == PAGE_READWRITE && ProtectionAt(pair + 4096) == PAGE_EXECUTE_READ);
	assert(VirtualFree(pair, 0, MEM_RELEASE));

	// A later member failure rolls earlier bytes back to their pre-install protection snapshots.
	auto* firstPage = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	auto* secondPage = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	assert(firstPage && secondPage);
	firstPage[0] = 11;
	secondPage[0] = 12;
	assert(VirtualProtect(secondPage, 4096, PAGE_EXECUTE_READ, &previous));
	const unsigned char firstReplacement = 21, secondReplacement = 22;
	MemUtil::BeginBootPatchBundle(Framework::BootPatch::Bundle::UltrafastCore);
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcStorePrefetch));
	assert(MemUtil::PatchAdr(firstPage, &firstReplacement, 1));
	assert(MemUtil::BootPatchMember(Framework::BootPatch::Member::DlcOwnership));
	assert(MemUtil::PatchAdr(secondPage, &secondReplacement, 1));
	g_armRestoreFailureAddress = firstPage;
	g_failFlush = true;
	g_failFlushAddress = secondPage;
	assert(!MemUtil::CommitBootPatchBundle());
	g_failFlush = false;
	g_failFlushAddress = nullptr;
	g_failRestoreAddress = nullptr;
	assert(firstPage[0] == 11 && secondPage[0] == 12);
	assert(ProtectionAt(firstPage) == PAGE_EXECUTE_READWRITE);
	assert(ProtectionAt(secondPage) == PAGE_EXECUTE_READ);
	assert(VirtualFree(firstPage, 0, MEM_RELEASE));
	assert(VirtualFree(secondPage, 0, MEM_RELEASE));

	// A written hook whose protection restore keeps failing stays installed with a live, sealed trampoline.
	memcpy(page + 128, code, sizeof(code));
	const auto standalone = reinterpret_cast<Function>(page + 128);
	assert(ProtectionAt(page) == PAGE_EXECUTE_READWRITE);
	assert(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &previous));
	g_failFrom = g_protectCalls + 3;
	MemUtil::PatchResult outcome = MemUtil::PatchResult::Original;
	uintptr_t published = 0;
	PBYTE live = MemUtil::TrampHook(page + 128, reinterpret_cast<PBYTE>(&Replacement), 5, &outcome, &published);
	g_failFrom = 0;
	assert(outcome == MemUtil::PatchResult::Installed);
	assert(live && published == reinterpret_cast<uintptr_t>(live));
	assert(page[128] == 0xE9);
	assert(ProtectionAt(page) == PAGE_EXECUTE_READWRITE);
	assert(ProtectionAt(live) == PAGE_EXECUTE_READ);
	assert(standalone() == 7 && reinterpret_cast<Function>(live)() == 42);

	// A hook that never reached the source reports the original state.
	memcpy(page + 192, code, sizeof(code));
	g_failFrom = g_protectCalls + 2;
	PBYTE refused = MemUtil::TrampHook(page + 192, reinterpret_cast<PBYTE>(&Replacement), 5, &outcome);
	g_failFrom = 0;
	assert(!refused && outcome == MemUtil::PatchResult::Original);
	assert(memcmp(page + 192, code, sizeof(code)) == 0);
	assert(reinterpret_cast<Function>(page + 192)() == 42);

	MEMORY_BASIC_INFORMATION info{};
	assert(NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(page, &info, sizeof(info))));
	assert(!NT_SUCCESS(MemUtil::HookedQueryVirtualMemory(page, nullptr, 0)));
	assert(VirtualFree(page, 0, MEM_RELEASE));
	TestExecutionSafePatch();
	TestNewThreadRecheck();
	TestExitedThreadWithOpenHandle();
	TestResumeThreadFailure();
	TestThreadInsideSpanFailsClosed();
	TestNoExclusionWithoutOptIn();
	TestRefusedAppendBlocksCommit();
	TestGatewayRefusals();
	puts("Boot bundle and documented memory paths ALL PASS");
}

#endif
