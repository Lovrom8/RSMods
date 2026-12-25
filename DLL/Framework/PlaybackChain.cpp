#include "PlaybackChain.hpp"
#include "CrashGuard.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace Framework {
	namespace {
		template <typename Sample>
		float ToFloat(Sample sample) {
			if constexpr (std::is_floating_point_v<Sample>)
				return std::isfinite(sample) ? sample : 0.0f;
			else
				return static_cast<float>(sample / -static_cast<double>(std::numeric_limits<Sample>::min()));
		}

		// The inverse of ToFloat, so an Int16 buffer a processor didn't change comes back bit for bit.
		template <typename Sample>
		Sample FromFloat(float value) {
			if (!std::isfinite(value))
				return Sample{};

			if constexpr (std::is_floating_point_v<Sample>)
				return value;
			else {
				constexpr double lowest = std::numeric_limits<Sample>::min();
				constexpr double highest = std::numeric_limits<Sample>::max();
				return static_cast<Sample>(std::llround(std::clamp(value * -lowest, lowest, highest)));
			}
		}

		template <typename Sample>
		void Split(const Sample* interleaved, float* const* channels, std::uint32_t channelCount, std::uint32_t frames) {
			for (std::uint32_t frame = 0; frame < frames; ++frame) {
				for (std::uint32_t channel = 0; channel < channelCount; ++channel)
					channels[channel][frame] = ToFloat(interleaved[frame * channelCount + channel]);
			}
		}

		template <typename Sample>
		void Join(float* const* channels, Sample* interleaved, std::uint32_t channelCount, std::uint32_t frames) {
			for (std::uint32_t frame = 0; frame < frames; ++frame) {
				for (std::uint32_t channel = 0; channel < channelCount; ++channel)
					interleaved[frame * channelCount + channel] = FromFloat<Sample>(channels[channel][frame]);
			}
		}

		// Calls `body` with `samples` as a pointer to the format's sample type.
		template <typename Body>
		void WithSamples(void* samples, SampleFormat format, Body body) {
			switch (format) {
			case SampleFormat::Float32:
				body(static_cast<float*>(samples));
				break;
			case SampleFormat::Int16:
				body(static_cast<std::int16_t*>(samples));
				break;
			case SampleFormat::Int32:
				body(static_cast<std::int32_t*>(samples));
				break;
			}
		}
	}

	bool PlaybackChain::Add(const IMod* owner, IPlaybackProcessor& processor) {
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i) {
			if (slots_[i].processor != &processor)
				continue;

			slots_[i].crashed.store(false, std::memory_order_release);
			return true;
		}
		if (count == kMaxProcessors)
			return false;

		slots_[count].owner = owner;
		slots_[count].processor = &processor;
		count_.store(count + 1, std::memory_order_release);
		return true;
	}

	void PlaybackChain::PublishActive(const std::function<bool(const IMod*)>& isActive) {
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i)
			SetActive(slots_[i], isActive(slots_[i].owner));
	}

	void PlaybackChain::Deactivate(const IMod* owner) {
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i) {
			if (slots_[i].owner == owner)
				SetActive(slots_[i], false);
		}
	}

	void PlaybackChain::Stop(const IMod* owner) {
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i) {
			if (slots_[i].owner == owner)
				Stop(slots_[i]);
		}
	}

	void PlaybackChain::StopAll() {
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i)
			Stop(slots_[i]);
	}

	void PlaybackChain::Stop(Slot& slot) {
		slot.fadesUntil.store(Clock::time_point::min(), std::memory_order_release);
		slot.active.store(false, std::memory_order_release);
	}

	// The end of the fade-out goes out first, so an audio thread that sees the owner gone sees that too.
	void PlaybackChain::SetActive(Slot& slot, bool active) const {
		const bool stops = !active && slot.active.load(std::memory_order_relaxed);
		if (stops)
			slot.fadesUntil.store(now_() + slot.processor->FadeOut(), std::memory_order_release);

		slot.active.store(active, std::memory_order_release);
	}

	std::vector<const IMod*> PlaybackChain::TakeCrashed() {
		std::vector<const IMod*> owners;
		const std::uint32_t count = count_.load(std::memory_order_relaxed);
		for (std::uint32_t i = 0; i < count; ++i) {
			if (slots_[i].crashUnreported.exchange(false, std::memory_order_acquire))
				owners.push_back(slots_[i].owner);
		}
		return owners;
	}

	void PlaybackChain::ProcessMusic(void* samples, SampleFormat format, const PlaybackBlock& buffer) noexcept {
		Process(&IPlaybackProcessor::ProcessMusic, music_, samples, format, buffer);
	}

	void PlaybackChain::ProcessMix(void* samples, SampleFormat format, const PlaybackBlock& buffer) noexcept {
		Process(&IPlaybackProcessor::ProcessMix, mix_, samples, format, buffer);
	}

	PlaybackChain::Use PlaybackChain::UseOf(const Slot& slot) const noexcept {
		if (slot.crashed.load(std::memory_order_acquire))
			return Use::Skipped;
		if (slot.active.load(std::memory_order_acquire))
			return Use::Active;

		return now_() < slot.fadesUntil.load(std::memory_order_acquire) ? Use::FadingOut : Use::Skipped;
	}

	bool PlaybackChain::AnyInUse() const noexcept {
		const std::uint32_t count = count_.load(std::memory_order_acquire);
		return std::any_of(slots_.begin(), slots_.begin() + count, [this](const Slot& slot) {
			return UseOf(slot) != Use::Skipped;
		});
	}

	bool PlaybackChain::RunAll(Step step, const PlaybackBlock& block, float* const* channels) noexcept {
		bool changed = false;
		const std::uint32_t count = count_.load(std::memory_order_acquire);
		for (std::uint32_t i = 0; i < count; ++i) {
			Slot& slot = slots_[i];
			const Use use = UseOf(slot);
			if (use == Use::Skipped)
				continue;

			PlaybackBlock its = block;
			its.active = use == Use::Active;
			std::optional<bool> edited;
			const bool ran = RanWithoutCrash([&] { edited = (slot.processor->*step)(its, channels); }) && edited;
			if (!ran) {
				slot.crashed.store(true, std::memory_order_release);
				slot.crashUnreported.store(true, std::memory_order_release);

				// The block may be half edited, so the game plays its own.
				return false;
			}
			changed |= *edited;
		}
		return changed;
	}

	void PlaybackChain::Process(Step step, Planar& planar, void* samples, SampleFormat format,
		const PlaybackBlock& buffer) noexcept {
		const bool usable = samples && buffer.sampleRate != 0 && buffer.channelCount != 0
			&& buffer.channelCount <= kMaxPlaybackChannels;
		if (!usable || !AnyInUse())
			return;

		std::array<float*, kMaxPlaybackChannels> channels{};
		for (std::uint32_t channel = 0; channel < buffer.channelCount; ++channel)
			channels[channel] = planar[channel].data();

		WithSamples(samples, format, [&](auto* interleaved) {
			PlaybackBlock block = buffer;
			for (std::uint32_t done = 0; done < buffer.frames; done += block.frames) {
				block.frames = std::min(buffer.frames - done, kMaxPlaybackFrames);
				if (buffer.length != 0)
					block.position = buffer.position + done;

				auto* start = interleaved + static_cast<std::size_t>(done) * buffer.channelCount;
				Split(start, channels.data(), block.channelCount, block.frames);
				if (RunAll(step, block, channels.data()))
					Join(channels.data(), start, block.channelCount, block.frames);
			}
		});
	}

	PlaybackChain& Playback() {
		static PlaybackChain chain;
		return chain;
	}
}
