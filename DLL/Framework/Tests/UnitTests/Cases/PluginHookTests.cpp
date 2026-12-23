// rsmods.hooks on real code: the production stub and writer, entered from small x86 functions laid out like the game's.
// Checks every register, the flags, the x87 and SSE state and the stack for each way a callback can answer, and ports
// four of the DLL's own hooks. HookPointTests and HookGroupsTests cover the logic without assembly.
//
// The writer uses the MemUtil that MemoryProtectionTests.cpp includes.
#if defined(_WIN32)
#if defined(_M_IX86)

#include "stdafx.h"
#include "PluginHookStub.cpp"
#include "PluginHookWriter.cpp"

#include "Framework/HookGroups.hpp"
#include "Framework/IMod.hpp"

#include <format>
#include <initializer_list>

using namespace Framework;

namespace {
	constexpr std::uint32_t kCodeSize = 0x1000;
	constexpr std::uint32_t kCanary = 0x13579BDF;
	constexpr std::uint32_t kZeroFlag = 0x40;
	constexpr std::uint32_t kDirectionFlag = 0x400;

	bool ReadCode(std::uintptr_t address, void* destination, std::size_t size) {
		memcpy(destination, reinterpret_cast<const void*>(address), size);
		return true;
	}

	class HookingMod final : public IMod {
	public:
		MOD_ID(HookingMod)
	};

