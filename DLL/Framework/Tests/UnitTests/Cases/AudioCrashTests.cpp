// A processor that crashes on an audio thread costs its own mod, not the game and not the other mods' processing.
#if defined(_WIN32)
#include "Framework/Framework.hpp"
#include "Framework/GuitarFeed.hpp"
#include "Framework/PlaybackChain.hpp"
#include "Framework/CrashGuard.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Plugin/include/RSModsSdk.hpp"

#include <Windows.h>
#include <array>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace Framework;
using TestHelpers::NamedMod;

namespace {
	enum class Failure { None, Crash, Throw };

	void Fail(Failure failure) {
		if (failure == Failure::Crash)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (failure == Failure::Throw)
			throw std::runtime_error("thrown on an audio thread");
	}

	// Adds one to the first sample, then fails if it is told to.
	class Guitar final : public IInputProcessor {
	public:
		explicit Guitar(std::uint32_t latency = 0) : latency_(latency) {}

		void Prepare(std::uint32_t, const CaptureFormat&) override { ++prepared; }

		bool Process(std::uint32_t, float* const* channels, std::uint32_t, std::uint32_t, bool) override {
			++calls;
			channels[0][0] += 1.0f;
			Fail(failure);
			return true;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return latency_; }

		Failure failure = Failure::None;
		int prepared = 0;
		int calls = 0;

	private:
		std::uint32_t latency_;
	};

	class Music final : public IPlaybackProcessor {
	public:
		std::optional<bool> ProcessMusic(const PlaybackBlock&, float* const* channels) override { return Run(channels); }
		std::optional<bool> ProcessMix(const PlaybackBlock&, float* const* channels) override { return Run(channels); }

		Failure failure = Failure::None;
		int calls = 0;

	private:
		bool Run(float* const* channels) {
			++calls;
			channels[0][0] += 1.0f;
			Fail(failure);
			return true;
		}
	};

	// Its functions are noexcept, as a plugin's may be, and it crashes on a real write.
	class NoexceptMusic final : public IPlaybackProcessor {
	public:
		std::optional<bool> ProcessMusic(const PlaybackBlock&, float* const*) noexcept override { return WriteNowhere(); }
		std::optional<bool> ProcessMix(const PlaybackBlock&, float* const*) noexcept override { return WriteNowhere(); }

	private:
		bool WriteNowhere() const noexcept {
			volatile int* const nowhere = nowhere_;
			*nowhere = 1;
			return true;
		}

		volatile int* nowhere_ = nullptr;
	};

	class CrashingSdkMusic final : public RSModsSdk::PlaybackProcessor {
	public:
		bool ProcessMusic(const RSPlaybackBlock&, float* const*) override {
			Fail(Failure::Crash);
			return true;
		}
	};

	constexpr CaptureFormat kFormat{ 48000, 1, 64 };

	float FirstSampleAfter(AudioInputChain& chain, std::uint32_t input) {
		std::array<float, 64> block{};
		float* channels[] = { block.data() };
		(void)chain.ProcessTap(input, channels, 1, 64);
		return block[0];
	}

	PlaybackBlock Mono() {
		PlaybackBlock block;
		block.sampleRate = 48000;
		block.channelCount = 1;
		block.frames = 4;
		return block;
	}

	float FirstMusicSampleAfter(PlaybackChain& chain) {
		std::array<float, 4> samples{};
		chain.ProcessMusic(samples.data(), SampleFormat::Float32, Mono());
		return samples[0];
	}

	float FirstMixSampleAfter(PlaybackChain& chain) {
		std::array<float, 4> samples{};
		chain.ProcessMix(samples.data(), SampleFormat::Float32, Mono());
		return samples[0];
	}

	const auto kEveryoneActive = [](const IMod*) { return true; };

	class AudioCrash : public testing::TestWithParam<Failure> {
	protected:
		NamedMod bad{ "Bad" };
		NamedMod good{ "Good" };
	};
}

