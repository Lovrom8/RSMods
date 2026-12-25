#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace Framework {
	class IMod;

	// The largest block a processor is handed; the chain splits longer buffers.
	inline constexpr std::uint32_t kMaxPlaybackFrames = 1024;
	inline constexpr std::uint32_t kMaxPlaybackChannels = 8;

	enum class SampleFormat { Float32, Int16, Int32 };

	struct PlaybackBlock {
		std::uint32_t sampleRate = 0;
		std::uint32_t channelCount = 0;
		std::uint32_t frames = 0;
		// The music only; zero in the mix.
		std::uint32_t stream = 0;
		std::uint32_t position = 0;
		std::uint32_t length = 0;
		// Windows' SPEAKER_ bits, one per channel; 0 when they aren't known.
		std::uint32_t channelMask = 0;
		// Set by the chain for each processor: false during its fade-out.
		bool active = true;
	};

	// Edits what the game plays. The music and the mix come from two audio threads, neither of which may allocate,
	// lock, log or throw; one that throws or crashes isn't called again. Samples are planar float, edited in place; each
	// returns whether any changed, or nullopt when it failed, which counts as a crash.
	class IPlaybackProcessor {
	public:
		virtual ~IPlaybackProcessor() = default;

		virtual std::optional<bool> ProcessMusic(const PlaybackBlock& block, float* const* channels) = 0;
		virtual std::optional<bool> ProcessMix(const PlaybackBlock& block, float* const* channels) = 0;

		// MainThread. How much longer it runs once its owner isn't Active, to take its change of the sound back smoothly.
		virtual std::chrono::milliseconds FadeOut() const { return {}; }
	};

	// The processors on the game's playback. The audio threads run from startup on, so a processor is only ever
	// appended, and one whose owner isn't Active is skipped rather than removed.
	class PlaybackChain {
	public:
		using Clock = std::chrono::steady_clock;

		static constexpr std::uint32_t kMaxProcessors = 16;

		// `now` is for tests. The audio threads call it too.
		explicit PlaybackChain(Clock::time_point (*now)() = [] { return Clock::now(); }) : now_(now) {}

		// MainThread. `processor` must live as long as the game. False when the chain is full. Adding one that is
		// already in, as a retried mod does, gives it another chance after a crash.
		bool Add(const IMod* owner, IPlaybackProcessor& processor);

		// MainThread: which owners are Active.
		void PublishActive(const std::function<bool(const IMod*)>& isActive);

		// MainThread: `owner` isn't Active, until the next PublishActive. Its processors are skipped once they have faded
		// out. One may still be running.
		void Deactivate(const IMod* owner);

		// MainThread: skips `owner`'s processors at once, without a fade-out, until the next PublishActive.
		void Stop(const IMod* owner);
		void StopAll();

		// MainThread: whose processors crashed since the last call. They stay skipped until their owner adds them again.
		[[nodiscard]] std::vector<const IMod*> TakeCrashed();

		// Wwise's render thread. `samples` is interleaved. A buffer with more channels than the chain takes, or with
		// no sample rate, is left alone.
		void ProcessMusic(void* samples, SampleFormat format, const PlaybackBlock& buffer) noexcept;

		// The audio device's thread.
		void ProcessMix(void* samples, SampleFormat format, const PlaybackBlock& buffer) noexcept;

	private:
		using Step = std::optional<bool> (IPlaybackProcessor::*)(const PlaybackBlock&, float* const*);

		struct Slot {
			const IMod* owner = nullptr;
			IPlaybackProcessor* processor = nullptr;
			std::atomic<bool> active{ false };
			// When the fade-out ends, while the owner isn't Active.
			std::atomic<Clock::time_point> fadesUntil{ Clock::time_point::min() };
			std::atomic<bool> crashed{ false };
			std::atomic<bool> crashUnreported{ false };
		};

		// One audio thread's planar copy of the block it is on.
		using Planar = std::array<std::array<float, kMaxPlaybackFrames>, kMaxPlaybackChannels>;

		enum class Use { Skipped, Active, FadingOut };

		void SetActive(Slot& slot, bool active) const;
		static void Stop(Slot& slot);
		Use UseOf(const Slot& slot) const noexcept;
		bool AnyInUse() const noexcept;
		bool RunAll(Step step, const PlaybackBlock& block, float* const* channels) noexcept;
		void Process(Step step, Planar& planar, void* samples, SampleFormat format, const PlaybackBlock& buffer) noexcept;

		Clock::time_point (*now_)();
		std::array<Slot, kMaxProcessors> slots_;
		std::atomic<std::uint32_t> count_{ 0 };
		Planar music_{};
		Planar mix_{};
	};

	PlaybackChain& Playback();
}
