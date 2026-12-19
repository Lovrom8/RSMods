#pragma once

#include "MemUtil.hpp"

#include <array>
#include <cstdint>

// Reads from the game's key/value objects through their own virtual functions. Lookups return borrowed values,
// and a fault inside the game's code (a stale object) reads as "missing" instead of crashing.
namespace GameJson {
	inline constexpr std::uintptr_t kSlotNumberLookup = 0x14;
	inline constexpr std::uintptr_t kSlotObjectLookup = 0x18;
	inline constexpr std::uintptr_t kSlotAsNumber = 0x50;
	inline constexpr std::uintptr_t kSlotAsObject = 0x5C;
	inline constexpr std::uintptr_t kNumberValue = 8;

	using LookupFn = std::uintptr_t(__fastcall*)(std::uintptr_t self, void* edx, const char* key);
	using CastFn = std::uintptr_t(__fastcall*)(std::uintptr_t self, void* edx);

	inline std::uintptr_t Slot(std::uintptr_t object, std::uintptr_t slot) {
		std::uintptr_t table = 0;
		std::uintptr_t function = 0;
		if (!object || !MemUtil::TryRead(object, table) || !MemUtil::TryRead(table + slot, function))
			return 0;
		return function;
	}

	inline std::uintptr_t CallLookup(std::uintptr_t object, std::uintptr_t slot, const char* key) {
		const auto lookup = reinterpret_cast<LookupFn>(Slot(object, slot));
		if (!lookup)
			return 0;
		__try {
			return lookup(object, nullptr, key);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return 0;
		}
	}

	inline std::uintptr_t CallCast(std::uintptr_t value, std::uintptr_t slot) {
		const auto cast = reinterpret_cast<CastFn>(Slot(value, slot));
		if (!cast)
			return 0;
		__try {
			return cast(value, nullptr);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return 0;
		}
	}

	inline bool NumberOf(std::uintptr_t value, int& out) {
		const std::uintptr_t number = CallCast(value, kSlotAsNumber);
		double read = 0.0;
		if (!number || !MemUtil::TryRead(number + kNumberValue, read))
			return false;
		if (!(read > -1.0e6 && read < 1.0e6))
			return false;

		out = static_cast<int>(read);
		return true;
	}

	inline bool ReadInt(std::uintptr_t object, const char* key, int& out) {
		return NumberOf(CallLookup(object, kSlotNumberLookup, key), out);
	}

	inline std::uintptr_t ReadObject(std::uintptr_t object, const char* key) {
		return CallCast(CallLookup(object, kSlotObjectLookup, key), kSlotAsObject);
	}

	// A tuning object's six string offsets, low string first, in semitones from E standard.
	inline bool ReadStringOffsets(std::uintptr_t tuning, std::array<int, 6>& offsets) {
		static constexpr const char* keys[]{ "string0", "string1", "string2", "string3", "string4", "string5" };
		for (std::size_t i = 0; i < offsets.size(); ++i) {
			if (!ReadInt(tuning, keys[i], offsets[i]))
				return false;
		}
		return true;
	}
}
