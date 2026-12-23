#include "stdafx.h"
#include "PluginHookStub.hpp"

namespace PluginHookStub {
	namespace {
		using Framework::HookBinding;
		using Framework::HookFrame;
		using Framework::HookPoint;

		// A crash in a plugin must not take down the game's thread.
		RSHookNext CallGuarded(HookBinding& binding, RSHookRegisters& registers) {
			__try {
				return binding.callback(binding.user, &registers);
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				binding.exceptionCode.store(GetExceptionCode());
				return RSHookFailed;
			}
		}
	}

	HookFrame* __cdecl Dispatch(HookFrame* frame) {
		HookPoint& point = *reinterpret_cast<HookPoint*>(frame->target);
		return Framework::RunHook(point, *frame, &CallGuarded);
	}

	// Builds a Framework::HookFrame, and leaves by the one Dispatch returns: its last field is the address `ret` goes to.
	// The x87 and SSE state is saved too, since a site may have values in it and any compiler may have built the plugin.
	__declspec(naked) void Entry() {
		__asm {
			pushfd
			pushad
			cld
			mov ebp, esp
			sub esp, 512
			and esp, 0FFFFFFF0h
			fxsave [esp]
			// Compiled code expects an empty x87 stack. The game's precision and rounding stay, as in any call.
			fninit
			fldcw word ptr [esp]
			push ebp
			call Dispatch
			add esp, 4
			fxrstor [esp]
			mov esp, eax
			popad
			popfd
			ret
		}
	}
}
