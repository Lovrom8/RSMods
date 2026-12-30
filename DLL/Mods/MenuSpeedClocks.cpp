#include "../stdafx.h"
#include "MenuSpeedClocks.hpp"

#include <array>
#include <cstring>
#include <intrin.h>

#include "../MemUtil.hpp"
#include "../MenuSpeedPolicy.hpp"

#pragma intrinsic(_ReturnAddress)

namespace {
	// push ecx / call [import] / pop ecx / ret, with the import's address left open.
	constexpr std::array<unsigned char, 9> kTickCountBytes{ 0x51, 0xFF, 0x15, 0, 0, 0, 0, 0x59, 0xC3 };
	constexpr size_t kTickCountAddressAt = 3;
	constexpr size_t kTickCountAddressEnd = 7;
	constexpr size_t kJumpLength = 5;
	// mov edi,edi / push ebp / mov ebp,esp
	constexpr std::array<unsigned char, 5> kCounterBytes{ 0x8B, 0xFF, 0x55, 0x8B, 0xEC };

	struct ClockHooks {
		decltype(&QueryPerformanceCounter) originalCounter = nullptr;
		DWORD(WINAPI* originalTimeGetTime)() = nullptr;

		MenuSpeedPolicy::ScaledClock<ULONGLONG> counter;
		MenuSpeedPolicy::ScaledClock<DWORD> time;
		MenuSpeedPolicy::ScaledClock<DWORD> tick;

		uintptr_t gameBegin = 0;
		uintptr_t gameEnd = 0;

		std::unique_ptr<MemUtil::PreparedPatchSet> patches;
		bool installed = false;
		int factor = 1;
	};

	ClockHooks hooks;

	// Only the game's own calls are scaled. Drivers, audio, video and RSMods keep real time.
	bool IsGameCaller(const void* caller) {
		const uintptr_t address = reinterpret_cast<uintptr_t>(caller);
		return address >= hooks.gameBegin && address < hooks.gameEnd;
	}

	ULONGLONG RealCounter() {
		LARGE_INTEGER counter{};
		hooks.originalCounter(&counter);
		return static_cast<ULONGLONG>(counter.QuadPart);
	}

	BOOL WINAPI CounterHook(LARGE_INTEGER* counter) {
		const BOOL result = hooks.originalCounter(counter);
		if (result && IsGameCaller(_ReturnAddress()))
			counter->QuadPart = static_cast<LONGLONG>(hooks.counter.ReadAt(static_cast<ULONGLONG>(counter->QuadPart)));

		return result;
	}

	DWORD WINAPI TimeGetTimeHook() {
		const DWORD real = hooks.originalTimeGetTime();
		return IsGameCaller(_ReturnAddress()) ? hooks.time.ReadAt(real) : real;
	}

	DWORD WINAPI TickCountHook() {
		const DWORD real = static_cast<DWORD>(GetTickCount64());
		return IsGameCaller(_ReturnAddress()) ? hooks.tick.ReadAt(real) : real;
	}

