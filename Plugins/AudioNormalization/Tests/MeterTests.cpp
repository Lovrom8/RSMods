#include "LoudnessMeter.hpp"

#include <cmath>
#include <vector>

using namespace AudioNorm;

namespace {
	constexpr std::uint32_t kRate = 48000;

	std::vector<float> Tone(double hertz, double dbfs, double seconds, std::uint32_t rate = kRate) {
		std::vector<float> samples(static_cast<std::size_t>(seconds * rate));
		for (std::size_t i = 0; i < samples.size(); ++i)
			samples[i] = static_cast<float>(DbToLinear(dbfs) * std::sin(2.0 * kPi * hertz * static_cast<double>(i) / rate));

		return samples;
	}

	template <typename Meter>
	void Feed(Meter& meter, const std::vector<float>& samples, std::uint32_t rate = kRate) {
		meter.Feed(samples.data(), samples.data(), static_cast<std::uint32_t>(samples.size()), rate);
	}

	void Append(std::vector<float>& to, const std::vector<float>& more) {
		to.insert(to.end(), more.begin(), more.end());
	}
}

// EBU Tech 3341, case 1: a 1 kHz stereo tone at -23 dBFS reads -23 LUFS, at any sample rate.
TEST(LoudnessMeter, ReadsAReferenceTone) {
	for (const std::uint32_t rate : { 44100u, 48000u, 96000u }) {
		PreviewMeter meter;
		Feed(meter, Tone(1000.0, -23.0, 5.0, rate), rate);
		EXPECT_NEAR(meter.Lufs(), -23.0f, 0.1f) << rate << " Hz";
	}
}

// Case 3: quiet stretches 13 dB below the loud one are gated out.
TEST(LoudnessMeter, LeavesQuietStretchesOut) {
	std::vector<float> samples = Tone(1000.0, -36.0, 2.0);
	Append(samples, Tone(1000.0, -23.0, 6.0));
	Append(samples, Tone(1000.0, -36.0, 2.0));

	PreviewMeter meter;
	Feed(meter, samples);
	EXPECT_NEAR(meter.Lufs(), -23.0f, 0.1f);
}

TEST(LoudnessMeter, WeighsFrequenciesAsEarsDo) {
	SecondMeter low;
	SecondMeter high;
	Feed(low, Tone(40.0, -20.0, 2.0));
	Feed(high, Tone(6000.0, -20.0, 2.0));
	EXPECT_LT(low.Lufs(), -25.0f);
	EXPECT_NEAR(high.Lufs(), -16.7f, 0.3f) << "treble counts for more";
}

TEST(LoudnessMeter, CountsHowMuchOfASongWasHeard) {
	const auto block = Tone(1000.0, -20.0, 0.1);
	const auto frames = static_cast<std::uint32_t>(block.size());
	constexpr std::uint32_t blocks = 1000;
	SongMeter meter;
	for (int repeat = 0; repeat < 3; ++repeat) {
		for (std::uint32_t at = 0; at < blocks / 10; ++at)
			meter.Feed(block.data(), block.data(), frames, kRate, at * frames, blocks * frames);
	}
	EXPECT_EQ(meter.HeardPercent(), 10u) << "the same tenth three times is still a tenth";

	for (std::uint32_t at = 0; at < blocks; ++at)
		meter.Feed(block.data(), block.data(), frames, kRate, at * frames, blocks * frames);
	EXPECT_EQ(meter.HeardPercent(), 100u);
}

// The loud end lasts an eighth of the song: too short to move the average much, long enough to hurt.
TEST(LoudnessMeter, GoesByTheLoudPartsOfAnUnevenSong) {
	const auto quiet = Tone(1000.0, -24.0, 0.1);
	const auto loud = Tone(1000.0, -10.0, 0.1);
	const auto frames = static_cast<std::uint32_t>(quiet.size());
	constexpr std::uint32_t blocks = 800;

	SongMeter meter;
	for (std::uint32_t block = 0; block < blocks; ++block) {
		const auto& part = block < 700 ? quiet : loud;
		meter.Feed(part.data(), part.data(), frames, kRate, block * frames, blocks * frames);
	}

	EXPECT_NEAR(meter.LoudPartsLufs(), -10.0f, 0.3f);
	EXPECT_GE(meter.Lufs(), -12.1f);
}

TEST(LoudnessMeter, SilenceIsNoMeasurement) {
	PreviewMeter meter;
	Feed(meter, std::vector<float>(kRate * 2, 0.0f));
	EXPECT_FALSE(meter.Ready());
	EXPECT_EQ(meter.Blocks(), 0u);
}
