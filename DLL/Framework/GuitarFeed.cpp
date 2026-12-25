#include "GuitarFeed.hpp"

#include "../Log.hpp"

#include <algorithm>

namespace Framework {
	namespace {
		// The game delivers a packet every few milliseconds while an input is open.
		constexpr std::chrono::seconds kClosedAfter{ 2 };
	}

	void GuitarFeed::Tick(Clock::time_point now) {
		for (std::uint32_t input = 0; input < kMaxAudioInputs; ++input) {
			Stream& stream = streams_[input];
			const std::uint32_t packets = stream.packets.load(std::memory_order_acquire);
			if (packets != stream.seenPackets) {
				stream.seenPackets = packets;
				stream.lastPacket = now;
			}

			const bool delivering = packets != 0 && now - stream.lastPacket < kClosedAfter;
			const std::uint32_t rate = stream.heardRate.load(std::memory_order_relaxed);
			if (!delivering)
				Close(input);
			else if (rate != stream.openRate.load(std::memory_order_relaxed))
				Open(input, rate);
		}
	}

	void GuitarFeed::Stop() {
		for (std::uint32_t input = 0; input < kMaxAudioInputs; ++input)
			Close(input);
	}

	bool GuitarFeed::Process(std::uint32_t input, std::uint32_t sampleRate, std::span<const float> packet,
		std::span<float, kMaxFrames> edited) noexcept {
		if (input >= kMaxAudioInputs || sampleRate == 0 || packet.empty())
			return false;

		Stream& stream = streams_[input];
		stream.heardRate.store(sampleRate, std::memory_order_relaxed);
		stream.packets.fetch_add(1, std::memory_order_release);
		if (stream.openRate.load(std::memory_order_acquire) != sampleRate)
			return false;

		// The game can give a player another input between two packets, so two threads may meet here for a moment.
		if (stream.busy.exchange(true, std::memory_order_acquire))
			return false;

		const std::size_t frames = std::min<std::size_t>(packet.size(), kMaxFrames);
		std::copy_n(packet.data(), frames, edited.data());
		float* const channel = edited.data();
		const bool changed = chain_.ProcessTap(input, &channel, 1, static_cast<std::uint32_t>(frames));

		stream.busy.store(false, std::memory_order_release);
		return changed;
	}

	void GuitarFeed::Open(std::uint32_t input, std::uint32_t sampleRate) {
		Stream& stream = streams_[input];
		stream.openRate.store(0, std::memory_order_relaxed);

		const std::uint32_t latency = chain_.PrepareTap(input, { sampleRate, 1, kMaxFrames });
		stream.openRate.store(sampleRate, std::memory_order_release);
		LOG_INFO("[Framework] Player " << input + 1 << "'s guitar runs through the input chain: " << sampleRate << " Hz, "
			<< latency << " frames of delay" << std::endl);
	}

	void GuitarFeed::Close(std::uint32_t input) {
		if (streams_[input].openRate.exchange(0, std::memory_order_relaxed) == 0)
			return;

		chain_.ReleaseTap(input);
		LOG_INFO("[Framework] Player " << input + 1 << "'s guitar no longer runs through the input chain" << std::endl);
	}
}
