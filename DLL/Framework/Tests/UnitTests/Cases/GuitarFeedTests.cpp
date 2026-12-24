// The guitar from the game's capture callback to the input chain.
#include "Framework/GuitarFeed.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "GameReads/CaptureReads.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <optional>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Framework::AudioInputChain;
using Framework::CaptureFormat;
using Framework::GuitarFeed;

namespace {
	constexpr std::uint32_t kRate = 48000;

	class Doubler final : public Framework::IInputProcessor {
	public:
		bool changes = true;
		std::vector<CaptureFormat> prepared;

		void Prepare(std::uint32_t, const CaptureFormat& format) override { prepared.push_back(format); }

		bool Process(std::uint32_t, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
			bool) noexcept override {
			for (std::uint32_t channel = 0; channel < channelCount && changes; ++channel)
				std::for_each_n(channels[channel], frames, [](float& sample) { sample *= 2.0f; });
			return changes;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return 0; }
	};

	class GuitarFeedTest : public testing::Test {
	protected:
		Doubler doubler;
		AudioInputChain chain;
		GuitarFeed feed{ chain };
		GuitarFeed::Clock::time_point now{ 100s };
		std::array<float, GuitarFeed::kMaxFrames> edited{};

		void SetUp() override { chain.Add(nullptr, doubler, 0); }

		bool Deliver(std::uint32_t input = 0, std::uint32_t rate = kRate, const std::vector<float>& packet = { 0.25f, -0.5f }) {
			return feed.Process(input, rate, packet, edited);
		}

		void TickAfter(std::chrono::milliseconds passed) {
			now += passed;
			feed.Tick(now);
		}
	};
}

TEST_F(GuitarFeedTest, RunsAPlayersPacketsThroughTheChain) {
	TickAfter(0ms);
	EXPECT_FALSE(chain.TapLive()) << "nothing was delivered yet";
	EXPECT_FALSE(Deliver()) << "the chain isn't prepared for the first packet";

	TickAfter(250ms);
	ASSERT_EQ(doubler.prepared.size(), 1u);
	EXPECT_EQ(doubler.prepared[0].sampleRate, kRate);
	EXPECT_EQ(doubler.prepared[0].channelCount, 1u);
	EXPECT_EQ(doubler.prepared[0].maxFrames, GuitarFeed::kMaxFrames);

	const std::vector<float> packet{ 0.25f, -0.5f };
	EXPECT_TRUE(Deliver(0, kRate, packet));
	EXPECT_EQ(edited[0], 0.5f);
	EXPECT_EQ(edited[1], -1.0f);
	EXPECT_EQ(packet[0], 0.25f) << "the game's own samples stay as they were";

	doubler.changes = false;
	EXPECT_FALSE(Deliver()) << "nothing changed, so the game gets its own";
}

TEST_F(GuitarFeedTest, KeepsPlayersApart) {
	Deliver(1);
	TickAfter(250ms);
	EXPECT_TRUE(chain.TapLive(1));
	EXPECT_FALSE(chain.TapLive(0));
	EXPECT_TRUE(Deliver(1));
	EXPECT_FALSE(Deliver(0)) << "player 1 has only just begun";
}

TEST_F(GuitarFeedTest, FollowsANewSampleRate) {
	Deliver();
	TickAfter(250ms);
	EXPECT_FALSE(Deliver(0, 44100)) << "the chain is still prepared for the old rate";

	TickAfter(250ms);
	EXPECT_EQ(doubler.prepared.back().sampleRate, 44100u);
	EXPECT_TRUE(Deliver(0, 44100));
	EXPECT_FALSE(Deliver(0, kRate));
}

TEST_F(GuitarFeedTest, ClosesAnInputThatStopsDelivering) {
	Deliver();
	TickAfter(250ms);
	TickAfter(1900ms);
	EXPECT_TRUE(chain.TapLive(0)) << "a short gap";

	TickAfter(100ms);
	EXPECT_FALSE(chain.TapLive(0));
	EXPECT_FALSE(Deliver()) << "it has to open again first";

	TickAfter(250ms);
	EXPECT_TRUE(Deliver());
}

TEST_F(GuitarFeedTest, StopsUntilTheNextTick) {
	Deliver();
	TickAfter(250ms);
	feed.Stop();
	EXPECT_FALSE(chain.TapLive());
	EXPECT_FALSE(Deliver());

	TickAfter(250ms);
	EXPECT_TRUE(Deliver());
}

