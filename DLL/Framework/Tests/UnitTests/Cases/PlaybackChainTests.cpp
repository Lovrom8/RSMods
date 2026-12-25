// The processors on the game's playback: interleaved buffers in the device's or the decoder's format go in, planar
// float blocks reach the processors, and only a changed block is written back.

#include "Framework/PlaybackChain.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

using namespace Framework;
using namespace std::chrono_literals;

namespace {
	const IMod* Owner(int index) {
		static std::array<int, 32> owners{};
		return reinterpret_cast<const IMod*>(&owners[static_cast<std::size_t>(index)]);
	}

	// Multiplies every sample, and records the blocks it was handed.
	class Gain final : public IPlaybackProcessor {
	public:
		explicit Gain(float gain) : gain_(gain) {}

		std::optional<bool> ProcessMusic(const PlaybackBlock& block, float* const* channels) noexcept override {
			music.push_back(block);
			return Apply(block, channels);
		}

		std::optional<bool> ProcessMix(const PlaybackBlock& block, float* const* channels) noexcept override {
			mix.push_back(block);
			return Apply(block, channels);
		}

		std::chrono::milliseconds FadeOut() const override { return fadeOut; }

		std::chrono::milliseconds fadeOut{};
		std::vector<PlaybackBlock> music;
		std::vector<PlaybackBlock> mix;

	private:
		bool Apply(const PlaybackBlock& block, float* const* channels) const {
			if (gain_ == 1.0f)
				return false;

			for (std::uint32_t channel = 0; channel < block.channelCount; ++channel) {
				for (std::uint32_t frame = 0; frame < block.frames; ++frame)
					channels[channel][frame] *= gain_;
			}
			return true;
		}

		float gain_;
	};

	PlaybackBlock Stereo(std::uint32_t frames) {
		PlaybackBlock block;
		block.sampleRate = 48000;
		block.channelCount = 2;
		block.frames = frames;
		return block;
	}

	void ActivateAll(PlaybackChain& chain) {
		chain.PublishActive([](const IMod*) { return true; });
	}

	PlaybackChain::Clock::time_point g_now;

	PlaybackChain::Clock::time_point TestNow() {
		return g_now;
	}

	// Plays one frame of full scale through the mix.
	float MixOf(PlaybackChain& chain) {
		std::array<float, 2> samples = { 1.0f, 1.0f };
		chain.ProcessMix(samples.data(), SampleFormat::Float32, Stereo(1));
		return samples[0];
	}
}

TEST(PlaybackChain, EditsEveryFormat) {
	PlaybackChain chain;
	Gain half(0.5f);
	ASSERT_TRUE(chain.Add(Owner(0), half));
	ActivateAll(chain);

	std::array<std::int16_t, 4> shorts = { 1000, -2000, 32766, -32768 };
	chain.ProcessMusic(shorts.data(), SampleFormat::Int16, Stereo(2));
	EXPECT_EQ(shorts, (std::array<std::int16_t, 4>{ 500, -1000, 16383, -16384 }));

	std::array<float, 4> floats = { 1.0f, -1.0f, 0.25f, std::numeric_limits<float>::quiet_NaN() };
	chain.ProcessMix(floats.data(), SampleFormat::Float32, Stereo(2));
	EXPECT_EQ(floats, (std::array<float, 4>{ 0.5f, -0.5f, 0.125f, 0.0f })) << "a bad sample becomes silence";

	std::array<std::int32_t, 4> ints = { 1 << 30, -(1 << 30), 0, std::numeric_limits<std::int32_t>::min() };
	chain.ProcessMix(ints.data(), SampleFormat::Int32, Stereo(2));
	EXPECT_EQ(ints, (std::array<std::int32_t, 4>{ 1 << 29, -(1 << 29), 0, -(1 << 30) }));
}

