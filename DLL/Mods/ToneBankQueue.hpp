#pragma once

#include <cstdint>

namespace ToneBankQueue {
	inline std::uintptr_t appendRequest = 0;

	// Called inside the critical section that queues a bank request, shared with the load callback.
	// The bank loader keeps the bank entry in ESI, saved below the locals and EBX in this
	// frame. The native vector append takes its vector in EAX and pops one argument.
	__declspec(naked) inline void AppendIfPending() {
		__asm {
			mov edx, [ebp - 30h]
			cmp dword ptr [edx + 4], 2
			je alreadyLoaded
			mov dword ptr [edx + 4], 1
			jmp dword ptr [appendRequest]
		alreadyLoaded:
			ret 4
		}
	}
}
