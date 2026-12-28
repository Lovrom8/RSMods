#pragma once

#include "../Framework/GameMemory.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

// Reads the game's string objects. Hooks do that on the game's threads, so nothing here allocates.
namespace EngineStringReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// A game string as it lies in memory. Short text is stored in the string itself, starting at data; storage then
	// points at the string's own finish field.
	struct Header {
		GameAddress data;
		std::array<GameAddress, 3> inlineRest;
		GameAddress finish;
		GameAddress storage;
	};
	static_assert(sizeof(Header) == 0x18);

	// Where a string's text is, without its null terminator.
	struct Location {
		GameAddress start = 0;
		GameAddress length = 0;
	};

	// nullopt when the string can't be read or its pointers contradict each other. The text itself isn't read.
	inline std::optional<Location> Locate(const GameMemory& memory, GameAddress address) {
		const auto header = memory.Read<Header>(address);
		if (!header)
			return std::nullopt;

		const GameAddress ownFinish = address + offsetof(Header, finish);
		const bool isInline = header->storage == ownFinish;
		const GameAddress start = isInline ? address : header->data;
		const GameAddress limit = header->storage;
		const bool ordered = start && header->finish >= start && header->finish <= limit;
		if (!ordered)
			return std::nullopt;

		return Location{ start, header->finish - start };
	}

	// Copies the text into buffer and null-terminates it. nullopt when it can't be read or doesn't fit.
	inline std::optional<std::string_view> Read(const GameMemory& memory, GameAddress address, std::span<char> buffer) {
		const auto text = Locate(memory, address);
		if (!text || text->length >= buffer.size())
			return std::nullopt;

		if (text->length && !memory.ReadBytes(text->start, buffer.data(), text->length))
			return std::nullopt;

		buffer[text->length] = '\0';
		return std::string_view(buffer.data(), text->length);
	}
}
