#pragma once

#include "GameReads/EngineStringReads.hpp"
#include "MemUtil.hpp"

#include <string>

/// <summary>
/// The game's string layout. Strings of 15 chars or less live in the 16 byte inline buffer,
/// and endOfStorage then points at finish (the end of that buffer).
/// </summary>
struct EngineString {
	char* data;
	char inlineRest[12];
	char* finish;
	char* endOfStorage;
};
static_assert(sizeof(EngineString) == 0x18, "EngineString must match the game's layout");

namespace EngineStrings {
	/// <summary>
	/// Where the text of a live game string starts.
	/// </summary>
	inline char* Data(EngineString* str) {
		return str->endOfStorage == reinterpret_cast<char*>(&str->finish) ? reinterpret_cast<char*>(str) : str->data;
	}

	inline const char* Data(const EngineString* str) {
		return Data(const_cast<EngineString*>(str));
	}

	/// <summary>
	/// Copy a game string we don't own (it may be freed or garbage) without crashing. Returns fallback if it can't be read.
	/// </summary>
	inline std::string SafeRead(uintptr_t address, size_t maxLength = 256, const char* fallback = "?") {
		const auto text = EngineStringReads::Locate(MemUtil::LiveMemory(), address);
		if (!text || text->length > maxLength)
			return fallback;

		std::string copy(text->length, '\0');
		if (!copy.empty() && !MemUtil::TryReadBytes(text->start, copy.data(), copy.size()))
			return fallback;

		return copy;
	}
}
