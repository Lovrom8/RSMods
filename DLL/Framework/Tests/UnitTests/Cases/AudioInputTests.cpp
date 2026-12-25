#include "Framework/AudioInput.hpp"
#include "Framework/IMod.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Framework::AudioInputChain;
using Framework::CaptureFormat;
using Framework::IInputProcessor;
using Framework::IMod;
using TestHelpers::NamedMod;

namespace {
	// Records each call into a shared log, so tests can see the chain's order.
	class Recorder : public IInputProcessor {
	public:
		Recorder(std::string name, std::vector<std::string>& log, std::uint32_t latency = 0, bool failPrepare = false)
			: name(std::move(name)), log(log), latency(latency), failPrepare(failPrepare) {}

		void Prepare(std::uint32_t input, const CaptureFormat& format) override {
			if (failPrepare) throw std::runtime_error("no");
			prepared = format;
			preparedInput = input;
			++prepareCount;
		}

		bool Process(std::uint32_t input, float* const* channels, std::uint32_t, std::uint32_t, bool active) noexcept override {
			log.push_back(name + (active ? "+" : "-") + (input ? std::to_string(input) : ""));
			if (active) channels[0][0] += 1.0f;
			return active;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t input) const override {
			if (failLatency) throw std::runtime_error("no latency");
			return latency + input * extraPerInput;
		}

		std::string name;
		std::vector<std::string>& log;
		std::uint32_t latency;
		bool failPrepare;
		bool failLatency = false;
		std::uint32_t extraPerInput = 0;
		CaptureFormat prepared{};
		std::uint32_t preparedInput = 99;
		int prepareCount = 0;
	};

	// Holds Process on one input until opened, so tests can see what waits for an in-flight block.
	class Gate : public IInputProcessor {
	public:
		explicit Gate(std::uint32_t blockedInput) : blockedInput(blockedInput) {}

		void Prepare(std::uint32_t input, const CaptureFormat&) override { ++prepareCount[input]; }

		bool Process(std::uint32_t input, float* const*, std::uint32_t, std::uint32_t, bool) noexcept override {
			if (input != blockedInput) return false;
			entered = true;
			while (!open) std::this_thread::yield();
			return false;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return 0; }

		std::uint32_t blockedInput;
		std::atomic<bool> entered{ false };
		std::atomic<bool> open{ false };
		std::atomic<int> prepareCount[Framework::kMaxAudioInputs]{};
	};

	// Passes audio through unchanged, reporting whatever latency it's told to. Can fail its prepare, poison its
	// output or take too long.
	class Tunable : public IInputProcessor {
	public:
		explicit Tunable(std::uint32_t latency) : latency(latency) {}

		void Prepare(std::uint32_t, const CaptureFormat&) override {
			if (failPrepare) throw std::runtime_error("no");
		}

		bool Process(std::uint32_t, float* const* channels, std::uint32_t, std::uint32_t frames, bool) noexcept override {
			++processCount;
			frameSizes.push_back(frames);
			if (writeNaN) channels[0][0] = std::numeric_limits<float>::quiet_NaN();
			const auto until = std::chrono::steady_clock::now() + spin;
			while (std::chrono::steady_clock::now() < until) {}
			return writeNaN;
		}

		std::uint32_t GetLatencyFrames(std::uint32_t) const override { return latency; }

		std::uint32_t latency;
		bool failPrepare = false;
		bool writeNaN = false;
		std::chrono::steady_clock::duration spin{};
		int processCount = 0;
		std::vector<std::uint32_t> frameSizes;
	};

	std::vector<float> Impulse(size_t frames) {
		std::vector<float> block(frames, 0.0f);
		block[0] = 1.0f;
		return block;
	}

	// Where the impulse ended up, or -1.
	int ImpulseAt(const std::vector<float>& block) {
		for (size_t i = 0; i < block.size(); ++i)
			if (block[i] == 1.0f) return static_cast<int>(i);
		return -1;
	}

	const CaptureFormat kFormat{ 48000, 1, 480 };

