#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Framework {
	class IMod;

	// Separate capture streams the tap can feed, each with its own format, latency and audio thread. The tap picks
	// the index; Rocksmith's capture streams map to it by player (0 = player 1, 1 = player 2).
	inline constexpr std::uint32_t kMaxAudioInputs = 2;
	inline constexpr std::uint32_t kMaxInputChannels = 8;

	// What a mod claims to be the tap, since two would run the same processors from two threads.
	inline constexpr std::string_view kInputTapClaim = "audio-input-tap";

	struct CaptureFormat {
		std::uint32_t sampleRate = 0;
		std::uint32_t channelCount = 0;
		std::uint32_t maxFrames = 0; // Largest buffer Process is handed; the chain splits bigger ones.
	};

	// Edits the guitar input before the game's pitch detection sees it. Process runs on the audio thread, so it must
	// not allocate, lock, log, block or throw. One that throws or crashes isn't called again.
	// Every call carries the input index; keep state per input, since one input can be prepared while another runs.
	class IInputProcessor {
	public:
		virtual ~IInputProcessor() = default;

		// Off that input's audio thread, before its first Process call and again whenever its format changes.
		// Allocate here. It may overlap Process for a different input.
		virtual void Prepare(std::uint32_t input, const CaptureFormat& format) = 0;

		// Planar float in [-1, 1], edited in place. `active` is false while the owner isn't Active: pass the audio
		// through with the same delay. Returns whether any sample changed.
		virtual bool Process(std::uint32_t input, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
			bool active) = 0;

		// What the chain calls: Process, for a processor that can also say it failed, as a plugin's can. nullopt counts
		// as a crash.
		virtual std::optional<bool> TryProcess(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
			std::uint32_t frames, bool active) {
			return Process(input, channels, channelCount, frames, active);
		}

		// Constant delay in frames for this input, active or not. Rocksmith calibrates input latency when a stream
		// opens, so it must not change while the stream is open.
		virtual std::uint32_t GetLatencyFrames(std::uint32_t input) const = 0;
	};

	// A processor the audio thread aborted (invalid output, overload or a crash); MainThread faults its owner.
	struct AudioFault {
		const IMod* owner = nullptr;
		std::uint32_t input = 0;
		std::string detail;
	};

	// The chain of input processors. A mod hooking the audio driver (the "tap") feeds it; others only add processors.
	// The chain is fixed when the tap first prepares any input: the audio threads then walk a fixed array with no locks.
	class AudioInputChain {
	public:
		AudioInputChain();
		~AudioInputChain();

		AudioInputChain(const AudioInputChain&) = delete;
		AudioInputChain& operator=(const AudioInputChain&) = delete;

		// MainThread. Lower `order` runs first; ties go by owner Id. Once the tap has prepared, a new processor is
		// logged and refused. Adding one that's already in, as a retried mod does, gives it another chance after a crash.
		bool Add(const IMod* owner, IInputProcessor& processor, int order);

		// Fault or shutdown. Before the tap prepares the owner's processors are dropped; after, they stay in the
		// chain inactive, keeping their latency.
		void RemoveMod(const IMod* owner);

		// Whether there is no processor to feed.
		[[nodiscard]] bool Empty() const;

		// MainThread: which owners are Active, i.e. what each processor's `active` is.
		void PublishActive(const std::function<bool(const IMod*)>& isActive);

		// MainThread: tells `owner`'s processors that it isn't Active, until the next PublishActive.
		void Deactivate(const IMod* owner);

		// Tap side, any thread but that input's audio thread. Opens the input's stream, or re-prepares an open one,
		// and returns its total latency in frames (0 if the index or format is unusable). An open stream keeps its
		// latency: a processor that fails or changes latency is bypassed by a delay of the same length.
		std::uint32_t PrepareTap(std::uint32_t input, const CaptureFormat& format);

		// Tap side, that input's audio thread. Returns whether the buffer changed. It is left alone when it has other
		// channels than the input was prepared for, or while another thread is still in here for that input, both of
		// which a tap taking over from another can bring.
		[[nodiscard]] bool ProcessTap(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
			std::uint32_t frames) noexcept;

		// Tap side: closes the input's stream.
		void ReleaseTap(std::uint32_t input);

		// MainThread: processors aborted since the last call. They stay bypassed until their input's next PrepareTap, and
		// one that crashed until its owner adds it again.
		[[nodiscard]] std::vector<AudioFault> TakeFaults();

		[[nodiscard]] bool TapLive() const; // Any input.
		[[nodiscard]] bool TapLive(std::uint32_t input) const;
		[[nodiscard]] std::uint32_t LatencyFrames(std::uint32_t input) const;

	private:
		struct Impl;
		std::unique_ptr<Impl> impl;
	};

	AudioInputChain& AudioInput();
}
