#pragma once

#include "AudioInput.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <span>

namespace Framework {
	// RSMods' own tap: takes what the game's capture threads deliver through the input chain, one mono stream per player.
	class GuitarFeed {
	public:
		using Clock = std::chrono::steady_clock;

		// As much as the game keeps for an input. It drops what a longer packet has beyond that.
		static constexpr std::uint32_t kMaxFrames = 4096;

		explicit GuitarFeed(AudioInputChain& chain) : chain_(chain) {}

		// MainThread, every tick. Opens an input once packets arrive, follows a new sample rate, and closes the input
		// when they stop.
		void Tick(Clock::time_point now);

		// MainThread. Closes every input. Packets are left alone until the next Tick.
		void Stop();

		// The input's capture thread: never allocates, locks or logs. Writes the packet, as the chain changed it, to
		// `edited`. Returns false when the game should get the packet as it is.
		[[nodiscard]] bool Process(std::uint32_t input, std::uint32_t sampleRate, std::span<const float> packet,
			std::span<float, kMaxFrames> edited) noexcept;

	private:
		struct Stream {
			// Written by the capture thread.
			std::atomic<std::uint32_t> heardRate{ 0 };
			std::atomic<std::uint32_t> packets{ 0 };
			std::atomic<bool> busy{ false };

			// The rate the chain is prepared for, 0 while the input is closed. Written on MainThread.
			std::atomic<std::uint32_t> openRate{ 0 };

			// MainThread only.
			std::uint32_t seenPackets = 0;
			Clock::time_point lastPacket{};
		};

		void Open(std::uint32_t input, std::uint32_t sampleRate);
		void Close(std::uint32_t input);

		AudioInputChain& chain_;
		std::array<Stream, kMaxAudioInputs> streams_;
	};
}