TEST_P(AudioCrash, CostsTheGuitarOneProcessor) {
	AudioInputChain chain;
	Guitar crasher;
	Guitar other;
	chain.Add(&bad, crasher, 0);
	chain.Add(&good, other, 1);
	chain.PublishActive(kEveryoneActive);
	chain.PrepareTap(0, kFormat);
	chain.PrepareTap(1, kFormat);

	crasher.failure = GetParam();
	(void)FirstSampleAfter(chain, 0);
	EXPECT_EQ(other.calls, 1) << "the processor after it still gets the packet";
	EXPECT_EQ(FirstSampleAfter(chain, 0), 1.0f) << "and the ones that follow, alone";
	EXPECT_EQ(FirstSampleAfter(chain, 1), 1.0f) << "also on the other player's input";
	EXPECT_EQ(crasher.calls, 1) << "the one that crashed isn't called again";

	const auto faults = chain.TakeFaults();
	ASSERT_EQ(faults.size(), 1u);
	EXPECT_EQ(faults[0].owner, &bad);
	EXPECT_NE(faults[0].detail.find("crashed"), std::string::npos);

	chain.ReleaseTap(0);
	chain.PrepareTap(0, kFormat);
	EXPECT_EQ(crasher.prepared, 2) << "a stream that opens again leaves it out too";
	EXPECT_EQ(FirstSampleAfter(chain, 0), 1.0f);
}

TEST_P(AudioCrash, KeepsTheGuitarsDelay) {
	AudioInputChain chain;
	Guitar crasher(2);
	chain.Add(&bad, crasher, 0);
	chain.PublishActive(kEveryoneActive);
	chain.PrepareTap(0, kFormat);
	crasher.failure = GetParam();
	(void)FirstSampleAfter(chain, 0);

	std::array<float, 4> block{ 0.5f };
	float* channels[] = { block.data() };
	(void)chain.ProcessTap(0, channels, 1, 4);
	EXPECT_EQ(block[0], 0.0f);
	EXPECT_EQ(block[2], 0.5f) << "the game calibrated its latency with the delay in it";
}

TEST_P(AudioCrash, GuitarProcessorRunsAgainOnceItsModAddsItAgain) {
	AudioInputChain chain;
	Guitar crasher;
	chain.Add(&bad, crasher, 0);
	chain.PublishActive(kEveryoneActive);
	chain.PrepareTap(0, kFormat);
	crasher.failure = GetParam();
	(void)FirstSampleAfter(chain, 0);

	crasher.failure = Failure::None;
	chain.Add(&bad, crasher, 0);
	chain.PrepareTap(0, kFormat);
	EXPECT_EQ(FirstSampleAfter(chain, 0), 1.0f);
}

TEST_P(AudioCrash, LeavesTheGuitarFeedOpenAndClosable) {
	AudioInputChain chain;
	GuitarFeed feed(chain);
	Guitar crasher;
	Guitar other;
	chain.Add(&bad, crasher, 0);
	chain.Add(&good, other, 1);
	chain.PublishActive(kEveryoneActive);
	crasher.failure = GetParam();

	const std::array<float, 4> packet{};
	std::array<float, GuitarFeed::kMaxFrames> edited{};
	EXPECT_FALSE(feed.Process(0, 48000, packet, edited)) << "the chain isn't prepared yet";
	feed.Tick(GuitarFeed::Clock::now());
	(void)feed.Process(0, 48000, packet, edited);

	EXPECT_TRUE(feed.Process(0, 48000, packet, edited));
	EXPECT_EQ(edited[0], 1.0f);
	feed.Stop();
	EXPECT_FALSE(chain.TapLive(0));
}

