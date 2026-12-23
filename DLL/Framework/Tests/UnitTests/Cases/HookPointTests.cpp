// What happens at a hook between the stub's save and restore, on a stack of its own: which address the game goes on at,
// which registers a callback can change, and what is popped to leave a function. The stub itself only runs on Windows,
// in PluginHookTests.

#include "Framework/HookPoint.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

using namespace Framework;

namespace {
	constexpr std::uint32_t kOriginal = 0x7000;
	constexpr std::uint32_t kAfter = 0x401006;
	constexpr std::uint32_t kReturnAddress = 0x00555555;
	constexpr std::uint32_t kZeroFlag = 0x40;
	constexpr std::uint32_t kDirectionFlag = 0x400;

	std::function<RSHookNext(RSHookRegisters&)> g_callback;

	RSHookNext CallCallback(HookBinding&, RSHookRegisters& registers) {
		return g_callback(registers);
	}

	// A game thread's stack at a hook on a function's first instruction, with the frame the stub pushed below it.
	class HookPointTest : public testing::Test {
	protected:
		static constexpr std::size_t kSite = 40;

		void SetUp() override {
			for (std::size_t i = 0; i < stack.size(); ++i)
				stack[i] = 0xC0DE0000u + static_cast<std::uint32_t>(i);
			stack[kSite] = kReturnAddress;

			frame() = { 7, 6, 5, 0, 4, 3, 2, 1, kZeroFlag | kDirectionFlag, 0 };
			point.original = kOriginal;
			point.after = kAfter;
			point.binding = &binding;
			binding.exits = { 0x402000, 0x403000 };
			g_callback = [](RSHookRegisters&) { return RSHookRun; };
		}

		HookFrame& frame() {
			return *reinterpret_cast<HookFrame*>(&stack[kSite] - sizeof(HookFrame) / sizeof(std::uint32_t));
		}

		// Where the stack pointer is once the stub has left by `left`: popad, popfd and ret take the whole frame.
		std::size_t StackAfter(const HookFrame* left) const {
			return static_cast<std::size_t>(reinterpret_cast<const std::uint32_t*>(left + 1) - stack.data());
		}

		HookFrame* Run() { return RunHook(point, frame(), &CallCallback); }

		std::array<std::uint32_t, 128> stack{};
		HookBinding binding;
		HookPoint point;
	};
}

TEST_F(HookPointTest, TheCallbackSeesTheRegistersAtTheSite) {
	RSHookRegisters seen{};
	g_callback = [&](RSHookRegisters& registers) {
		seen = registers;
		return RSHookRun;
	};
	Run();

	EXPECT_EQ(seen.structSize, sizeof(RSHookRegisters));
	EXPECT_TRUE(seen.eax == 1 && seen.ecx == 2 && seen.edx == 3 && seen.ebx == 4);
	EXPECT_TRUE(seen.ebp == 5 && seen.esi == 6 && seen.edi == 7);
	EXPECT_EQ(seen.eflags, kZeroFlag | kDirectionFlag);
	EXPECT_EQ(seen.esp, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&stack[kSite])));
	EXPECT_EQ(seen.original, reinterpret_cast<void*>(std::uintptr_t{ kOriginal }));
}

TEST_F(HookPointTest, ItsChangesReachTheGame) {
	g_callback = [](RSHookRegisters& registers) {
		registers = { sizeof(registers), 11, 12, 13, 14, 15, 16, 17, 0x1, 0x1234, 0, nullptr };
		return RSHookRun;
	};
	HookFrame* const left = Run();

	EXPECT_TRUE(left->eax == 11 && left->ecx == 12 && left->edx == 13 && left->ebx == 14);
	EXPECT_TRUE(left->ebp == 15 && left->esi == 16 && left->edi == 17);
	EXPECT_EQ(left->eflags, 0x1u | kDirectionFlag) << "of the flags, only the arithmetic ones";
	EXPECT_EQ(StackAfter(left), kSite) << "the stack pointer isn't the callback's to move";
}

