#pragma once

#include "../Framework/GameMemory.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

// The reads SongTuning makes from the game's objects, written against GameMemory so a test can lay those objects out.
// Where the objects are (the chart, the live tuner, a captured pitch object) is the caller's business.
namespace SongTuningReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// One byte per string, low string first, in semitones from E standard: -2 (D standard) is 254.
	using StringTunings = std::array<uint8_t, 6>;

	// RSMods treats anything beyond two octaves as invalid.
	inline constexpr int kMaxStringOffset = 24;

	// The chart holds its tuning in a std::vector<int16_t> of six strings: begin, end and capacity pointers.
	inline constexpr GameAddress kChartTuningVector = 0x110;

	// Layout of the single-player tuner menu object.
	inline constexpr GameAddress kTunerStringOffsets = 0x1B8;
	// The tuner only names the tuning from the string offsets while this is nonzero.
	inline constexpr GameAddress kTunerHasTuning = 0x1FC;

	// Learn & Play's pitch manager holds player 0's capture channel (ECX 0) at +0x10 and player 1's (ECX 2) at +0x14.
	inline constexpr GameAddress kLpLeadRouteSlot = 0x10;
	inline constexpr GameAddress kLpBassRouteSlot = 0x14;
	// Guitar class, note ceiling and lowest note, three ints in a row.
	inline constexpr GameAddress kLpPitchFields = 0x11EC;
	inline constexpr GameAddress kLpPitchReference = 0x135C;

	// Maps a player seat (0 or 1) to Learn & Play's capture channel index (0 or 2).
	inline constexpr int LpCaptureChannel(unsigned playerIndex) noexcept {
		return playerIndex == 0 ? 0 : (playerIndex == 1 ? 2 : -1);
	}

	inline bool IsStringOffset(int offset) {
		return offset >= -kMaxStringOffset && offset <= kMaxStringOffset;
	}

	// A reference pitch in hertz that a real song could use.
	inline bool IsAudibleReference(float hertz) {
		return hertz > 20.0f && hertz < 2000.0f;
	}

	// The tuning of a chart, or nullopt when its tuning vector doesn't hold six strings within two octaves.
	inline std::optional<StringTunings> ReadChartTuning(const GameMemory& memory, GameAddress chart) {
		const bool wraps = chart > (std::numeric_limits<GameAddress>::max)() - kChartTuningVector;
		if (!chart || wraps)
			return std::nullopt;

		const auto vector = memory.Read<std::array<GameAddress, 3>>(chart + kChartTuningVector);
		if (!vector)
			return std::nullopt;

		const auto [begin, end, capacity] = *vector;
		const bool sixStrings = end >= begin && end - begin == sizeof(std::array<int16_t, 6>);
		const bool storage = begin >= Framework::kLowestGameObject && capacity >= end;
		if (!sixStrings || !storage)
			return std::nullopt;

		const auto offsets = memory.Read<std::array<int16_t, 6>>(begin);
		if (!offsets)
			return std::nullopt;

		StringTunings strings{};
		for (size_t i = 0; i < strings.size(); ++i) {
			if (!IsStringOffset((*offsets)[i]))
				return std::nullopt;

			strings[i] = static_cast<uint8_t>((*offsets)[i]);
		}

		return strings;
	}

	struct TunerRead {
		enum class Status { Read, Unreadable, NoTuning, OutOfRange };

		Status status = Status::Unreadable;
		StringTunings strings{};
		// For OutOfRange, the first string beyond two octaves and its offset.
		int badString = -1;
		int badOffset = 0;
	};

	// The tuning the open tuner shows: six ints, low string first. A tuner whose first word isn't vtable has been
	// freed or replaced, so it reads as unreadable.
	inline TunerRead ReadTunerTuning(const GameMemory& memory, GameAddress tuner, GameAddress vtable) {
		TunerRead result;

		// The vtable is checked on both sides of the fields, so fields read while the tuner was being freed,
		// replaced or built are rejected.
		const auto vtableBefore = memory.Read<GameAddress>(tuner);
		const auto offsets = memory.Read<std::array<int32_t, 6>>(tuner + kTunerStringOffsets);
		const auto hasTuning = memory.Read<int32_t>(tuner + kTunerHasTuning);
		const auto vtableAfter = memory.Read<GameAddress>(tuner);
		const bool liveBefore = vtableBefore && *vtableBefore == vtable;
		const bool liveAfter = vtableAfter && *vtableAfter == vtable;
		if (!liveBefore || !liveAfter || !offsets || !hasTuning)
			return result;

		if (*hasTuning == 0) {
			result.status = TunerRead::Status::NoTuning;
			return result;
		}

		for (size_t i = 0; i < offsets->size(); ++i) {
			const int offset = (*offsets)[i];
			if (!IsStringOffset(offset)) {
				result.status = TunerRead::Status::OutOfRange;
				result.badString = static_cast<int>(i);
				result.badOffset = offset;
				return result;
			}

			result.strings[i] = static_cast<uint8_t>(offset);
		}

		result.status = TunerRead::Status::Read;
		return result;
	}

	// The song's reference pitch in hertz. nullopt when the chain is broken or the value isn't a pitch a song could use.
	inline std::optional<float> ReadTrueTuningHz(const GameMemory& memory, GameAddress chainBase,
		std::span<const unsigned int> offsets) {
		const auto address = memory.FollowChain(chainBase, offsets);
		if (!address)
			return std::nullopt;

		const auto hertz = memory.Read<float>(*address);
		if (!hertz || !IsAudibleReference(*hertz))
			return std::nullopt;

		return *hertz;
	}

	// The same, rounded down: 440 for A440.
	inline std::optional<int> ReadTrueTuning(const GameMemory& memory, GameAddress chainBase,
		std::span<const unsigned int> offsets) {
		const auto hertz = ReadTrueTuningHz(memory, chainBase, offsets);
		if (!hertz)
			return std::nullopt;

		return static_cast<int>(std::floor(*hertz));
	}

	// Is object the pitch object the manager holds for route right now? One captured by a hook can be stale.
	inline bool IsLiveLpPitchObject(const GameMemory& memory, GameAddress managerGlobal, int route, GameAddress object) {
		const auto manager = memory.Read<GameAddress>(managerGlobal);
		if (!manager || *manager == 0)
			return false;

		const GameAddress slot = route == 0 ? kLpLeadRouteSlot : kLpBassRouteSlot;
		const auto routeObject = memory.Read<GameAddress>(*manager + slot);
		if (!routeObject || *routeObject == 0)
			return false;

		const auto current = memory.Read<GameAddress>(*routeObject + 4);
		return current && *current == object;
	}

	// Learn & Play's reference pitch in hertz for capture channel 0 (player 0) or 2 (player 1), read from the pitch
	// object a hook captured. nullopt unless the object is still the live one and its fields look like a guitar or bass.
	inline std::optional<float> ReadLpPitchReference(const GameMemory& memory, GameAddress managerGlobal, int route,
		GameAddress object) {
		const bool knownRoute = route == 0 || route == 2;
		if (!object || !knownRoute || !IsLiveLpPitchObject(memory, managerGlobal, route, object))
			return std::nullopt;

		// Checked again after the fields, so fields read while the manager swapped in another object are rejected.
		const auto fields = memory.Read<std::array<int32_t, 3>>(object + kLpPitchFields);
		const auto hertz = memory.Read<float>(object + kLpPitchReference);
		if (!fields || !hertz || !IsLiveLpPitchObject(memory, managerGlobal, route, object))
			return std::nullopt;

		const auto [guitarClass, ceiling, floorNote] = *fields;
		const bool guitarOrBass = guitarClass == 1 || guitarClass == 2;
		const bool noteRange = ceiling == 128 && floorNote >= 0 && floorNote <= 24;
		if (!guitarOrBass || !noteRange || !IsAudibleReference(*hertz))
			return std::nullopt;

		return *hertz;
	}

	// Both supported builds open the player route lookup with these five bytes; the next differs (0x0C Sept 2022, 0x08 Dec 2024).
	inline bool PlayerRouteLooksRight(const GameMemory& memory, GameAddress function) {
		static constexpr std::array<uint8_t, 5> prologue{ 0x55, 0x8B, 0xEC, 0x83, 0xEC };
		const auto actual = memory.Read<std::array<uint8_t, 5>>(function);
		return actual && *actual == prologue;
	}
}
