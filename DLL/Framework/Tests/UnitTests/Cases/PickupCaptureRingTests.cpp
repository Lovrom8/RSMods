#include "PickupCaptureRing.hpp"

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace {
	using PickupCapture::Ring;

	std::vector<float> Counting(std::uint32_t first, std::size_t count) {
		std::vector<float> samples(count);
		for (std::size_t i = 0; i < count; ++i)
			samples[i] = std::bit_cast<float>(static_cast<std::uint32_t>(first + i));
		return samples;
	}
}

TEST(PickupCaptureRing, KeepsOrderAcrossTheWrap) {
	auto ring = std::make_unique<Ring>();
	std::vector<float> out(Ring::kCapacity);
	std::uint32_t next = 0;
	std::uint32_t expected = 0;
	for (int round = 0; round < 5; ++round) {
		const auto packet = Counting(next, Ring::kCapacity / 3);
		ring->Push(packet, 48000);
		next += static_cast<std::uint32_t>(packet.size());

		const std::size_t drained = ring->Drain(out);
		ASSERT_EQ(drained, packet.size());
		for (std::size_t i = 0; i < drained; ++i)
			ASSERT_EQ(std::bit_cast<std::uint32_t>(out[i]), expected++);
	}

	EXPECT_EQ(ring->Dropped(), 0u);
}

TEST(PickupCaptureRing, CountsWhatDoesNotFit) {
	auto ring = std::make_unique<Ring>();
	ring->Push(Counting(0, Ring::kCapacity - 10), 44100);
	ring->Push(Counting(0, 25), 44100);
	EXPECT_EQ(ring->Dropped(), 15u);
	EXPECT_EQ(ring->SampleRate(), 44100u);

	std::vector<float> out(16);
	EXPECT_EQ(ring->Drain(out), 16u);
	EXPECT_EQ(std::bit_cast<std::uint32_t>(out.front()), 0u);
}

TEST(PickupCaptureRing, IgnoresAnImplausibleSampleRate) {
	auto ring = std::make_unique<Ring>();
	ring->Push(Counting(0, 4), 0);
	EXPECT_EQ(ring->SampleRate(), 48000u);
}

// One producer and one consumer at once: every sample arrives once, in order, or is counted as dropped.
TEST(PickupCaptureRing, OneProducerOneConsumerLoseNothingUncounted) {
	auto ring = std::make_unique<Ring>();
	std::atomic<bool> done{ false };
	constexpr std::uint32_t kTotal = 4000000;
	std::thread producer([&] {
		std::uint32_t next = 0;
		std::uint32_t size = 1;
		while (next < kTotal) {
			size = size * 1103515245u + 12345u;
			const std::size_t count = (std::min<std::size_t>)(1 + (size >> 16) % 960, kTotal - next);
			ring->Push(Counting(next, count), 48000);
			next += static_cast<std::uint32_t>(count);
		}
		done.store(true, std::memory_order_release);
	});

	std::vector<float> out(4096);
	std::uint64_t received = 0;
	std::uint32_t last = 0;
	bool first = true;
	bool ordered = true;
	for (;;) {
		const bool finished = done.load(std::memory_order_acquire);
		const std::size_t drained = ring->Drain(out);
		for (std::size_t i = 0; i < drained; ++i) {
			const std::uint32_t value = std::bit_cast<std::uint32_t>(out[i]);
			ordered = ordered && (first || value > last);
			first = false;
			last = value;
		}
		received += drained;
		if (finished && !drained)
			break;
	}
	producer.join();

	EXPECT_TRUE(ordered);
	EXPECT_EQ(received + ring->Dropped(), kTotal);
}
