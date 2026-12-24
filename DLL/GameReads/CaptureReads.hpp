#pragma once

#include "../Framework/GameMemory.hpp"
#include "../InputTrimPolicy.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

// Whose guitar a capture input of the game is, and in what format its samples arrive.
namespace CaptureReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	// Windows' WAVEFORMATEXTENSIBLE.
#pragma pack(push, 1)
	struct SampleFormat {
		struct {
			std::uint16_t wFormatTag;
			std::uint16_t nChannels;
			std::uint32_t nSamplesPerSec;
			std::uint32_t nAvgBytesPerSec;
			std::uint16_t nBlockAlign;
			std::uint16_t wBitsPerSample;
			std::uint16_t cbSize;
		} Format;
		struct {
			std::uint16_t wValidBitsPerSample;
		} Samples;
		std::uint32_t dwChannelMask;
		struct {
			std::uint32_t Data1;
			std::uint16_t Data2;
			std::uint16_t Data3;
			std::uint8_t Data4[8];
		} SubFormat;
	};
#pragma pack(pop)

	// The start of the game's input object, up to the last field read here.
	struct InputRecord {
		std::uint32_t vtable;
		std::uint32_t detectorCallback;
		std::uint32_t unknown08;
		std::uint32_t id;
		std::uint32_t unknown10[2];
		SampleFormat format;
	};
	static_assert(offsetof(InputRecord, id) == 0x0C);
	static_assert(offsetof(InputRecord, format) == 0x18);
	static_assert(sizeof(InputRecord) == 0x40);

	// What each of the game's inputs is used for, by its id.
	using InputModes = std::array<std::uint32_t, 10>;

	struct GuitarInput {
		std::uint32_t player = 0;
		std::uint32_t sampleRate = 0;
	};

	// nullopt for an input that is no player's guitar, such as a microphone, or isn't mono float.
	inline std::optional<GuitarInput> Read(const GameMemory& game, GameAddress input, GameAddress modes) {
		const auto record = game.Read<InputRecord>(input);
		const auto inputModes = game.Read<InputModes>(modes);
		if (!record || !inputModes)
			return std::nullopt;

		const int player = InputTrimPolicy::PlayerOf(inputModes->data(), record->id);
		if (player < 0 || !InputTrimPolicy::IsMonoFloat(record->format))
			return std::nullopt;

		return GuitarInput{ static_cast<std::uint32_t>(player), record->format.Format.nSamplesPerSec };
	}
}
