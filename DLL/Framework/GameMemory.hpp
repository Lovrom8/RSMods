#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>

namespace Framework {
	// An address in the game. The game is 32-bit, so its pointers are four bytes on every host, tests included.
	using GameAddress = uint32_t;

	// Windows never maps the first 64 KB, so a pointer below this is null or garbage.
	inline constexpr GameAddress kLowestGameObject = 0x10000;

	// Reads the game's memory. The DLL reads the live process through MemUtil::LiveMemory(); a test passes a fake
	// laid out like the game, so code that walks the game's objects runs without it.
	class GameMemory {
	public:
		virtual ~GameMemory() = default;

		// Copies size bytes at address into out. Returns false, leaving out unspecified, when any byte can't be read.
		virtual bool ReadBytes(GameAddress address, void* out, size_t size) const = 0;

		// nullopt for a null address or one that can't be read.
		template <typename T>
			requires std::is_trivially_copyable_v<T>
		std::optional<T> Read(GameAddress address) const {
			T value{};
			if (!address || !ReadBytes(address, &value, sizeof(value)))
				return std::nullopt;

			return value;
		}

		// The pointer stored at object + offset. nullopt when object or the pointer is below kLowestGameObject, or
		// object + offset wraps.
		std::optional<GameAddress> ReadPointer(GameAddress object, GameAddress offset) const {
			const bool wraps = object > (std::numeric_limits<GameAddress>::max)() - offset;
			if (object < kLowestGameObject || wraps)
				return std::nullopt;

			const auto pointer = Read<GameAddress>(object + offset);
			if (!pointer || *pointer < kLowestGameObject)
				return std::nullopt;

			return pointer;
		}

		// Follows a pointer chain as Cheat Engine writes one: read the pointer at base and add the first offset, read
		// the pointer there and add the next, and so on. nullopt when a link is not a pointer or an offset wraps. The
		// address returned is not checked; reading it is the caller's step.
		std::optional<GameAddress> FollowChain(GameAddress base, std::span<const unsigned int> offsets) const {
			GameAddress address = base;
			for (const unsigned int offset : offsets) {
				const auto object = ReadPointer(address, 0);
				const bool wraps = object && *object > (std::numeric_limits<GameAddress>::max)() - offset;
				if (!object || wraps)
					return std::nullopt;

				address = *object + offset;
			}

			return address;
		}
	};
}