	// One mono block through the chain.
	bool Tap(AudioInputChain& chain, std::uint32_t input, float* samples, std::uint32_t frames) {
		float* channels[] = { samples };
		return chain.ProcessTap(input, channels, 1, frames);
	}

	auto AllActive = [](const IMod*) { return true; };

	// The owners every case registers its processors under, the chain under test and the log its Recorders share.
	// The chain is declared after the owners, so it goes before them.
	class AudioInput : public testing::Test {
	protected:
		NamedMod modA{ "ModA" };
		NamedMod modB{ "ModB" };
		NamedMod modC{ "ModC" };
		std::vector<std::string> log;
		AudioInputChain chain;
	};

}

// Order: lower first, ties by owner Id, regardless of registration order.
TEST_F(AudioInput, Order) {
	Recorder b("b", log), a("a", log), c("c", log);
	chain.Add(&modB, b, 10);
	chain.Add(&modA, a, 10);
	chain.Add(&modC, c, 5);
	chain.PublishActive(AllActive);

	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE(log.empty() && !chain.TapLive()) << "nothing runs before the tap prepares";

	chain.PrepareTap(0, kFormat);
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "c+", "a+", "b+" })) << "runs in order, ties by owner Id";
	EXPECT_TRUE(sample == 3.0f) << "each processor edits the same buffer";
	EXPECT_TRUE(a.prepared.sampleRate == 48000 && a.prepared.maxFrames == 480) << "prepare sees the tap's format";
}

// Latency is the sum, and stays fixed while owners come and go.
TEST_F(AudioInput, LatencyIsTheSum) {
	Recorder a("a", log, 480), b("b", log, 64);
	chain.Add(&modA, a, 0);
	chain.Add(&modB, b, 1);
	chain.PublishActive(AllActive);

	EXPECT_TRUE(chain.PrepareTap(0, kFormat) == 544 && chain.LatencyFrames(0) == 544) << "PrepareTap returns total latency";

	chain.PublishActive([&](const IMod* m) { return m == &modB; });
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "a-", "b+" })) << "inactive owner still runs, told it's inactive";
	EXPECT_TRUE(chain.LatencyFrames(0) == 544) << "latency unchanged by deactivation";
}

// The chain is fixed at the first PrepareTap.
TEST_F(AudioInput, ChainFixedAtFirstPrepare) {
	Recorder a("a", log), late("late", log);
	chain.Add(&modA, a, 0);
	chain.PrepareTap(0, kFormat);
	chain.Add(&modB, late, 0);
	chain.PublishActive(AllActive);

	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "a+" })) << "a processor added after the tap started is ignored";
}

// Removal before and after the chain is fixed.
TEST_F(AudioInput, Removal) {
	Recorder a("a", log, 10), b("b", log, 20);
	chain.Add(&modA, a, 0);
	chain.Add(&modB, b, 1);
	chain.RemoveMod(&modA);
	chain.PublishActive(AllActive);
	EXPECT_TRUE(chain.PrepareTap(0, kFormat) == 20) << "removed before the tap starts: dropped";

	chain.RemoveMod(&modB);
	chain.PublishActive(AllActive);
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "b-" })) << "removed after: stays in, inactive even when reported active";
	EXPECT_TRUE(chain.LatencyFrames(0) == 20) << "removed after: latency kept";

	// A retried mod re-runs OnInitialize and adds the same processor again.
	chain.Add(&modB, b, 1);
	chain.PublishActive(AllActive);
	log.clear();
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "b+" })) << "re-adding the same processor after removal reactivates it";
}

// Re-adding before the tap starts doesn't duplicate.
TEST_F(AudioInput, ReAddingDoesNotDuplicate) {
	Recorder a("a", log);
	chain.Add(&modA, a, 0);
	chain.Add(&modA, a, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, kFormat);
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE(log.size() == 1) << "same processor added twice runs once";
}

