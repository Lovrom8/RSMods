#include "../../InputTrimPolicy.hpp"

#include <array>
#include <cassert>
#include <limits>

struct TestFormat {
	struct { std::uint16_t wFormatTag, nChannels; std::uint32_t nSamplesPerSec;
		std::uint16_t nBlockAlign, wBitsPerSample, cbSize; } Format;
	struct { std::uint16_t wValidBitsPerSample; } Samples;
	std::uint32_t dwChannelMask;
	struct { std::uint32_t Data1; std::uint16_t Data2, Data3; std::uint8_t Data4[8]; } SubFormat;
};

int main() {
	std::array<std::uint32_t, 10> modes{ 1, 0, 2, 5, 5, 5, 5, 5, 5, 5 };
	assert(InputTrimPolicy::IsPlayerOne(modes.data(), 1));
	assert(!InputTrimPolicy::IsPlayerOne(modes.data(), 2));
	assert(!InputTrimPolicy::IsPlayerOne(modes.data(), 10));
	modes[3] = 0;
	assert(!InputTrimPolicy::IsPlayerOne(modes.data(), 1));
	TestFormat format{ { 0xFFFE, 1, 44100, 4, 32, 22 }, { 32 }, 4,
		{ 3, 0, 0x10, { 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 } } };
	assert(InputTrimPolicy::IsMonoFloat(format));
	format.Format.nSamplesPerSec = 48000;
	assert(InputTrimPolicy::IsMonoFloat(format));
	format.Format.nChannels = 2;
	assert(!InputTrimPolicy::IsMonoFloat(format));
	format.Format.nChannels = 1;
	format.SubFormat.Data1 = 1;
	assert(!InputTrimPolicy::IsMonoFloat(format));
	format.SubFormat.Data1 = 3;
	format.Format.nSamplesPerSec = 0;
	assert(!InputTrimPolicy::IsMonoFloat(format));

	std::atomic<std::uint32_t> sequence{};
	std::atomic<std::uint64_t> request{};
	std::atomic<std::uint32_t> acknowledged{};
	const auto older = InputTrimPolicy::ReserveId(sequence);
	const auto newer = InputTrimPolicy::ReserveId(sequence);
	assert(InputTrimPolicy::Publish(request, newer, 42));
	assert(!InputTrimPolicy::Publish(request, older, 21));
	assert(static_cast<std::uint32_t>(request.load() >> 32) == newer);
	assert(static_cast<std::uint32_t>(request.load()) == 42);
	using InputTrimPolicy::RequestStatus;
	using InputTrimPolicy::Status;
	assert(RequestStatus(older, newer, 0, true) == Status::Superseded);
	assert(RequestStatus(newer, newer, 0, true) == Status::Pending);
	InputTrimPolicy::Acknowledge(acknowledged, newer);
	InputTrimPolicy::Acknowledge(acknowledged, older);
	assert(RequestStatus(newer, newer, acknowledged.load(), true) == Status::Applied);
	assert(RequestStatus(newer, newer, acknowledged.load(), false) == Status::Unavailable);
	std::atomic<std::uint64_t> result{};
	InputTrimPolicy::BeginResult(result, 10);
	assert(InputTrimPolicy::BindResult(result, 10, 11));
	InputTrimPolicy::BeginResult(result, 12);
	assert(static_cast<std::uint32_t>(result.load()) == 0);
	assert(!InputTrimPolicy::BindResult(result, 10, 13));
	assert(RequestStatus(static_cast<std::uint32_t>(result.load()), 13, 13, true)
		== Status::Unavailable);
	assert(InputTrimPolicy::BindResult(result, 12, 14));
	assert(static_cast<std::uint32_t>(result.load()) == 14);
	const auto storedBits = std::bit_cast<std::uint32_t>(-2.62424f);
	const auto sameTrimRequest = (15ull << 32) | storedBits;
	assert(InputTrimPolicy::ResultStatus(14, sameTrimRequest, storedBits, 15, true)
		== Status::Applied);
	assert(InputTrimPolicy::ResultStatus(14, sameTrimRequest, storedBits, 14, true)
		== Status::Pending);
	const auto replacedTrimRequest = (16ull << 32) | std::bit_cast<std::uint32_t>(-3.0f);
	assert(InputTrimPolicy::ResultStatus(14, replacedTrimRequest, storedBits, 16, true)
		== Status::Superseded);
	InputTrimPolicy::BeginResult(result, 17);
	assert(InputTrimPolicy::ResultStatus(static_cast<std::uint32_t>(result.load()),
		sameTrimRequest, storedBits, 15, true) == Status::Unavailable);
	assert(!InputTrimPolicy::BindResult(result, 12, 18));
	assert(InputTrimPolicy::ResultStatus(14, sameTrimRequest, storedBits, 15, false)
		== Status::Unavailable);

	sequence.store((std::numeric_limits<std::uint32_t>::max)());
	assert(InputTrimPolicy::ReserveId(sequence) == 0);

	std::array<float, 4> samples{ 1.0f, -0.5f, 0.25f, 9.0f };
	assert(InputTrimPolicy::ApplyFresh(samples.data(), 3, 3, 12, 0.5f));
	assert(samples[0] == 0.5f && samples[1] == -0.25f && samples[2] == 0.125f);
	assert(samples[3] == 9.0f);
	const auto before = samples;
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 3, 0, 12, 0.5f));
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 3, 2, 8, 0.5f));
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 3, 3, 8, 0.5f));
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 5000, 5000, 20000, 0.5f));
	assert(!InputTrimPolicy::ApplyFresh(nullptr, 3, 3, 12, 0.5f));
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 3, 3, 12,
		std::numeric_limits<float>::quiet_NaN()));
	assert(samples == before);
	assert(InputTrimPolicy::ApplyFresh(samples.data(), 3, 3, 12, 1.99526f));
	assert(!InputTrimPolicy::ApplyFresh(samples.data(), 3, 3, 12, 2.5f));

	std::array<std::uint32_t, 10> players{ 5, 2, 0, 5, 5, 5, 5, 5, 5, 5 };
	assert(InputTrimPolicy::PlayerOf(players.data(), 2) == 0);
	assert(InputTrimPolicy::PlayerOf(players.data(), 1) == 1);
	assert(InputTrimPolicy::PlayerOf(players.data(), 0) == -1);
	assert(InputTrimPolicy::PlayerOf(players.data(), 10) == -1);
	players[5] = 2;
	assert(InputTrimPolicy::PlayerOf(players.data(), 1) == -1);

	assert(InputTrimPolicy::CapturedFrames(4, 4, 16) == 4);
	assert(InputTrimPolicy::CapturedFrames(4, 2, 8) == 2);
	assert(InputTrimPolicy::CapturedFrames(4, 2, 16) == 0);
	assert(InputTrimPolicy::CapturedFrames(4, 5, 20) == 0);
	assert(InputTrimPolicy::CapturedFrames(4097, 4097, 16388) == 0);
	std::array<float, 4> staleTail{ 0.2f, -0.3f, 0.4f, 1.0f };
	const auto validFrames = InputTrimPolicy::CapturedFrames(4, 3, 12);
	assert(InputTrimPolicy::PacketPeak(staleTail.data(), validFrames)
		< InputTrimPolicy::kNearClipLevel);
	assert(InputTrimPolicy::PacketPeak(staleTail.data(), 4)
		>= InputTrimPolicy::kClipLevel);
	std::array<float, 4> loud{ 0.2f, -0.97f, 0.5f, std::numeric_limits<float>::quiet_NaN() };
	assert(InputTrimPolicy::PacketPeak(loud.data(), 4) == 0.97f);
	assert(InputTrimPolicy::IsNearClippingPeak(InputTrimPolicy::PacketPeak(loud.data(), 4)));
	assert(!InputTrimPolicy::IsClippingPeak(InputTrimPolicy::PacketPeak(loud.data(), 4)));
	loud[1] = -1.0f;
	assert(InputTrimPolicy::IsClippingPeak(InputTrimPolicy::PacketPeak(loud.data(), 4)));
	assert(!InputTrimPolicy::IsNearClippingPeak(InputTrimPolicy::PacketPeak(loud.data(), 4)));
	loud[1] = -0.96f;
	assert(!InputTrimPolicy::IsNearClippingPeak(InputTrimPolicy::PacketPeak(loud.data(), 4)));
	assert(InputTrimPolicy::PacketPeak(nullptr, 4) == 0.0f);

	InputTrimPolicy::PeakWindow window{};
	assert(InputTrimPolicy::HeldPeak(window, 1000) == 0.0f);
	InputTrimPolicy::RecordPeak(window, 0.5f, 1000);
	InputTrimPolicy::RecordPeak(window, 0.25f, 1100);
	assert(InputTrimPolicy::HeldPeak(window, 1200) == 0.5f);
	InputTrimPolicy::RecordPeak(window, 0.1f, 2600);
	assert(InputTrimPolicy::HeldPeak(window, 2700) == 0.5f);
	InputTrimPolicy::RecordPeak(window, 0.1f, 4200);
	assert(InputTrimPolicy::HeldPeak(window, 4300) == 0.1f);
	assert(InputTrimPolicy::HeldPeak(window, 9000) == 0.0f);

	std::array<float, 8> packet{ 0.1f, -0.2f, 0.3f, -0.4f, 0.5f, -0.6f, 0.7f, -0.8f };
	auto signature = InputTrimPolicy::Sign(packet.data(), 8);
	assert(InputTrimPolicy::IsReissued(signature, packet.data(), 8));
	assert(!InputTrimPolicy::IsReissued(signature, packet.data(), 7));
	assert(!InputTrimPolicy::IsReissued(signature, packet.data() + 1, 7));
	packet[4] = 0.55f;
	assert(!InputTrimPolicy::IsReissued(signature, packet.data(), 8));
	assert(!InputTrimPolicy::IsReissued(InputTrimPolicy::PacketSignature{}, nullptr, 0));
	// A trimmed packet signed after the trim is recognised when it comes back unchanged.
	InputTrimPolicy::ApplyFresh(packet.data(), 8, 8, 32, 0.5f);
	signature = InputTrimPolicy::Sign(packet.data(), 8);
	assert(InputTrimPolicy::IsReissued(signature, packet.data(), 8));
}