TEST_F(HookPointTest, GoesOnWhereTheCallbackSays) {
	HookFrame* left = Run();
	EXPECT_TRUE(left->target == kOriginal && StackAfter(left) == kSite) << "the replaced instructions";

	g_callback = [](RSHookRegisters&) { return RSHookSkip; };
	left = Run();
	EXPECT_TRUE(left->target == kAfter && StackAfter(left) == kSite) << "past them";

	g_callback = [](RSHookRegisters& registers) {
		registers.exit = 1;
		return RSHookExit;
	};
	left = Run();
	EXPECT_TRUE(left->target == 0x403000 && StackAfter(left) == kSite) << "one of the site's exits";
}

// As the function's own `ret N` would: the return address and N bytes are gone, and nothing above them is touched.
TEST_F(HookPointTest, ReturningPopsTheArguments) {
	for (std::uint32_t arguments = 0; arguments <= 24; ++arguments) {
		SetUp();
		binding.argumentBytes = arguments * 4;
		g_callback = [](RSHookRegisters& registers) {
			registers.eax = 0x99;
			return RSHookReturn;
		};
		const auto before = stack;
		HookFrame* const left = Run();

		const std::size_t after = kSite + 1 + arguments;
		EXPECT_EQ(left->target, kReturnAddress) << arguments;
		EXPECT_EQ(StackAfter(left), after) << arguments;
		EXPECT_TRUE(left->eax == 0x99 && left->ebx == 4 && left->esi == 6 && left->edi == 7) << arguments;
		EXPECT_TRUE(std::equal(stack.begin() + static_cast<std::ptrdiff_t>(after), stack.end(),
			before.begin() + static_cast<std::ptrdiff_t>(after))) << arguments;
	}
}

TEST_F(HookPointTest, WithoutACallbackTheGameRunsAsItWas) {
	point.binding = nullptr;
	g_callback = [](RSHookRegisters&) { return RSHookSkip; };
	const HookFrame before = frame();
	HookFrame* const left = Run();

	EXPECT_EQ(left->target, kOriginal);
	EXPECT_TRUE(left->eax == before.eax && left->eflags == before.eflags);
}

TEST_F(HookPointTest, AFailedCallbackIsTakenOut) {
	const std::vector<std::function<RSHookNext(RSHookRegisters&)>> failing = {
		[](RSHookRegisters&) { return RSHookFailed; },
		[](RSHookRegisters&) { return static_cast<RSHookNext>(9); },
		[](RSHookRegisters& registers) {
			registers.exit = 2;
			return RSHookExit;
		},
	};

	for (std::size_t i = 0; i < failing.size(); ++i) {
		SetUp();
		g_callback = [&](RSHookRegisters& registers) {
			registers.eax = 0x99;
			return failing[i](registers);
		};
		HookFrame* const left = Run();

		EXPECT_EQ(left->target, kOriginal) << i;
		EXPECT_EQ(left->eax, 1u) << "its registers don't reach the game " << i;
		EXPECT_EQ(point.binding.load(), nullptr) << i;
		EXPECT_TRUE(binding.failed.exchange(false)) << i;
	}
}

// MainThread may give the point to another mod while a callback is still running.
TEST_F(HookPointTest, AFailureLeavesALaterCallbackAlone) {
	HookBinding later;
	g_callback = [&](RSHookRegisters&) {
		point.binding = &later;
		return RSHookFailed;
	};
	Run();

	EXPECT_EQ(point.binding.load(), &later);
	EXPECT_TRUE(binding.failed && !later.failed);
}

TEST(HookThunk, PushesThePointAndJumpsThroughTheStubPointer) {
	const std::array<std::uint8_t, kHookThunkSize> expected{ 0x68, 0x78, 0x56, 0x34, 0x12, 0xFF, 0x25, 0xF0, 0xDE, 0xBC, 0x9A };
	EXPECT_EQ(HookThunk(0x12345678, 0x9ABCDEF0), expected);
}
