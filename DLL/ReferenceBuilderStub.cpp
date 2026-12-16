#include "stdafx.h"
#include "ReferenceBuilderHook.hpp"

// Apart from ReferenceBuilderHook.cpp so the memory protection suite can run the stub against its own OnBuilt.
namespace ReferenceBuilderHook::Detail {
	std::uintptr_t original = 0;

	// The builder takes its cent offset as its one stack argument and the detection object it stamps in ESI. The
	// stub replaces the argument with OnBuilt's answer and runs the original, so the game does its own maths.
	// pushfd and pushad sit below the return address, which puts the argument at [esp + 40]. The stub returns
	// through the original, so it pops nothing itself.
	__declspec(naked) void Stub() {
		__asm {
			pushfd
			pushad
			push dword ptr [esp + 40]
			push esi
			call OnBuilt
			add esp, 8
			mov dword ptr [esp + 40], eax
			popad
			popfd
			jmp dword ptr [original]
		}
	}
}