// A processor that fails to prepare drops out; the rest run.
TEST_F(AudioInput, FailedPrepareDropsOut) {
	Recorder bad("bad", log, 100, true), good("good", log, 7);
	chain.Add(&modA, bad, 0);
	chain.Add(&modB, good, 1);
	chain.PublishActive(AllActive);
	EXPECT_TRUE(chain.PrepareTap(0, kFormat) == 7) << "failed prepare adds no latency";
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "good+" })) << "failed prepare is skipped";
}

// A processor whose latency throws after Prepare drops out too, so no delay runs uncounted.
TEST_F(AudioInput, FailedLatencyDropsOut) {
	Recorder bad("bad", log, 100), good("good", log, 7);
	bad.failLatency = true;
	chain.Add(&modA, bad, 0);
	chain.Add(&modB, good, 1);
	chain.PublishActive(AllActive);
	EXPECT_TRUE(chain.PrepareTap(0, kFormat) == 7) << "failed latency adds no latency";
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "good+" })) << "failed latency is skipped";
}

// Release and re-prepare (driver reset).
TEST_F(AudioInput, ReleaseAndReprepare) {
	Recorder a("a", log);
	chain.Add(&modA, a, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, kFormat);
	chain.ReleaseTap(0);
	float sample = 0;
	Tap(chain, 0, &sample, 1);
	EXPECT_TRUE(log.empty() && !chain.TapLive()) << "released tap processes nothing";

	chain.PrepareTap(0, { 44100, 2, 256 });
	EXPECT_TRUE(a.prepareCount == 2 && a.prepared.sampleRate == 44100 && chain.TapLive()) << "re-prepare passes the new format";
}

// Inputs are independent: own format, latency and live state.
TEST_F(AudioInput, InputsAreIndependent) {
	Recorder a("a", log, 100);
	a.extraPerInput = 10;
	chain.Add(&modA, a, 0);
	chain.PublishActive(AllActive);

	EXPECT_TRUE((chain.PrepareTap(1, { 44100, 1, 256 }) == 110 && chain.LatencyFrames(1) == 110)) << "input 1 latency is its own";
	EXPECT_TRUE(a.preparedInput == 1 && a.prepared.sampleRate == 44100) << "prepare is told the input";
	EXPECT_TRUE(chain.TapLive(1) && !chain.TapLive(0) && chain.TapLive()) << "preparing input 1 leaves input 0 down";

	float sample = 0;
	Tap(chain, 0, &sample, 1);
	Tap(chain, 1, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "a+1" })) << "only the prepared input runs, told its index";

	chain.PrepareTap(0, kFormat);
	chain.ReleaseTap(1);
	log.clear();
	Tap(chain, 0, &sample, 1);
	Tap(chain, 1, &sample, 1);
	EXPECT_TRUE((log == std::vector<std::string>{ "a+" } && chain.LatencyFrames(0) == 100)) << "releasing input 1 leaves input 0 running";
}

// Indices past the last input are refused.
TEST_F(AudioInput, OutOfRangeIndicesRefused) {
	Recorder a("a", log, 5);
	chain.Add(&modA, a, 0);
	chain.PublishActive(AllActive);
	float sample = 0;
	EXPECT_TRUE(chain.PrepareTap(Framework::kMaxAudioInputs, kFormat) == 0) << "out of range prepare returns 0";
	Tap(chain, Framework::kMaxAudioInputs, &sample, 1);
	EXPECT_TRUE(log.empty() && !chain.TapLive() && a.prepareCount == 0) << "out of range does nothing";
}

// Re-preparing an input waits for its in-flight block; another input's block doesn't hold it up.
TEST_F(AudioInput, ReprepareWaitsForInFlightBlock) {
	Gate gate(0);
	chain.Add(&modA, gate, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, kFormat);
	chain.PrepareTap(1, kFormat);

	float sample = 0;
	std::thread audio([&] { Tap(chain, 0, &sample, 1); });
	while (!gate.entered) std::this_thread::yield();

	chain.PrepareTap(1, kFormat);
	EXPECT_TRUE(gate.prepareCount[1] == 2) << "another input prepares while input 0 is mid-block";

	std::atomic<bool> prepared{ false };
	std::thread main([&] { chain.PrepareTap(0, kFormat); prepared = true; });
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	EXPECT_TRUE(!prepared && gate.prepareCount[0] == 1) << "same input's prepare waits for the block";

	gate.open = true;
	audio.join();
	main.join();
	EXPECT_TRUE(prepared && gate.prepareCount[0] == 2 && chain.TapLive(0)) << "then prepares";
}

