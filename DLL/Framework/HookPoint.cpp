#include "HookPoint.hpp"

#include <cstring>

namespace Framework {
	namespace {
		// Carry, parity, adjust, zero, sign and overflow. The others, such as the direction flag, aren't a callback's.
		constexpr std::uint32_t kArithmeticFlags = 0x8D5;

		constexpr std::uint32_t kReturnAddressSize = 4;

		RSHookRegisters ReadRegisters(const HookFrame& frame, const HookPoint& point) noexcept {
			RSHookRegisters registers{};
			registers.structSize = sizeof(registers);
			registers.eax = frame.eax;
			registers.ecx = frame.ecx;
			registers.edx = frame.edx;
			registers.ebx = frame.ebx;
			registers.ebp = frame.ebp;
			registers.esi = frame.esi;
			registers.edi = frame.edi;
			registers.eflags = frame.eflags;
			registers.esp = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&frame + 1));
			registers.original = reinterpret_cast<void*>(static_cast<std::uintptr_t>(point.original));
			return registers;
		}

		void WriteRegisters(const RSHookRegisters& registers, HookFrame& frame) noexcept {
			frame.eax = registers.eax;
			frame.ecx = registers.ecx;
			frame.edx = registers.edx;
			frame.ebx = registers.ebx;
			frame.ebp = registers.ebp;
			frame.esi = registers.esi;
			frame.edi = registers.edi;
			frame.eflags = (frame.eflags & ~kArithmeticFlags) | (registers.eflags & kArithmeticFlags);
		}

		bool Understood(RSHookNext next, std::uint32_t exit, const HookBinding& binding) noexcept {
			switch (next) {
			case RSHookRun:
			case RSHookSkip:
			case RSHookReturn:
				return true;
			case RSHookExit:
				return exit < binding.exits.size();
			default:
				return false;
			}
		}

		// The point no longer calls the binding, unless MainThread has already put another in its place.
		void Fail(HookPoint& point, HookBinding* binding) noexcept {
			binding->failed.store(true, std::memory_order_release);
			point.binding.compare_exchange_strong(binding, nullptr);
		}

		// Moves the frame up so that leaving by it also pops the return address and the arguments, as `ret N` does.
		HookFrame* ReturnToCaller(HookFrame& frame, std::uint32_t argumentBytes) noexcept {
			auto* const stack = reinterpret_cast<unsigned char*>(&frame + 1);
			std::memcpy(&frame.target, stack, kReturnAddressSize);

			auto* const moved = reinterpret_cast<unsigned char*>(&frame) + kReturnAddressSize + argumentBytes;
			std::memmove(moved, &frame, sizeof(frame));
			return reinterpret_cast<HookFrame*>(moved);
		}
	}

	HookFrame* RunHook(HookPoint& point, HookFrame& frame, CallHook call) noexcept {
		HookBinding* const binding = point.binding.load(std::memory_order_acquire);
		frame.target = point.original;
		if (!binding)
			return &frame;

		RSHookRegisters registers = ReadRegisters(frame, point);
		const RSHookNext next = call(*binding, registers);
		if (!Understood(next, registers.exit, *binding)) {
			Fail(point, binding);
			return &frame;
		}

		WriteRegisters(registers, frame);
		switch (next) {
		case RSHookSkip:
			frame.target = point.after;
			return &frame;
		case RSHookExit:
			frame.target = binding->exits[registers.exit];
			return &frame;
		case RSHookReturn:
			return ReturnToCaller(frame, binding->argumentBytes);
		default:
			return &frame;
		}
	}

	std::array<std::uint8_t, kHookThunkSize> HookThunk(std::uint32_t point, std::uint32_t stubPointer) {
		// push imm32; jmp dword ptr [disp32]
		std::array<std::uint8_t, kHookThunkSize> code{ 0x68, 0, 0, 0, 0, 0xFF, 0x25, 0, 0, 0, 0 };
		for (std::size_t i = 0; i < sizeof(point); ++i) {
			code[1 + i] = static_cast<std::uint8_t>(point >> (8 * i));
			code[7 + i] = static_cast<std::uint8_t>(stubPointer >> (8 * i));
		}
		return code;
	}
}