TEST(PlaybackChain, ClampsInsteadOfWrapping) {
	PlaybackChain chain;
	Gain loud(4.0f);
	ASSERT_TRUE(chain.Add(Owner(0), loud));
	ActivateAll(chain);

	std::array<std::int16_t, 2> shorts = { 20000, -20000 };
	chain.ProcessMusic(shorts.data(), SampleFormat::Int16, Stereo(1));
	EXPECT_EQ(shorts, (std::array<std::int16_t, 2>{ 32767, -32768 }));

	std::array<std::int32_t, 2> ints = { 2000000000, -2000000000 };
	chain.ProcessMix(ints.data(), SampleFormat::Int32, Stereo(1));
	EXPECT_EQ(ints, (std::array<std::int32_t, 2>{ std::numeric_limits<std::int32_t>::max(), std::numeric_limits<std::int32_t>::min() }));
}

// A gain so small it rounds back proves the buffer was written; every Int16 value has to survive that trip.
TEST(PlaybackChain, Int16SurvivesTheRoundTrip) {
	PlaybackChain chain;
	Gain almostOne(1.0f + std::numeric_limits<float>::epsilon());
	ASSERT_TRUE(chain.Add(Owner(0), almostOne));
	ActivateAll(chain);

	std::vector<std::int16_t> samples;
	for (int value = -32768; value <= 32767; ++value)
		samples.push_back(static_cast<std::int16_t>(value));

	const std::vector<std::int16_t> original = samples;
	chain.ProcessMusic(samples.data(), SampleFormat::Int16, Stereo(32768));
	EXPECT_EQ(samples, original);
}

TEST(PlaybackChain, SplitsLongBuffers) {
	PlaybackChain chain;
	Gain half(0.5f);
	ASSERT_TRUE(chain.Add(Owner(0), half));
	ActivateAll(chain);

	std::vector<std::int16_t> samples(2 * 2500, 100);
	PlaybackBlock buffer = Stereo(2500);
	buffer.stream = 7;
	buffer.position = 10000;
	buffer.length = 480000;
	chain.ProcessMusic(samples.data(), SampleFormat::Int16, buffer);

	ASSERT_EQ(half.music.size(), 3u);
	EXPECT_EQ(half.music[0].frames, 1024u);
	EXPECT_EQ(half.music[1].position, 11024u) << "each part knows where it is in the stream";
	EXPECT_EQ(half.music[2].position, 12048u);
	EXPECT_EQ(half.music[2].frames, 452u);
	EXPECT_EQ(half.music[2].stream, 7u);
	EXPECT_EQ(samples, std::vector<std::int16_t>(2 * 2500, 50)) << "every part is written back";
}

TEST(PlaybackChain, RunsOnlyActiveOwnersInTheOrderAdded) {
	PlaybackChain chain;
	Gain first(0.5f);
	Gain second(3.0f);
	ASSERT_TRUE(chain.Add(Owner(0), first) && chain.Add(Owner(1), second));
	EXPECT_TRUE(chain.Add(Owner(0), first)) << "a retried mod adds its own again";

	std::array<float, 2> samples = { 1.0f, 1.0f };
	chain.ProcessMix(samples.data(), SampleFormat::Float32, Stereo(1));
	EXPECT_TRUE(first.mix.empty() && samples[0] == 1.0f) << "nobody is Active yet";

	ActivateAll(chain);
	chain.ProcessMix(samples.data(), SampleFormat::Float32, Stereo(1));
	EXPECT_EQ(samples[0], 1.5f);
	EXPECT_EQ(first.mix.size(), 1u) << "adding it twice doesn't run it twice";

	chain.PublishActive([](const IMod* owner) { return owner == Owner(1); });
	chain.ProcessMix(samples.data(), SampleFormat::Float32, Stereo(1));
	EXPECT_EQ(samples[0], 4.5f);
	EXPECT_EQ(first.mix.size(), 1u);
}