	// A page of game code that hooks go into as they do in the game. Never freed, since its hooks stay reachable.
	class FakeGame {
	public:
		FakeGame()
			: code_(static_cast<unsigned char*>(VirtualAlloc(nullptr, kCodeSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) {
			memset(code_, 0xCC, kCodeSize);
			sites_.Provide({ Framework::GameVersion::Build::LearnAndPlayDec2024, Base(), kCodeSize }, &ReadCode);
			hooks_.Provide(&PluginHookWriter::Write);
		}

		std::uint32_t Base() const { return AddressOf(code_); }
		unsigned char* At(std::uint32_t offset) const { return code_ + offset; }

		// Adds code and returns its offset.
		std::uint32_t Add(std::initializer_list<unsigned char> bytes) {
			const std::uint32_t offset = used_;
			std::copy(bytes.begin(), bytes.end(), code_ + offset);
			used_ += (static_cast<std::uint32_t>(bytes.size()) + 15u) & ~15u;
			FlushInstructionCache(GetCurrentProcess(), code_, kCodeSize);
			return offset;
		}

		std::optional<std::string> Hook(std::string_view name, const HookSite& site) {
			return hooks_.Place(mod_, name, { &site, 1 });
		}

		bool Unhook(std::string_view name) { return hooks_.Remove(mod_, name); }
		std::optional<std::string> TakeFailure() { return hooks_.TakeFailure(mod_); }

	private:
		unsigned char* code_;
		// Not 0, which stands for "not on this build".
		std::uint32_t used_ = 0x10;
		HookingMod mod_;
		GameSites sites_;
		HookGroups hooks_{ sites_ };
	};

	FakeGame& Game() {
		static FakeGame& game = *new FakeGame;
		return game;
	}

	// --- Calling code with every register known ---

	// General registers in pushad's order, then the flags.
	enum Register { Edi, Esi, Ebp, Esp, Ebx, Edx, Ecx, Eax, Flags, RegisterCount };

	struct Machine {
		std::array<std::uint32_t, RegisterCount> registers{};
		std::array<unsigned char, 512> fx{};
	};

	alignas(16) unsigned char g_fxIn[512];
	alignas(16) unsigned char g_fxOut[512];
	std::uint32_t g_in[RegisterCount];
	std::uint32_t g_out[RegisterCount];
	std::uint32_t g_arguments[5];
	std::uint32_t g_target = 0;
	std::uint32_t g_misalignment = 0;
	std::uint32_t g_savedStack = 0;
	std::uint32_t g_stackBefore = 0;
	std::uint32_t g_stackAfter = 0;
	std::uint32_t g_canaryAfter = 0;

	// Calls g_target with five arguments below a canary and with the machine in g_in and g_fxIn, then records it.
	__declspec(naked) void CallTarget() {
		__asm {
			pushad
			pushfd
			mov g_savedStack, esp
			sub esp, g_misalignment
			push kCanary
			push dword ptr g_arguments[16]
			push dword ptr g_arguments[12]
			push dword ptr g_arguments[8]
			push dword ptr g_arguments[4]
			push dword ptr g_arguments[0]
			mov g_stackBefore, esp

			fxrstor g_fxIn
			push dword ptr g_in[32]
			popfd
			mov edi, dword ptr g_in[0]
			mov esi, dword ptr g_in[4]
			mov ebp, dword ptr g_in[8]
			mov ebx, dword ptr g_in[16]
			mov edx, dword ptr g_in[20]
			mov ecx, dword ptr g_in[24]
			mov eax, dword ptr g_in[28]
			call dword ptr g_target

			mov dword ptr g_out[0], edi
			mov dword ptr g_out[4], esi
			mov dword ptr g_out[8], ebp
			mov dword ptr g_out[16], ebx
			mov dword ptr g_out[20], edx
			mov dword ptr g_out[24], ecx
			mov dword ptr g_out[28], eax
			mov g_stackAfter, esp
			pushfd
			pop dword ptr g_out[32]
			fxsave g_fxOut

			mov eax, g_stackBefore
			mov eax, dword ptr [eax + 20]
			mov g_canaryAfter, eax
			fninit
			mov esp, g_savedStack
			popfd
			popad
			ret
		}
	}

	// Eight x87 values, eight SSE values, and rounding and precision modes that aren't the defaults.
	Machine BusyMachine() {
		Machine machine;
		machine.registers = { 0xD1D1D1D1, 0x51515151, 0xB9B9B9B9, 0, 0xB1B1B1B1, 0xD2D2D2D2, 0xC1C1C1C1, 0xA1A1A1A1,
			0x202 | kZeroFlag | kDirectionFlag };

		alignas(16) unsigned char current[512];
		_fxsave(current);
		memcpy(machine.fx.data(), current, sizeof(current));
		constexpr std::uint16_t kRoundUpDouble = 0x0A7F;
		constexpr std::uint32_t kFlushToZero = 0x9F80;
		memcpy(&machine.fx[0], &kRoundUpDouble, sizeof(kRoundUpDouble));
		memset(&machine.fx[2], 0, 2);
		machine.fx[4] = 0xFF;
		memcpy(&machine.fx[24], &kFlushToZero, sizeof(kFlushToZero));

		for (int i = 0; i < 8; ++i) {
			// 1.0 with a few low bits of its own, which only a whole save keeps.
			unsigned char value[10] = { static_cast<unsigned char>(i * 8), 0, 0, 0, 0, 0, 0, 0x80, 0xFF, 0x3F };
			memcpy(&machine.fx[32 + i * 16], value, sizeof(value));
			memset(&machine.fx[160 + i * 16], 0x10 + i, 16);
		}
		return machine;
	}

	// Control and status words, tags, MXCSR and both register files, without the last instruction's address.
	bool SameFloatingPoint(const unsigned char* a, const unsigned char* b) {
		const bool sameControl = memcmp(a, b, 5) == 0 && memcmp(a + 24, b + 24, 4) == 0;
		for (int i = 0; i < 8; ++i) {
			if (memcmp(a + 32 + i * 16, b + 32 + i * 16, 10) != 0)
				return false;
		}
		return sameControl && memcmp(a + 160, b + 160, 128) == 0;
	}

	struct Outcome {
		std::array<std::uint32_t, RegisterCount> registers{};
		std::uint32_t popped = 0;
		bool canaryKept = false;
		bool floatingPointKept = false;
	};

	Outcome Call(std::uint32_t offset, std::uint32_t misalignment) {
		const Machine machine = BusyMachine();
		std::copy(machine.registers.begin(), machine.registers.end(), g_in);
		memcpy(g_fxIn, machine.fx.data(), sizeof(g_fxIn));
		for (std::uint32_t i = 0; i < 5; ++i)
			g_arguments[i] = 0xA0 + i;
		g_target = Game().Base() + offset;
		g_misalignment = misalignment;
		CallTarget();

		Outcome outcome;
		std::copy(std::begin(g_out), std::end(g_out), outcome.registers.begin());
		outcome.popped = g_stackAfter - g_stackBefore;
		outcome.canaryKept = g_canaryAfter == kCanary;
		outcome.floatingPointKept = SameFloatingPoint(g_fxIn, g_fxOut);
		return outcome;
	}

	// --- A callback that notes what it was given and leaves the FPU in a mess ---

	struct Seen {
		RSHookRegisters registers{};
		std::uint32_t returnAddress = 0;
		std::uint32_t firstArgument = 0;
		std::uint32_t flagsInside = 0;
		std::uint16_t fpuStatus = 0;
		int calls = 0;
	} g_seen;

	RSHookNext g_answer = RSHookRun;

	void UseFloatingPoint() {
		__asm {
			fldpi
			fld1
			pxor xmm0, xmm0
			pxor xmm1, xmm1
			pxor xmm2, xmm2
			pxor xmm3, xmm3
			pxor xmm4, xmm4
			pxor xmm5, xmm5
			pxor xmm6, xmm6
			pxor xmm7, xmm7
		}
		_mm_setcsr(0x1F80);
	}

	RSHookNext RSCALL Note(void* user, RSHookRegisters* registers) {
		std::uint32_t flags = 0;
		std::uint16_t status = 0;
		__asm {
			pushfd
			pop flags
			fnstsw status
		}

		auto& seen = *static_cast<Seen*>(user);
		const auto* stack = reinterpret_cast<const std::uint32_t*>(registers->esp);
		seen.registers = *registers;
		seen.returnAddress = stack[0];
		seen.firstArgument = stack[1];
		seen.flagsInside = flags;
		seen.fpuStatus = status;
		++seen.calls;

		UseFloatingPoint();
		return g_answer;
	}

	std::string Bytes(std::uint32_t offset, std::size_t size) {
		std::string text;
		for (std::size_t i = 0; i < size; ++i)
			text += std::format("{:02X} ", *Game().At(offset + static_cast<std::uint32_t>(i)));
		return text;
	}

	std::uint32_t Get(const Outcome& outcome, Register which) {
		return outcome.registers[which];
	}

	bool SameExcept(const Outcome& outcome, std::initializer_list<Register> changed) {
		const Machine machine = BusyMachine();
		for (int i = 0; i < RegisterCount; ++i) {
			const auto which = static_cast<Register>(i);
			const bool mayDiffer = which == Esp || std::ranges::find(changed, which) != changed.end();
			if (!mayDiffer && outcome.registers[i] != machine.registers[i])
				return false;
		}
		return true;
	}
}

// Each way out, from functions that take 0, 1 and 5 arguments, at every alignment the game's stack can have.
TEST(PluginHookIsolated, EveryWayOutKeepsTheMachine) {
	constexpr std::array<unsigned char, 3> kArgumentBytes{ 0, 4, 20 };
	for (const unsigned char arguments : kArgumentBytes) {
		// mov eax, 11111111h (the site) / mov ecx, 22222222h / ret N, and an exit that sets edx instead.
		const std::uint32_t function = Game().Add({ 0xB8, 0x11, 0x11, 0x11, 0x11, 0xB9, 0x22, 0x22, 0x22, 0x22, 0xC2, arguments, 0 });
		const std::uint32_t exit = Game().Add({ 0xBA, 0x33, 0x33, 0x33, 0x33, 0xC2, arguments, 0 });
		const std::string name = std::format("ways out {}", arguments);
		ASSERT_EQ(Game().Hook(name, { function, "B8 11 11 11 11", &Note, &g_seen, arguments, { &exit, 1 } }), std::nullopt);

		for (const std::uint32_t misalignment : { 0u, 4u, 8u, 12u }) {
			const auto run = [&](RSHookNext answer) {
				g_seen = {};
				g_answer = answer;
				const Outcome outcome = Call(function, misalignment);
				const std::string where = std::format("answer {}, {} argument bytes, {} off", static_cast<int>(answer), arguments, misalignment);
				EXPECT_EQ(g_seen.calls, 1) << where;
				EXPECT_EQ(outcome.popped, arguments) << where;
				EXPECT_TRUE(outcome.canaryKept && outcome.floatingPointKept) << where;
				return outcome;
			};

			const Outcome ran = run(RSHookRun);
			EXPECT_TRUE(SameExcept(ran, { Eax, Ecx }) && Get(ran, Eax) == 0x11111111 && Get(ran, Ecx) == 0x22222222);
			const Outcome skipped = run(RSHookSkip);
			EXPECT_TRUE(SameExcept(skipped, { Ecx }) && Get(skipped, Ecx) == 0x22222222) << "without the replaced instruction";
			const Outcome returned = run(RSHookReturn);
			EXPECT_TRUE(SameExcept(returned, {})) << "without any of the function";
			const Outcome left = run(RSHookExit);
			EXPECT_TRUE(SameExcept(left, { Edx }) && Get(left, Edx) == 0x33333333);
		}
	}
}

TEST(PluginHookIsolated, TheCallbackSeesTheGamesMachine) {
	// Five one-byte NOPs, then ret.
	const std::uint32_t function = Game().Add({ 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 });
	ASSERT_EQ(Game().Hook("sees", { function, "90 90 90 90 90", &Note, &g_seen, 0, {} }), std::nullopt);
	g_seen = {};
	g_answer = RSHookRun;
	const Outcome outcome = Call(function, 0);

	const auto in = BusyMachine().registers;
	const RSHookRegisters& seen = g_seen.registers;
	EXPECT_EQ(seen.structSize, sizeof(RSHookRegisters));
	EXPECT_TRUE(seen.eax == in[Eax] && seen.ecx == in[Ecx] && seen.edx == in[Edx] && seen.ebx == in[Ebx]);
	EXPECT_TRUE(seen.ebp == in[Ebp] && seen.esi == in[Esi] && seen.edi == in[Edi]);
	EXPECT_EQ(seen.eflags & 0xED5u, in[Flags] & 0xED5u);
	EXPECT_EQ(seen.esp, g_stackBefore - 4) << "the stack pointer at the site";
	EXPECT_EQ(g_seen.firstArgument, 0xA0u) << "the return address and the arguments are right above it";

	EXPECT_EQ(g_seen.flagsInside & kDirectionFlag, 0u) << "compiled code needs the direction flag clear";
	EXPECT_EQ(g_seen.fpuStatus & 0x3800, 0) << "and an empty x87 stack";
	EXPECT_TRUE(SameExcept(outcome, {}) && outcome.floatingPointKept) << "and the game gets everything back";
}

TEST(PluginHookIsolated, ChangedRegistersReachTheGame) {
	const std::uint32_t function = Game().Add({ 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 });
	const RSHookCallback change = [](void*, RSHookRegisters* registers) {
		registers->eax = 1;
		registers->ecx = 2;
		registers->edx = 3;
		registers->ebx = 4;
		registers->ebp = 5;
		registers->esi = 6;
		registers->edi = 7;
		registers->eflags = 1;
		registers->esp = 0;
		return RSHookRun;
	};
	ASSERT_EQ(Game().Hook("changes", { function, "90 90 90 90 90", change, nullptr, 0, {} }), std::nullopt);
	const Outcome outcome = Call(function, 4);

	EXPECT_TRUE(Get(outcome, Eax) == 1 && Get(outcome, Ecx) == 2 && Get(outcome, Edx) == 3 && Get(outcome, Ebx) == 4);
	EXPECT_TRUE(Get(outcome, Ebp) == 5 && Get(outcome, Esi) == 6 && Get(outcome, Edi) == 7);
	EXPECT_TRUE((Get(outcome, Flags) & 1) != 0 && (Get(outcome, Flags) & kZeroFlag) == 0);
	EXPECT_NE(Get(outcome, Flags) & kDirectionFlag, 0u) << "only the arithmetic flags are the callback's";
	EXPECT_TRUE(outcome.popped == 0 && outcome.canaryKept);
}

namespace {
	using Stdcall1 = std::uint32_t(__stdcall*)(std::uint32_t);