// A tap that takes over from another can meet its last packet, on the other's thread and in the other's format.
TEST_F(AudioInput, OnePacketAtATimeInThePreparedFormat) {
	Gate gate(0);
	chain.Add(&modA, gate, 0);
	chain.PrepareTap(0, { 48000, 2, 480 });

	float sample = 0;
	EXPECT_FALSE(Tap(chain, 0, &sample, 1));
	EXPECT_FALSE(gate.entered) << "one channel where two were prepared";

	chain.PrepareTap(0, kFormat);
	std::thread audio([&] { Tap(chain, 0, &sample, 1); });
	while (!gate.entered) std::this_thread::yield();
	gate.entered = false;
	EXPECT_FALSE(Tap(chain, 0, &sample, 1));
	EXPECT_FALSE(gate.entered) << "another thread is still in";

	gate.open = true;
	audio.join();
}

// MainThread's PublishActive never waits for an audio block, even while a re-prepare does.
TEST_F(AudioInput, PublishActiveNeverWaits) {
	Gate gate(0);
	chain.Add(&modA, gate, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, kFormat);

	float sample = 0;
	std::thread audio([&] { Tap(chain, 0, &sample, 1); });
	while (!gate.entered) std::this_thread::yield();

	std::thread prepare([&] { chain.PrepareTap(0, kFormat); });
	std::this_thread::sleep_for(std::chrono::milliseconds(20));

	std::atomic<bool> published{ false };
	std::thread mainThread([&] { chain.PublishActive(AllActive); published = true; });
	// The gate stays shut meanwhile, so a PublishActive that waits never gets there.
	const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!published && std::chrono::steady_clock::now() < giveUp)
		std::this_thread::yield();
	EXPECT_TRUE(published.load()) << "PublishActive returns while a prepare waits on the audio thread";

	gate.open = true;
	audio.join();
	prepare.join();
	mainThread.join();
}

// A stream's latency holds: a processor that fails or changes its latency on a re-prepare becomes a plain delay.
TEST_F(AudioInput, StreamLatencyHolds) {
	Tunable tunable(4);
	chain.Add(&modA, tunable, 0);
	chain.PublishActive(AllActive);
	const CaptureFormat format{ 48000, 1, 16 };
	EXPECT_TRUE(chain.PrepareTap(0, format) == 4) << "first prepare fixes the stream's latency";

	tunable.failPrepare = true;
	EXPECT_TRUE(chain.PrepareTap(0, format) == 4 && chain.LatencyFrames(0) == 4) << "a failed re-prepare keeps the latency";
	auto block = Impulse(16);
	Tap(chain, 0, block.data(), 16);
	EXPECT_TRUE(ImpulseAt(block) == 4 && tunable.processCount == 0) << "and a plain delay of that length stands in";

	tunable.failPrepare = false;
	tunable.latency = 8;
	EXPECT_TRUE(chain.PrepareTap(0, format) == 4) << "a changed latency on a re-prepare keeps the old one";
	block = Impulse(16);
	Tap(chain, 0, block.data(), 16);
	EXPECT_TRUE(ImpulseAt(block) == 4 && tunable.processCount == 0) << "and is bypassed the same way";

	chain.ReleaseTap(0);
	EXPECT_TRUE(chain.PrepareTap(0, format) == 8) << "a new stream fixes the new latency";
	block = Impulse(16);
	Tap(chain, 0, block.data(), 16);
	EXPECT_TRUE(ImpulseAt(block) == 0 && tunable.processCount == 1) << "and runs the processor again";
}

