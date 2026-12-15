#pragma once

#include "Framework/GameVersion.hpp"

namespace DisconnectedPolicy {
	// TEST clears ZF for every mode except Real Tone (0) and Disconnected (2).
	enum : unsigned char { kResetMask = 0xFD };

	inline constexpr Framework::GameVersion::Site kMenu{ "Multiplayer disabled flag", 0x65CF10, 0x25DDE3 };
	inline constexpr Framework::GameVersion::Site kMode{ "P2 input reset", 0x66FAD6, 0x2708DF };
	inline constexpr Framework::GameVersion::Site kExit{ "Keep P2 input", 0x66FB1C, 0x270921 };
}