	template <typename Function>
	Function FunctionAt(std::uint32_t offset) {
		return reinterpret_cast<Function>(Game().At(offset));
	}

	// Returns its argument plus one: push ebp / mov ebp, esp / sub esp, 8 / mov eax, [ebp + 8] / inc eax / leave / ret 4.
	std::uint32_t AddIncrement() {
		return Game().Add({ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x8B, 0x45, 0x08, 0x40, 0xC9, 0xC2, 0x04, 0x00 });
	}

	constexpr std::string_view kPrologue = "55 8B EC 83 EC 08";

	std::uint32_t FirstArgument(const RSHookRegisters& registers) {
		return reinterpret_cast<const std::uint32_t*>(registers.esp)[1];
	}
}

TEST(PluginHookIsolated, OriginalRunsTheFunctionWithoutTheHook) {
	const std::uint32_t function = AddIncrement();
	const RSHookCallback doubled = [](void*, RSHookRegisters* registers) {
		const std::uint32_t result = reinterpret_cast<Stdcall1>(registers->original)(FirstArgument(*registers));
		registers->eax = result * 2;
		return RSHookReturn;
	};
	ASSERT_EQ(Game().Hook("original", { function, kPrologue, doubled, nullptr, 4, {} }), std::nullopt);
	EXPECT_EQ(FunctionAt<Stdcall1>(function)(20), 42u);
}

TEST(PluginHookIsolated, ACallbackMayReachItsOwnHook) {
	const std::uint32_t function = AddIncrement();
	const RSHookCallback sum = [](void* user, RSHookRegisters* registers) {
		const std::uint32_t argument = FirstArgument(*registers);
		if (argument == 0)
			return RSHookRun;

		registers->eax = argument + static_cast<Stdcall1>(user)(argument - 1);
		return RSHookReturn;
	};
	ASSERT_EQ(Game().Hook("again", { function, kPrologue, sum, Game().At(function), 4, {} }), std::nullopt);
	EXPECT_EQ(FunctionAt<Stdcall1>(function)(10), 56u) << "10 + 9 + ... + 1, and 1 from the function itself";
}

TEST(PluginHookIsolated, ACrashLeavesTheGameRunning) {
	const std::uint32_t function = Game().Add({ 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 });
	const RSHookCallback crash = [](void* user, RSHookRegisters* registers) {
		++*static_cast<int*>(user);
		registers->eax = 0;
		*reinterpret_cast<volatile int*>(registers->eax) = 1;
		return RSHookSkip;
	};
	int calls = 0;
	ASSERT_EQ(Game().Hook("crash", { function, "90 90 90 90 90", crash, &calls, 0, {} }), std::nullopt);

	for (int i = 0; i < 2; ++i) {
		const Outcome outcome = Call(function, 8);
		EXPECT_TRUE(SameExcept(outcome, {}) && outcome.floatingPointKept && outcome.canaryKept && outcome.popped == 0) << i;
	}
	EXPECT_EQ(calls, 1) << "it doesn't run again";
	EXPECT_EQ(Game().TakeFailure(), std::format("hook crash at 0x{:X} crashed (0xC0000005)", function));
	EXPECT_EQ(Game().TakeFailure(), std::nullopt);
}

TEST(PluginHookIsolated, ACallbackMayFinishAfterItsRemoval) {
	struct Gate {
		std::atomic<bool> entered{ false };
		std::atomic<bool> open{ false };
	};
	static Gate gate;
	const RSHookCallback wait = [](void*, RSHookRegisters* registers) {
		gate.entered = true;
		while (!gate.open)
			Sleep(1);
		registers->eax = 7;
		return RSHookReturn;
	};
	const std::uint32_t function = AddIncrement();
	ASSERT_EQ(Game().Hook("waits", { function, kPrologue, wait, nullptr, 4, {} }), std::nullopt);

	std::uint32_t inside = 0;
	std::thread game([&] { inside = FunctionAt<Stdcall1>(function)(1); });
	while (!gate.entered)
		Sleep(1);
	EXPECT_TRUE(Game().Unhook("waits"));
	EXPECT_EQ(FunctionAt<Stdcall1>(function)(1), 2u) << "no callback starts after it";
	gate.open = true;
	game.join();
	EXPECT_EQ(inside, 7u) << "the one that was running still answers";
}

// Four of the game's threads run the function while its mod is switched off and on.
TEST(PluginHookIsolated, HooksComeAndGoUnderRunningThreads) {
	const std::uint32_t function = AddIncrement();
	const RSHookCallback thousand = [](void*, RSHookRegisters* registers) {
		registers->eax = FirstArgument(*registers) + 1000;
		return RSHookReturn;
	};
	const HookSite site{ function, kPrologue, thousand, nullptr, 4, {} };
	ASSERT_EQ(Game().Hook("busy", site), std::nullopt);

	std::atomic<bool> stop{ false };
	std::atomic<int> wrong{ 0 };
	std::vector<std::thread> threads;
	for (int i = 0; i < 4; ++i) {
		threads.emplace_back([&] {
			for (std::uint32_t argument = 0; !stop; ++argument) {
				const std::uint32_t result = FunctionAt<Stdcall1>(function)(argument);
				if (result != argument + 1 && result != argument + 1000)
					++wrong;
			}
		});
	}

	bool switched = true;
	for (int i = 0; i < 500; ++i) {
		switched = Game().Unhook("busy") && switched;
		switched = !Game().Hook("busy", site) && switched;
		if (i % 50 == 0)
			Sleep(1);
	}
	stop = true;
	for (std::thread& thread : threads)
		thread.join();

	EXPECT_TRUE(switched);
	EXPECT_EQ(wrong, 0);
}

// --- The DLL's own hooks, as a plugin would write them ---

// BugPrevention.cpp's controllerAxisBoundsHook: updates for an axis the game has no room for never reach it.
TEST(PluginHookIsolated, PortedControllerAxisGuard) {
	const std::uint32_t function = AddIncrement();
	const RSHookCallback guard = [](void*, RSHookRegisters* registers) {
		const auto* record = reinterpret_cast<const std::uint32_t*>(FirstArgument(*registers));
		const bool isAxis = record[2] == 0xFFFFFFFF;
		return isAxis && record[1] >= 4 ? RSHookReturn : RSHookRun;
	};
	ASSERT_EQ(Game().Hook("axis guard", { function, kPrologue, guard, nullptr, 4, {} }), std::nullopt);

	const auto reachesTheGame = [&](std::uint32_t index, std::uint32_t button) {
		const std::uint32_t record[3] = { 0, index, button };
		const std::uint32_t address = AddressOf(record);
		return FunctionAt<Stdcall1>(function)(address) == address + 1;
	};
	EXPECT_TRUE(reachesTheGame(3, 0xFFFFFFFF));
	EXPECT_FALSE(reachesTheGame(4, 0xFFFFFFFF));
	EXPECT_FALSE(reachesTheGame(0xFFFFFFFF, 0xFFFFFFFF)) << "a negative index";
	EXPECT_TRUE(reachesTheGame(9, 0)) << "a button";
}

// AudioDevices.cpp's hook_changeSampleRate, in the game's own instructions around it.
TEST(PluginHookIsolated, PortedSampleRate) {
	static std::uint32_t isShared = 1;
	const std::uint32_t global = AddressOf(&isShared);
	const auto byte = [&](int index) { return static_cast<unsigned char>(global >> (index * 8)); };
	// mov eax, [global] / dec eax / mov eax, 48000 (the site) / jnz +5 / mov eax, 24000 / ret
	const std::uint32_t function = Game().Add({ 0xA1, byte(0), byte(1), byte(2), byte(3), 0x48,
		0xB8, 0x80, 0xBB, 0x00, 0x00, 0x75, 0x05, 0xB8, 0xC0, 0x5D, 0x00, 0x00, 0xC3 });
	const auto requiredRate = FunctionAt<std::uint32_t(__cdecl*)()>(function);
	ASSERT_EQ(requiredRate(), 24000u) << "the zero flag from before the site decides";

	const RSHookCallback report = [](void*, RSHookRegisters* registers) {
		registers->eax = 96000;
		registers->eflags &= ~kZeroFlag;
		return RSHookSkip;
	};
	ASSERT_EQ(Game().Hook("rate", { function + 6, "B8 80 BB 00 00", report, nullptr, 0, {} }), std::nullopt);
	EXPECT_EQ(requiredRate(), 96000u);
	EXPECT_TRUE(Game().Unhook("rate"));
	EXPECT_EQ(requiredRate(), 24000u);
}

// AnchorPassSpeedup.cpp's noteScanHook: answers from the caller's frame and goes on after the loop.
TEST(PluginHookIsolated, PortedNoteScan) {
	// push ebp / mov ebp, esp / sub esp, 100h / mov eax, [ebp - 0F8h] (the site) / mov eax, 1 / leave / ret
	const std::uint32_t function = Game().Add({ 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00,
		0x8B, 0x85, 0x08, 0xFF, 0xFF, 0xFF, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC9, 0xC3 });
	// After the loop: movzx eax, byte ptr [ebp - 0E2h] / leave / ret
	const std::uint32_t afterLoop = Game().Add({ 0x0F, 0xB6, 0x85, 0x1E, 0xFF, 0xFF, 0xFF, 0xC9, 0xC3 });
	const auto scan = FunctionAt<std::uint32_t(__cdecl*)()>(function);

	const RSHookCallback answer = [](void*, RSHookRegisters* registers) {
		constexpr std::uint32_t kHasNotes = 0xE2;
		*reinterpret_cast<unsigned char*>(registers->ebp - kHasNotes) = 9;
		registers->exit = 0;
		return RSHookExit;
	};
	ASSERT_EQ(Game().Hook("scan", { function + 9, "8B 85 08 FF FF FF", answer, nullptr, 0, { &afterLoop, 1 } }), std::nullopt);
	EXPECT_EQ(scan(), 9u);
	EXPECT_TRUE(Game().Unhook("scan"));
	EXPECT_EQ(scan(), 1u);
}

// BothPlayersDisconnectedMod.cpp's CheckPlayerTwoMode sits on a compare and a short jump, which can't run elsewhere.
TEST(PluginHookIsolated, AShortJumpIsRefused) {
	const std::uint32_t function = Game().Add({ 0x38, 0x5D, 0xFF, 0x74, 0x41, 0xC3 });
	const std::string before = Bytes(function, 6);
	const auto refusal = Game().Hook("two players", { function, "38 5D FF 74 41", &Note, &g_seen, 0, {} });
	EXPECT_TRUE(refusal && refusal->find("can't take a jump") != std::string::npos);
	EXPECT_EQ(Bytes(function, 6), before);
}

TEST(PluginHookIsolated, ThunksCannotBeWritten) {
	const std::uint32_t function = Game().Add({ 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 });
	ASSERT_EQ(Game().Hook("thunk", { function, "90 90 90 90 90", &Note, &g_seen, 0, {} }), std::nullopt);
	ASSERT_EQ(*Game().At(function), 0xE9);

	std::int32_t distance = 0;
	memcpy(&distance, Game().At(function + 1), sizeof(distance));
	const unsigned char* thunk = Game().At(function + 5) + distance;
	EXPECT_TRUE(thunk[0] == 0x68 && thunk[5] == 0xFF && thunk[6] == 0x25);

	MEMORY_BASIC_INFORMATION info{};
	ASSERT_NE(VirtualQuery(thunk, &info, sizeof(info)), 0u);
	EXPECT_TRUE((info.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) == 0) << std::hex << info.Protect;
}

// Only recorded, for a reader to judge how often a hook can run. No limit, since it depends on the machine.
TEST(PluginHookIsolated, CostOfACall) {
	const std::uint32_t function = AddIncrement();
	const auto increment = FunctionAt<Stdcall1>(function);
	const auto nanoseconds = [&] {
		constexpr int kCalls = 200000;
		const auto start = std::chrono::steady_clock::now();
		for (std::uint32_t i = 0; i < kCalls; ++i)
			increment(i);
		const std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - start;
		return elapsed.count() / kCalls;
	};

	const double plain = nanoseconds();
	const RSHookCallback nothing = [](void*, RSHookRegisters*) { return RSHookRun; };
	ASSERT_EQ(Game().Hook("cost", { function, kPrologue, nothing, nullptr, 4, {} }), std::nullopt);
	const double hooked = nanoseconds();
	ASSERT_TRUE(Game().Unhook("cost"));
	const double free = nanoseconds();
	std::cout << std::format("a call takes {:.0f} ns, {:.0f} ns hooked and {:.0f} ns with the hook's mod off\n", plain, hooked, free);
}

#endif
#endif
