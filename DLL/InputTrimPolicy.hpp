#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace InputTrimPolicy {
	constexpr std::uint32_t kNoTrim = 0x7FC00000u;

	inline std::uint32_t ReserveId(std::atomic<std::uint32_t>& sequence) noexcept {
		auto old = sequence.load(std::memory_order_relaxed);
		while (old != (std::numeric_limits<std::uint32_t>::max)()) {
			if (sequence.compare_exchange_weak(old, old + 1, std::memory_order_relaxed))
				return old + 1;
		}
		return 0;
	}

	inline bool Publish(std::atomic<std::uint64_t>& request, std::uint32_t id,
		std::uint32_t bits) noexcept {
		if (!id)
			return false;
		const auto value = (static_cast<std::uint64_t>(id) << 32) | bits;
		auto old = request.load(std::memory_order_acquire);
		while (static_cast<std::uint32_t>(old >> 32) < id)
			if (request.compare_exchange_weak(old, value, std::memory_order_acq_rel,
				std::memory_order_acquire))
				return true;
		return false;
	}

	inline void Acknowledge(std::atomic<std::uint32_t>& acknowledged, std::uint32_t id) noexcept {
		auto old = acknowledged.load(std::memory_order_relaxed);
		while (old < id && !acknowledged.compare_exchange_weak(old, id,
			std::memory_order_release, std::memory_order_relaxed)) {}
	}

	inline void BeginResult(std::atomic<std::uint64_t>& result, std::uint32_t generation) noexcept {
		Publish(result, generation, 0);
	}

	inline bool BindResult(std::atomic<std::uint64_t>& result, std::uint32_t generation,
		std::uint32_t requestId) noexcept {
		if (!generation || !requestId)
			return false;
		auto old = result.load(std::memory_order_acquire);
		while (static_cast<std::uint32_t>(old >> 32) == generation
			&& static_cast<std::uint32_t>(old) < requestId) {
			const auto value = (static_cast<std::uint64_t>(generation) << 32) | requestId;
			if (result.compare_exchange_weak(old, value, std::memory_order_acq_rel,
				std::memory_order_acquire))
				return true;
		}
		return false;
	}

	enum class Status { Unavailable, Pending, Applied, Superseded };

	inline Status RequestStatus(std::uint32_t id, std::uint32_t current,
		std::uint32_t acknowledged, bool available) noexcept {
		if (!id || !available)
			return Status::Unavailable;
		if (current > id)
			return Status::Superseded;
		return current == id && acknowledged == id ? Status::Applied : Status::Pending;
	}

	inline Status ResultStatus(std::uint32_t id, std::uint64_t request,
		std::uint32_t storedBits, std::uint32_t acknowledged, bool available) noexcept {
		const auto current = static_cast<std::uint32_t>(request >> 32);
		const bool sameTrim = static_cast<std::uint32_t>(request) == storedBits;
		const bool republished = id && current > id && sameTrim;
		return RequestStatus(republished ? current : id, current, acknowledged, available);
	}

	inline bool IsPlayerOne(const std::uint32_t* modes, std::uint32_t id) noexcept {
		if (!modes || id >= 10 || modes[id] != 0)
			return false;
		unsigned matches = 0;
		for (unsigned i = 0; i < 10; ++i)
			matches += modes[i] == 0 ? 1u : 0u;
		return matches == 1;
	}

	// Player 1 reads input mode 0 and player 2 mode 2; each must belong to exactly one input.
	inline int PlayerOf(const std::uint32_t* modes, std::uint32_t id) noexcept {
		if (!modes || id >= 10 || (modes[id] != 0 && modes[id] != 2))
			return -1;
		unsigned matches = 0;
		for (unsigned i = 0; i < 10; ++i)
			matches += modes[i] == modes[id] ? 1u : 0u;
		return matches == 1 ? (modes[id] == 0 ? 0 : 1) : -1;
	}

	inline constexpr float kNearClipLevel = 0.96605f;
	inline constexpr float kClipLevel = 1.0f;
	inline constexpr std::uint16_t kMaximumFrames = 4096;

	inline bool IsClippingPeak(float peak) noexcept {
		return peak >= kClipLevel;
	}

	inline bool IsNearClippingPeak(float peak) noexcept {
		return peak >= kNearClipLevel && peak < kClipLevel;
	}

	inline std::uint16_t CapturedFrames(std::uint16_t capacity, std::uint16_t valid,
		std::uint32_t copiedBytes) noexcept {
		if (!capacity || capacity > kMaximumFrames || !valid || valid > capacity
			|| copiedBytes != static_cast<std::uint32_t>(valid) * sizeof(float))
			return 0;
		return valid;
	}

	inline float PacketPeak(const float* samples, std::uint16_t frames) noexcept {
		float peak = 0.0f;
		if (!samples || frames > kMaximumFrames)
			return peak;
		for (std::uint32_t i = 0; i < frames; ++i) {
			const float level = std::fabs(samples[i]);
			if (level > peak)
				peak = level;
		}
		return peak;
	}

	// The tap is the only writer. Readers see the largest packet peak of the current and the
	// previous window, so a peak stays visible for 1.5 to 3 seconds with no reader resetting it.
	inline constexpr std::uint32_t kPeakWindowMilliseconds = 1500;
	struct PeakWindow {
		std::atomic<std::uint32_t> currentBits{};
		std::atomic<std::uint32_t> previousBits{};
		std::atomic<std::uint32_t> startTick{};
	};

	inline void RecordPeak(PeakWindow& window, float peak, std::uint32_t now) noexcept {
		if (!std::isfinite(peak) || peak < 0.0f)
			return;
		const auto start = window.startTick.load(std::memory_order_relaxed);
		if (!start || now - start >= kPeakWindowMilliseconds) {
			const bool adjacent = start && now - start < 2 * kPeakWindowMilliseconds;
			window.previousBits.store(adjacent ? window.currentBits.load(std::memory_order_relaxed) : 0u,
				std::memory_order_relaxed);
			window.currentBits.store(0u, std::memory_order_relaxed);
			window.startTick.store(now ? now : 1u, std::memory_order_release);
		}
		const auto bits = std::bit_cast<std::uint32_t>(peak);
		if (bits > window.currentBits.load(std::memory_order_relaxed))
			window.currentBits.store(bits, std::memory_order_release);
	}

	// Linear peak, 0 when nothing arrived recently.
	inline float HeldPeak(const PeakWindow& window, std::uint32_t now) noexcept {
		const auto start = window.startTick.load(std::memory_order_acquire);
		if (!start || now - start >= 2 * kPeakWindowMilliseconds)
			return 0.0f;
		const auto bits = (std::max)(window.currentBits.load(std::memory_order_acquire),
			window.previousBits.load(std::memory_order_acquire));
		return std::bit_cast<float>(bits);
	}

	template <typename Format>
	inline bool IsMonoFloat(const Format& format) noexcept {
		const auto& subtype = format.SubFormat;
		return format.Format.wFormatTag == 0xFFFE && format.Format.nChannels == 1
			&& format.Format.nSamplesPerSec != 0 && format.Format.nBlockAlign == sizeof(float)
			&& format.Format.wBitsPerSample == 32 && format.Format.cbSize >= 22
			&& format.Samples.wValidBitsPerSample == 32 && format.dwChannelMask == 4
			&& subtype.Data1 == 3 && subtype.Data2 == 0 && subtype.Data3 == 0x10
			&& subtype.Data4[0] == 0x80 && subtype.Data4[1] == 0
			&& subtype.Data4[2] == 0 && subtype.Data4[3] == 0xAA
			&& subtype.Data4[4] == 0 && subtype.Data4[5] == 0x38
			&& subtype.Data4[6] == 0x9B && subtype.Data4[7] == 0x71;
	}

	// +6 dB is the largest trim; anything above it is refused.
	inline constexpr float kMaximumGain = 2.0f;

	inline bool ApplyFresh(float* samples, std::uint16_t capacity, std::uint16_t valid,
		std::uint32_t copiedBytes, float gain) noexcept {
		if (!samples || !valid || valid != capacity || copiedBytes > 0x4000
			|| copiedBytes != static_cast<std::uint32_t>(valid) * sizeof(float)
			|| !std::isfinite(gain) || gain <= 0.0f || gain > kMaximumGain)
			return false;
		for (std::uint32_t i = 0; i < valid; ++i)
			samples[i] *= gain;
		return true;
	}

	// When the capture ring runs dry the game hands the detector the previous packet again. The tap
	// remembers the buffer it last processed, by address, length and three sample bit patterns, and
	// leaves an identical one alone, so no packet is trimmed or counted twice.
	struct PacketSignature {
		const float* samples = nullptr;
		std::uint16_t frames = 0;
		std::uint32_t bits[3]{};
	};

	inline PacketSignature Sign(const float* samples, std::uint16_t frames) noexcept {
		PacketSignature signature{ samples, frames, {} };
		if (!samples || !frames)
			return signature;
		const std::uint32_t at[3] = { 0u, frames / 2u, frames - 1u };
		for (int i = 0; i < 3; ++i)
			std::memcpy(&signature.bits[i], samples + at[i], sizeof(std::uint32_t));
		return signature;
	}

	inline bool IsReissued(const PacketSignature& last, const float* samples, std::uint16_t frames) noexcept {
		if (!samples || !frames || last.samples != samples || last.frames != frames)
			return false;
		const PacketSignature now = Sign(samples, frames);
		return now.bits[0] == last.bits[0] && now.bits[1] == last.bits[1] && now.bits[2] == last.bits[2];
	}
}