	void FindGameImage() {
		const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandle(nullptr));
		const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
		const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);

		hooks.gameBegin = reinterpret_cast<uintptr_t>(base);
		hooks.gameEnd = hooks.gameBegin + headers->OptionalHeader.SizeOfImage;
	}

	// Exports that only jump elsewhere cannot be hooked in place, so this follows them to the real function.
	unsigned char* FindExport(const wchar_t* module, const char* name) {
		const HMODULE handle = GetModuleHandleW(module);
		if (!handle)
			return nullptr;

		auto* code = reinterpret_cast<unsigned char*>(GetProcAddress(handle, name));
		while (code && code[0] == 0xFF && code[1] == 0x25)
			code = **reinterpret_cast<unsigned char***>(code + 2);

		return code;
	}

	bool HasTickCountBytes(const unsigned char* code) {
		if (!code)
			return false;

		const bool startMatches = std::memcmp(code, kTickCountBytes.data(), kTickCountAddressAt) == 0;
		const bool endMatches = std::memcmp(code + kTickCountAddressEnd, kTickCountBytes.data() + kTickCountAddressEnd,
			kTickCountBytes.size() - kTickCountAddressEnd) == 0;

		return startMatches && endMatches;
	}

	bool HasCounterBytes(const unsigned char* code) {
		return code && std::memcmp(code, kCounterBytes.data(), kCounterBytes.size()) == 0;
	}

	// push imm8 / push imm8 / push imm32, with the values left open.
	bool HasTimeGetTimeBytes(const unsigned char* code) {
		return code && code[0] == 0x6A && code[2] == 0x6A && code[4] == 0x68;
	}

	// A request whose gateway runs the function's own first instructions.
	MemUtil::PreparedPatchRequest GatewayRequest(void* target, uintptr_t replacement) {
		MemUtil::PreparedPatchRequest request{};
		request.address = target;
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.replacementTarget = replacement;
		request.captureNativeEntry = true;
		request.minimumLength = kJumpLength;
		return request;
	}

	// GetTickCount calls through a pointer, which cannot be copied, so its hook answers from GetTickCount64.
	MemUtil::PreparedPatchRequest TickCountRequest(unsigned char* target) {
		MemUtil::PreparedPatchRequest request{};
		request.address = target;
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.replacementTarget = reinterpret_cast<uintptr_t>(&TickCountHook);
		request.expectedBytes = std::span<const unsigned char>(target, kJumpLength);
		return request;
	}

	void StartClocks() {
		hooks.counter.Start(RealCounter());
		hooks.time.Start(hooks.originalTimeGetTime());
		hooks.tick.Start(static_cast<DWORD>(GetTickCount64()));
	}
}

bool MenuSpeedClocks::Install() {
	if (hooks.patches)
		return hooks.installed;

	unsigned char* counter = FindExport(L"kernel32.dll", "QueryPerformanceCounter");
	unsigned char* timeGetTimeCode = FindExport(L"winmm.dll", "timeGetTime");
	if (!HasCounterBytes(counter) || !HasTimeGetTimeBytes(timeGetTimeCode)) {
		LOG_WARNING("(MENU SPEED) The game's timers have unexpected code; nothing was patched" << std::endl);
		return false;
	}

	unsigned char* tickCount = FindExport(L"kernel32.dll", "GetTickCount");
	const std::array<MemUtil::PreparedPatchRequest, 3> requests{
		GatewayRequest(counter, reinterpret_cast<uintptr_t>(&CounterHook)),
		GatewayRequest(timeGetTimeCode, reinterpret_cast<uintptr_t>(&TimeGetTimeHook)),
		TickCountRequest(tickCount)
	};

	// Where GetTickCount looks different, the other two clocks are still worth hooking.
	const bool hookTickCount = HasTickCountBytes(tickCount);
	if (!hookTickCount)
		LOG_WARNING("(MENU SPEED) GetTickCount has unexpected code and keeps normal speed" << std::endl);

	auto patches = std::make_unique<MemUtil::PreparedPatchSet>();
	patches->RequireThreadExclusion();
	if (!patches->Prepare(std::span(requests).first(hookTickCount ? 3 : 2))) {
		patches->Report("(MENU SPEED) Game clocks");
		return false;
	}

	// Everything a hook reads is ready before the first one goes live.
	FindGameImage();
	hooks.originalCounter = reinterpret_cast<decltype(hooks.originalCounter)>(patches->NativeEntry(0));
	hooks.originalTimeGetTime = reinterpret_cast<decltype(hooks.originalTimeGetTime)>(patches->NativeEntry(1));
	StartClocks();

	const MemUtil::PatchResult result = patches->Commit();
	patches->Report("(MENU SPEED) Game clocks");
	hooks.installed = result == MemUtil::PatchResult::Installed;

	// A set that could not be fully undone may still be reached, so it is kept.
	if (result != MemUtil::PatchResult::Original)
		hooks.patches = std::move(patches);

	return hooks.installed;
}

void MenuSpeedClocks::SetSpeed(int factor) {
	if (!hooks.installed || factor == hooks.factor)
		return;

	hooks.factor = factor;
	hooks.counter.SetSpeed(RealCounter(), factor);
	hooks.time.SetSpeed(hooks.originalTimeGetTime(), factor);
	hooks.tick.SetSpeed(static_cast<DWORD>(GetTickCount64()), factor);
}
