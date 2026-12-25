#include "LoudnessMeter.hpp"

#include <cmath>
#include <complex>
#include <numeric>
#include <utility>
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

	struct Stretch {
		double dbfs;
		double seconds;
	};

	std::vector<float> Tones(double hertz, const std::vector<Stretch>& stretches, std::uint32_t rate) {
		std::vector<float> samples;
		for (const Stretch& stretch : stretches) {
			const std::vector<float> tone = Tone(hertz, stretch.dbfs, stretch.seconds, rate);
			samples.insert(samples.end(), tone.begin(), tone.end());
		}

		return samples;
	}

	// Noise whose level moves with a beat, over phrases, and stops now and then.
	std::vector<float> SwellingNoise(double seconds) {
		std::vector<float> samples(static_cast<std::size_t>(seconds * kRate));
		std::uint32_t random = 1;
		for (std::size_t i = 0; i < samples.size(); ++i) {
			random = random * 1664525u + 1013904223u;
			const double noise = static_cast<double>(random) / 2147483648.0 - 1.0;
			const double at = static_cast<double>(i) / kRate;
			const double beat = std::exp(-6.0 * std::fmod(at, 0.5));
			const double phraseDb = -24.0 + 7.0 * std::sin(2.0 * kPi * at / 45.0);
			const bool stops = std::fmod(at, 23.0) > 21.0;
			samples[i] = stops ? 0.0f : static_cast<float>(noise * (0.3 + beat) * DbToLinear(phraseDb));
		}

		return samples;
	}

	// The whole song in the blocks a plugin gets.
	SongMeter WholeSong(const std::vector<float>& samples, std::uint32_t rate) {
		SongMeter meter;
		const auto length = static_cast<std::uint32_t>(samples.size());
		for (std::uint32_t at = 0; at < length; at += 1024)
			meter.Feed(samples.data() + at, samples.data() + at, std::min(1024u, length - at), rate, at, length);

		return meter;
	}

	// The gated loudness of a stereo signal with both channels alike, step by step as in BS.1770-4: 400 ms blocks every
	// 100 ms, without those below -70 LUFS and then without those 10 below the rest.
	float StandardLufs(const std::vector<float>& samples, std::uint32_t rate) {
		Biquad shelf = HeadShelf(rate);
		Biquad lowCut = LowCut(rate);
		std::vector<double> tenths;
		double sum = 0.0;
		for (std::size_t i = 0; i < samples.size(); ++i) {
			const double weighted = lowCut.Process(shelf.Process(samples[i]));
			sum += 2.0 * weighted * weighted;
			if ((i + 1) % (rate / 10) == 0)
				tenths.push_back(std::exchange(sum, 0.0) / (rate / 10));
		}

		std::vector<double> blocks;
		for (std::size_t i = 3; i < tenths.size(); ++i)
			blocks.push_back((tenths[i - 3] + tenths[i - 2] + tenths[i - 1] + tenths[i]) / 4.0);

		const auto mean = [&] { return std::accumulate(blocks.begin(), blocks.end(), 0.0) / static_cast<double>(blocks.size()); };
		std::erase_if(blocks, [](double block) { return block <= LufsToEnergy(-70.0); });
		const double gate = mean() / 10.0;
		std::erase_if(blocks, [&](double block) { return block <= gate; });
		return EnergyToLufs(mean());
	}

	// How much the filters in BS.1770-4's tables 1 and 2 turn up a frequency.
	double StandardWeightDb(double hertz) {
		const std::complex<double> z = std::polar(1.0, -2.0 * kPi * hertz / 48000.0);
		const auto response = [&](double b0, double b1, double b2, double a1, double a2) {
			return std::abs((b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z));
		};
		const double shelf = response(1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585);
		const double lowCut = response(1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621);
		return LinearToDb(shelf * lowCut);
	}
}