TEST_P(AudioCrash, CostsThePlaybackOneProcessor) {
	PlaybackChain chain;
	Music crasher;
	Music other;
	ASSERT_TRUE(chain.Add(&good, other) && chain.Add(&bad, crasher));
	chain.PublishActive(kEveryoneActive);

	crasher.failure = GetParam();
	EXPECT_EQ(FirstMusicSampleAfter(chain), 0.0f) << "the game plays its own block, not a half edited one";
	EXPECT_EQ(FirstMusicSampleAfter(chain), 1.0f) << "the other processor goes on";
	EXPECT_EQ(FirstMixSampleAfter(chain), 1.0f) << "in the mix too";
	EXPECT_EQ(crasher.calls, 1);

	EXPECT_EQ(chain.TakeCrashed(), std::vector<const IMod*>{ &bad });
	EXPECT_TRUE(chain.TakeCrashed().empty()) << "reported once";

	crasher.failure = Failure::None;
	ASSERT_TRUE(chain.Add(&bad, crasher));
	EXPECT_EQ(FirstMusicSampleAfter(chain), 2.0f) << "a mod that adds it again gets another chance";
}

TEST(AudioCrashInNoexcept, IsCaughtToo) {
	const NamedMod bad{ "Bad" };
	const NamedMod good{ "Good" };
	PlaybackChain chain;
	NoexceptMusic crasher;
	Music other;
	ASSERT_TRUE(chain.Add(&bad, crasher) && chain.Add(&good, other));
	chain.PublishActive(kEveryoneActive);

	(void)FirstMusicSampleAfter(chain);
	EXPECT_EQ(FirstMusicSampleAfter(chain), 1.0f);
	EXPECT_EQ(chain.TakeCrashed(), std::vector<const IMod*>{ &bad });
}

// The SDK catches what a processor throws. A crash still has to reach the host's guard.
TEST(AudioCrashInSdk, ReachesTheGuard) {
	CrashingSdkMusic crasher;
	auto* self = static_cast<RSModsSdk::PlaybackProcessor*>(&crasher);
	const RSPlaybackProcessor table = RSModsSdk::Detail::PlaybackTable(crasher);
	const RSPlaybackBlock block{};
	EXPECT_FALSE(RanWithoutCrash([&] { (void)table.music(self, &block, nullptr); }));
}

INSTANTIATE_TEST_SUITE_P(EitherWay, AudioCrash, testing::Values(Failure::Crash, Failure::Throw),
	[](const auto& info) { return info.param == Failure::Crash ? "Crash" : "Throw"; });

namespace {
	class MusicMod final : public IMod {
	public:
		MusicMod(std::string id, Music& music) : id_(std::move(id)), music_(music) {}

		std::string_view Id() const override { return id_; }
		bool IsEnabled(const ModContext&) const override { return true; }
		void OnInitialize(ModContext&) override { Playback().Add(this, music_); }

	private:
		std::string id_;
		Music& music_;
	};

	std::optional<ModStatusKind> StatusOf(const ModRegistry& registry, std::string_view id) {
		for (const ModStatus& status : registry.StatusSnapshot()) {
			if (status.id == id)
				return status.kind;
		}
		return std::nullopt;
	}
}

// The registry reads the process-wide Playback().
TEST(PlaybackCrashIsolated, FaultsOnlyTheModThatCrashed) {
	static Music crasher;
	static Music other;
	ModRegistry registry;
	registry.Register(std::make_unique<MusicMod>("Bad", crasher));
	registry.Register(std::make_unique<MusicMod>("Good", other));
	registry.DispatchInitialize();
	registry.Tick(GamePhase::Menu);

	crasher.failure = Failure::Crash;
	(void)FirstMusicSampleAfter(Playback());
	registry.Tick(GamePhase::Menu);
	EXPECT_EQ(StatusOf(registry, "Bad"), ModStatusKind::Faulted);
	EXPECT_EQ(StatusOf(registry, "Good"), ModStatusKind::Active);

	crasher.failure = Failure::None;
	registry.RequestRetryFaulted();
	registry.Tick(GamePhase::Menu);
	EXPECT_EQ(StatusOf(registry, "Bad"), ModStatusKind::Active);
	EXPECT_EQ(FirstMusicSampleAfter(Playback()), 2.0f);
	registry.Shutdown();
}
#endif
