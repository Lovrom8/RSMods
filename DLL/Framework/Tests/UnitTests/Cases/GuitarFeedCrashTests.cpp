// A processor that crashes on the capture thread has to reach the hook's handler, past the noexcept calls in between.
#if defined(_WIN32)
#include "Framework/GuitarFeed.hpp"

#include <Windows.h>
#include <array>
#include <chrono>

using Framework::GuitarFeed;

namespace {
	class Crasher final : public Framework::IInputProcessor {
	public:
		void Prepare(std::uint32_t, const Framework::CaptureFormat&) override {}

		bool Process(std::uint32_t, float* const*, std::uint32_t, std::uint32_t, bool) noexcept override {
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
			return true;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return 0; }
	};

	bool Crashes(GuitarFeed& feed, std::span<const float> packet, std::span<float, GuitarFeed::kMaxFrames> edited) {
		__try {
			(void)feed.Process(0, 48000, packet, edited);
			return false;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return true;
		}
	}
}

TEST(GuitarFeedCrash, ReachesTheHook) {
	Framework::AudioInputChain chain;
	GuitarFeed feed(chain);
	Crasher crasher;
	chain.Add(nullptr, crasher, 0);

	const std::array<float, 4> packet{};
	std::array<float, GuitarFeed::kMaxFrames> edited{};
	EXPECT_FALSE(Crashes(feed, packet, edited)) << "the chain isn't prepared yet";

	feed.Tick(GuitarFeed::Clock::now());
	EXPECT_TRUE(Crashes(feed, packet, edited));
}
#endif