// EBU Tech 3341 (2023), table 1, cases 1 to 5: a 1 kHz stereo tone at these levels reads this much, to 0.1 LU. Case 6 is
// surround, and 7 and 8 are recordings.
TEST(LoudnessMeter, MeetsTheEbusMinimumRequirements) {
	struct Case {
		std::vector<Stretch> tone;
		float lufs;
	};
	const Case cases[] = {
		{ { { -23.0, 20.0 } }, -23.0f },
		{ { { -33.0, 20.0 } }, -33.0f },
		{ { { -36.0, 10.0 }, { -23.0, 60.0 }, { -36.0, 10.0 } }, -23.0f },
		{ { { -72.0, 10.0 }, { -36.0, 10.0 }, { -23.0, 60.0 }, { -36.0, 10.0 }, { -72.0, 10.0 } }, -23.0f },
		{ { { -26.0, 20.0 }, { -20.0, 20.1 }, { -26.0, 20.0 } }, -23.0f },
	};

	for (const std::uint32_t rate : { 44100u, 48000u, 96000u }) {
		for (std::size_t i = 0; i < std::size(cases); ++i) {
			SCOPED_TRACE(testing::Message() << "case " << i + 1 << " at " << rate << " Hz");
			const std::vector<float> samples = Tones(1000.0, cases[i].tone, rate);
			EXPECT_NEAR(StandardLufs(samples, rate), cases[i].lufs, 0.1f) << "the test's own meter";
			EXPECT_NEAR(WholeSong(samples, rate).IntegratedLufs(), cases[i].lufs, 0.1f);
		}
	}
}

// The same for ten seconds, which is all a preview's meter looks back.
TEST(LoudnessMeter, MeetsThemInAPreviewToo) {
	for (const std::uint32_t rate : { 44100u, 48000u, 96000u }) {
		PreviewMeter steady;
		Feed(steady, Tones(1000.0, { { -23.0, 10.0 } }, rate), rate);
		EXPECT_NEAR(steady.Lufs(), -23.0f, 0.1f) << rate << " Hz";

		PreviewMeter gated;
		Feed(gated, Tones(1000.0, { { -72.0, 1.0 }, { -36.0, 1.0 }, { -23.0, 6.0 }, { -36.0, 1.0 }, { -72.0, 1.0 } }, rate), rate);
		EXPECT_NEAR(gated.Lufs(), -23.0f, 0.1f) << rate << " Hz";
	}
}

// BS.1770-4, annex 1: 997 Hz at full scale in one channel reads -3.01.
TEST(LoudnessMeter, ReadsFullScaleInOneChannel) {
	const std::vector<float> tone = Tone(997.0, 0.0, 2.0);
	const std::vector<float> silence(tone.size(), 0.0f);
	SecondMeter left;
	left.Feed(tone.data(), silence.data(), static_cast<std::uint32_t>(tone.size()), kRate);
	SecondMeter right;
	right.Feed(silence.data(), tone.data(), static_cast<std::uint32_t>(tone.size()), kRate);
	EXPECT_NEAR(left.Lufs(), -3.01f, 0.01f);
	EXPECT_NEAR(right.Lufs(), -3.01f, 0.01f);
}

// The standard prints its filters for 48 kHz and asks for the same response at any other rate.
TEST(LoudnessMeter, WeighsFrequenciesAsTheStandardDoes) {
	for (const std::uint32_t rate : { 32000u, 44100u, 48000u, 96000u, 192000u }) {
		for (const double hertz : { 25.0, 100.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 10000.0 }) {
			SecondMeter meter;
			Feed(meter, Tone(hertz, -20.0, 3.0, rate), rate);
			const double tolerance = rate >= 44100 ? 0.1 : 0.2;
			EXPECT_NEAR(meter.Lufs(), -20.0 - 0.691 + StandardWeightDb(hertz), tolerance) << hertz << " Hz at " << rate;
		}
	}
}

// The song's meter weighs hundredths of the song and the preview's 20 ms, where the standard takes overlapping 400 ms.
// Music that swells and stops shows how much that matters.
TEST(LoudnessMeter, StaysNearTheStandardOnMusic) {
	const std::vector<float> song = SwellingNoise(180.0);
	const SongMeter meter = WholeSong(song, kRate);
	EXPECT_NEAR(meter.IntegratedLufs(), StandardLufs(song, kRate), 0.5f);

	const std::vector<float> preview(song.begin(), song.begin() + 10 * kRate);
	PreviewMeter previewMeter;
	Feed(previewMeter, preview);
	EXPECT_NEAR(previewMeter.Lufs(), StandardLufs(preview, kRate), 1.0f);
}

// Quieter than the standard's gate of -70, since what is that quiet in a game's song is a pause or an outro.
TEST(LoudnessMeter, CountsAnythingBelowMinus50AsSilence) {
	PreviewMeter meter;
	Feed(meter, Tone(1000.0, -52.0, 2.0));
	EXPECT_EQ(meter.Blocks(), 0u);
	Feed(meter, Tone(1000.0, -48.0, 2.0));
	EXPECT_EQ(meter.Blocks(), 100u);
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