TEST(PlaybackChain, RunsOnForTheFadeOutItAskedFor) {
	PlaybackChain chain(&TestNow);
	Gain sudden(0.5f);
	Gain gradual(0.25f);
	gradual.fadeOut = 100ms;
	ASSERT_TRUE(chain.Add(Owner(0), sudden) && chain.Add(Owner(1), gradual));
	EXPECT_EQ(MixOf(chain), 1.0f) << "a mod that was never on has nothing to fade out";

	ActivateAll(chain);
	EXPECT_EQ(MixOf(chain), 0.125f);
	EXPECT_TRUE(gradual.mix.back().active);

	chain.Deactivate(Owner(0));
	chain.Deactivate(Owner(1));
	EXPECT_EQ(MixOf(chain), 0.25f) << "only the one that asked for it goes on";
	EXPECT_FALSE(gradual.mix.back().active) << "and it is told that its mod is off";

	g_now += 60ms;
	chain.PublishActive([](const IMod*) { return false; });
	g_now += 60ms;
	EXPECT_EQ(MixOf(chain), 1.0f) << "the end of the tick doesn't start the fade-out again";
}

TEST(PlaybackChain, AModThatComesBackEndsItsFadeOut) {
	PlaybackChain chain(&TestNow);
	Gain half(0.5f);
	half.fadeOut = 100ms;
	ASSERT_TRUE(chain.Add(Owner(0), half));

	ActivateAll(chain);
	chain.Deactivate(Owner(0));
	ActivateAll(chain);
	g_now += 200ms;
	EXPECT_EQ(MixOf(chain), 0.5f);
	EXPECT_TRUE(half.mix.back().active);

	chain.Deactivate(Owner(0));
	EXPECT_EQ(MixOf(chain), 0.5f) << "the next one is as long as the first";
	EXPECT_FALSE(half.mix.back().active);
}

TEST(PlaybackChain, StopEndsOneOwnersFadeOut) {
	PlaybackChain chain(&TestNow);
	Gain stopped(0.5f);
	Gain fading(0.25f);
	stopped.fadeOut = fading.fadeOut = 100ms;
	ASSERT_TRUE(chain.Add(Owner(0), stopped) && chain.Add(Owner(1), fading));

	ActivateAll(chain);
	chain.Deactivate(Owner(0));
	chain.Deactivate(Owner(1));
	chain.Stop(Owner(0));
	EXPECT_EQ(MixOf(chain), 0.25f);
}

TEST(PlaybackChain, StopAllLeavesNoFadeOut) {
	PlaybackChain chain(&TestNow);
	Gain half(0.5f);
	half.fadeOut = 100ms;
	ASSERT_TRUE(chain.Add(Owner(0), half));

	ActivateAll(chain);
	chain.StopAll();
	EXPECT_EQ(MixOf(chain), 1.0f);
	chain.Deactivate(Owner(0));
	EXPECT_EQ(MixOf(chain), 1.0f) << "nor does the mod's own end start one";

	ActivateAll(chain);
	chain.Deactivate(Owner(0));
	chain.StopAll();
	EXPECT_EQ(MixOf(chain), 1.0f) << "one that is under way ends";
}

TEST(PlaybackChain, LeavesWhatItCantSplitAlone) {
	PlaybackChain chain;
	Gain half(0.5f);
	ASSERT_TRUE(chain.Add(Owner(0), half));
	ActivateAll(chain);

	std::array<float, 9> samples{};
	samples.fill(1.0f);
	PlaybackBlock wide = Stereo(1);
	wide.channelCount = 9;
	chain.ProcessMix(samples.data(), SampleFormat::Float32, wide);

	PlaybackBlock noRate = Stereo(1);
	noRate.sampleRate = 0;
	chain.ProcessMix(samples.data(), SampleFormat::Float32, noRate);
	chain.ProcessMix(nullptr, SampleFormat::Float32, Stereo(1));
	EXPECT_TRUE(half.mix.empty() && samples[0] == 1.0f);
}

TEST(PlaybackChain, RefusesMoreThanItHolds) {
	PlaybackChain chain;
	std::vector<Gain> gains(PlaybackChain::kMaxProcessors + 1, Gain(1.0f));
	for (std::uint32_t i = 0; i < PlaybackChain::kMaxProcessors; ++i)
		EXPECT_TRUE(chain.Add(Owner(0), gains[i]));
	EXPECT_FALSE(chain.Add(Owner(0), gains.back()));
}