TEST_F(GuitarFeedTest, ChangesOnlyWhatTheGameKeeps) {
	const std::vector<float> packet(GuitarFeed::kMaxFrames + 100, 0.25f);
	Deliver(0, kRate, packet);
	TickAfter(250ms);
	EXPECT_TRUE(Deliver(0, kRate, packet));
	EXPECT_EQ(edited.back(), 0.5f);
}

TEST_F(GuitarFeedTest, LeavesWhatItCannotUse) {
	EXPECT_FALSE(Deliver(Framework::kMaxAudioInputs));
	EXPECT_FALSE(Deliver(0, 0));
	EXPECT_FALSE(Deliver(0, kRate, {}));
	TickAfter(250ms);
	EXPECT_TRUE(doubler.prepared.empty());
}

TEST_F(GuitarFeedTest, MainThreadMayTickAndStopWhilePacketsArrive) {
	std::atomic<bool> done{ false };
	std::atomic<std::uint32_t> changed{ 0 };
	std::thread capture([&] {
		std::array<float, GuitarFeed::kMaxFrames> own{};
		const std::vector<float> packet(64, 0.25f);
		while (!done) {
			if (!feed.Process(0, kRate, packet, own))
				continue;
			EXPECT_EQ(own[63], 0.5f);
			++changed;
		}
	});

	const auto deadline = GuitarFeed::Clock::now() + 5s;
	for (int round = 0; round < 200 || (changed == 0 && GuitarFeed::Clock::now() < deadline); ++round) {
		TickAfter(10ms);
		if (round % 10 == 9)
			feed.Stop();
		std::this_thread::yield();
	}
	done = true;
	capture.join();
	EXPECT_GT(changed, 0u);
}

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kInput = 0x50000000;
	constexpr Address kModes = 0x51000000;

	// Mono float, as the game asks PortAudio for.
	CaptureReads::InputRecord Input(std::uint32_t id) {
		CaptureReads::InputRecord input{};
		input.id = id;
		input.format.Format = { 0xFFFE, 1, kRate, kRate * 4, 4, 32, 22 };
		input.format.Samples.wValidBitsPerSample = 32;
		input.format.dwChannelMask = 4;
		input.format.SubFormat = { 3, 0, 0x10, { 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 } };
		return input;
	}

	// Input 3 is player 1's, input 7 player 2's, and 5 marks an unused one.
	constexpr CaptureReads::InputModes kTwoPlayers{ 5, 5, 5, 0, 5, 5, 1, 2, 5, 5 };

	std::optional<CaptureReads::GuitarInput> ReadInput(const CaptureReads::InputRecord& input,
		const CaptureReads::InputModes& modes = kTwoPlayers) {
		FakeGameMemory game;
		game.Put(kInput, input);
		game.Put(kModes, modes);
		return CaptureReads::Read(game, kInput, kModes);
	}
}

TEST(CaptureReads, TellsWhoseGuitarAnInputIs) {
	const auto first = ReadInput(Input(3));
	ASSERT_TRUE(first);
	EXPECT_EQ(first->player, 0u);
	EXPECT_EQ(first->sampleRate, kRate);

	const auto second = ReadInput(Input(7));
	ASSERT_TRUE(second);
	EXPECT_EQ(second->player, 1u);
}

TEST(CaptureReads, LeavesOtherInputsAlone) {
	EXPECT_FALSE(ReadInput(Input(6))) << "used for something other than a guitar";
	EXPECT_FALSE(ReadInput(Input(0))) << "unused";
	EXPECT_FALSE(ReadInput(Input(10))) << "past the last one";

	CaptureReads::InputModes shared = kTwoPlayers;
	shared[4] = 0;
	EXPECT_FALSE(ReadInput(Input(3), shared)) << "two inputs for one player";
}

TEST(CaptureReads, TakesOnlyMonoFloat) {
	auto stereo = Input(3);
	stereo.format.Format.nChannels = 2;
	stereo.format.Format.nBlockAlign = 8;
	EXPECT_FALSE(ReadInput(stereo));

	auto integers = Input(3);
	integers.format.SubFormat.Data1 = 1;
	EXPECT_FALSE(ReadInput(integers));
}

TEST(CaptureReads, SurvivesAnInputThatIsGone) {
	FakeGameMemory game;
	EXPECT_FALSE(CaptureReads::Read(game, kInput, kModes));
	game.Put(kInput, Input(3));
	EXPECT_FALSE(CaptureReads::Read(game, kInput, kModes));
	EXPECT_FALSE(CaptureReads::Read(game, 0, kModes));
}