// NaN or infinity out of a processor: zeroed, the processor taken out as a delay, the fault reported once.
TEST_F(AudioInput, NonFiniteOutputIsZeroed) {
	Tunable poison(2);
	chain.Add(&modA, poison, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, { 48000, 1, 8 });

	poison.writeNaN = true;
	auto block = Impulse(8);
	Tap(chain, 0, block.data(), 8);
	bool finite = true;
	for (float s : block) finite = finite && std::isfinite(s);
	EXPECT_TRUE(finite) << "non-finite output never reaches the game";

	auto faults = chain.TakeFaults();
	EXPECT_TRUE(faults.size() == 1 && faults[0].owner == &modA && faults[0].input == 0
		&& chain.TakeFaults().empty()) << "reported once, with its owner and input";

	const int callsBefore = poison.processCount;
	block = Impulse(8);
	Tap(chain, 0, block.data(), 8);
	EXPECT_TRUE(poison.processCount == callsBefore && ImpulseAt(block) == 2) << "then bypassed as a delay of its latency";

	poison.writeNaN = false;
	chain.PrepareTap(0, { 48000, 1, 8 });
	block = Impulse(8);
	Tap(chain, 0, block.data(), 8);
	EXPECT_TRUE(poison.processCount == callsBefore + 1) << "the next prepare gives it another chance";
}

// A processor that keeps running over half the block's real time is taken out.
TEST_F(AudioInput, OverBudgetProcessorTakenOut) {
	Tunable slow(0);
	slow.spin = std::chrono::milliseconds(2); // A 16-frame block at 48 kHz lasts a third of a millisecond.
	chain.Add(&modA, slow, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, { 48000, 1, 16 });

	float block[16]{};
	for (int i = 0; i < 5; ++i) Tap(chain, 0, block, 16);
	const auto faults = chain.TakeFaults();
	EXPECT_TRUE(slow.processCount == 3 && faults.size() == 1
		&& faults[0].detail.find("overloaded") != std::string::npos) << "three over-budget blocks in a row take it out";
}

// Blocks bigger than the prepared maximum reach processors in pieces.
TEST_F(AudioInput, OversizedBlocksArriveInPieces) {
	Tunable sizes(0);
	chain.Add(&modA, sizes, 0);
	chain.PublishActive(AllActive);
	chain.PrepareTap(0, { 48000, 1, 4 });

	float block[10]{};
	Tap(chain, 0, block, 10);
	EXPECT_TRUE((sizes.frameSizes == std::vector<std::uint32_t>{ 4, 4, 2 }))
		<< "a 10-frame block with a 4-frame maximum arrives as 4, 4, 2";
}

// The tap learns whether to write the block back.
TEST_F(AudioInput, TapLearnsWhetherToWriteBack) {
	Recorder a("a", log);
	chain.Add(&modA, a, 0);
	chain.PublishActive([](const IMod*) { return false; });
	chain.PrepareTap(0, kFormat);

	float sample = 0;
	EXPECT_TRUE(!Tap(chain, 0, &sample, 1)) << "nothing changed: the tap keeps its original packet";
	chain.PublishActive(AllActive);
	EXPECT_TRUE(Tap(chain, 0, &sample, 1)) << "a processor that changed samples says so";
}

// A format the chain can't run is refused.
TEST_F(AudioInput, UnsupportedFormatRefused) {
	Tunable any(3);
	chain.Add(&modA, any, 0);
	EXPECT_TRUE((chain.PrepareTap(0, { 48000, 0, 16 }) == 0 && !chain.TapLive(0))) << "no channels: refused, input stays off";
	EXPECT_TRUE((chain.PrepareTap(0, { 48000, Framework::kMaxInputChannels + 1, 16 }) == 0)) << "too many channels: refused";
}

// RSMods only reads the guitar when something wants it.
TEST_F(AudioInput, KnowsWhetherItHasProcessors) {
	EXPECT_TRUE(chain.Empty());
	Tunable any(0);
	chain.Add(&modA, any, 0);
	EXPECT_FALSE(chain.Empty());
	chain.RemoveMod(&modA);
	EXPECT_TRUE(chain.Empty()) << "its only owner is gone before the tap began";
}
