#pragma once

#include <cstdint>

namespace GfxReadHook {
	using Callback = int(*)(void* file, void* buffer, int length, int readBytes);

	// Installs the shared GFX read trampoline once (byte-checked on both builds) and registers a callback.
	// Callbacks run on the game's file-read thread after each native read and must not throw, allocate, or lock.
	bool Register(const char* tag, Callback callback, bool requireOpenAndSeek = false);

	// Verified native file helpers exposed for callbacks after Register() succeeds.
	int OriginalRead(void* file, void* buffer, int length);
	int64_t Tell(void* file);
	int Length(void* file);
	int Seek(void* file, int offset, int origin);
}
