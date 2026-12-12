#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace NoiseGatePolicy {
	// Hysteresis raises the opening threshold above the closing threshold.
	inline constexpr unsigned kDefaultHysteresisDb = 2;
	inline constexpr unsigned kDefaultHoldMs = 100;
	// Signal-relative opening: while closed the gate waits this far under the accepted calibration
	// level. 0 is Off (the game's own threshold).
	inline constexpr unsigned kDefaultGapDb = 30;
	inline constexpr unsigned kMinimumGapDb = 10;
	inline constexpr unsigned kMaximumGapDb = 50;

	struct Parameters {
		unsigned hysteresisDb = kDefaultHysteresisDb;
		unsigned holdMs = kDefaultHoldMs;
		unsigned gapDb = 0;
		// The accepted calibration level in raw input dBFS; not finite when unknown.
		float acceptedDb = std::numeric_limits<float>::quiet_NaN();
	};

	// 0, or a gap within 10 to 50 dB; a step below 10 turns it off.
	inline unsigned StepGap(unsigned gapDb, int direction) noexcept {
		if (!direction)
			return gapDb;
		const int next = static_cast<int>(gapDb) + 5 * direction;
		if (next < static_cast<int>(kMinimumGapDb))
			return direction < 0 ? 0u : kMinimumGapDb;
		return static_cast<unsigned>((std::min)(next, static_cast<int>(kMaximumGapDb)));
	}

	inline float ThresholdDb(float savedFloor) noexcept {
		return -84.0f + (savedFloor + 90.0f) * 0.85f;
	}

	// The floor RTPC value that puts the game's gate threshold at thresholdDb.
	inline float FloorForThreshold(float thresholdDb) noexcept {
		return (thresholdDb + 84.0f) / 0.85f - 90.0f;
	}

	inline bool SignalRelative(Parameters parameters) noexcept {
		return parameters.gapDb && std::isfinite(parameters.acceptedDb);
	}

	inline Parameters ForPlayer(std::uint32_t player, Parameters selectedInstrument) noexcept {
		if (player == 0)
			return selectedInstrument;
		return { 0, 0, 0, std::numeric_limits<float>::quiet_NaN() };
	}

	// Hysteresis raises opening; GAP can raise it further.
	inline float OpenThresholdDb(float savedFloor, Parameters parameters) noexcept {
		const float normal = ThresholdDb(savedFloor) + static_cast<float>(parameters.hysteresisDb);
		return SignalRelative(parameters)
			? (std::max)(normal, parameters.acceptedDb - static_cast<float>(parameters.gapDb)) : normal;
	}

	// While open, keep the RTPC at the noise-derived threshold.
	inline float OpenFloor(float savedFloor) noexcept {
		return savedFloor;
	}

	inline float ClosedFloor(float savedFloor, Parameters parameters) noexcept {
		const float open = OpenThresholdDb(savedFloor, parameters);
		return open > ThresholdDb(savedFloor) ? FloorForThreshold(open) : savedFloor;
	}

	// Closing never falls below the noise-derived threshold.
	inline float CloseThresholdDb(float savedFloor) noexcept {
		return ThresholdDb(savedFloor);
	}

	// How far a note at the accepted level can decay before the gate cuts it.
	inline float RangeDb(float acceptedDb, float savedFloor) noexcept {
		return acceptedDb - CloseThresholdDb(savedFloor);
	}

	struct State {
		bool open = false;
		bool holding = false;
		std::uint32_t belowSince = 0;
	};

	inline bool Active(Parameters parameters) noexcept {
		return parameters.hysteresisDb || SignalRelative(parameters);
	}

	// The floor value the game's gate must see now.
	inline float LiveFloor(const State& state, float savedFloor, Parameters parameters) noexcept {
		if (!Active(parameters))
			return savedFloor;
		return state.open ? OpenFloor(savedFloor) : ClosedFloor(savedFloor, parameters);
	}

	// Returns true when the gate opens or closes.
	inline bool Update(State& state, float inputDb, float savedFloor,
		Parameters parameters, std::uint32_t now) noexcept {
		if (!Active(parameters) || !std::isfinite(inputDb) || !std::isfinite(savedFloor)) {
			const bool changed = state.open;
			state = {};
			return changed;
		}

		const float normal = CloseThresholdDb(savedFloor);
		if (!state.open) {
			if (inputDb < OpenThresholdDb(savedFloor, parameters))
				return false;
			state.open = true;
			state.holding = false;
			return true;
		}

		if (inputDb >= normal) {
			state.holding = false;
			return false;
		}

		if (!state.holding) {
			state.holding = true;
			state.belowSince = now;
		}
		if (now - state.belowSince < parameters.holdMs)
			return false;

		state = {};
		return true;
	}
}
