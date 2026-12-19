#include "Mods/MetronomeClickMixer.hpp"
#include "Mods/MetronomeCountIn.hpp"
#include "Mods/MetronomeSongClock.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

using Metronome::BeatMap;
using Metronome::ChartEvent;
using Metronome::ClickMixer;
using Metronome::ClockReading;
using Metronome::MonoSound;
using Metronome::OutputBuffer;
using Metronome::PhraseIteration;
using Metronome::SampleFormat;
using Metronome::SongClock;
using Metronome::SongPosition;

namespace {
	constexpr uint32_t kRate = 48000;
	constexpr uint32_t kBufferFrames = 128;

	// The built-in click lasts 30 ms.
	constexpr int64_t kClickFrames = 1440;

	bool Near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

	// The first beat starts a measure; times in seconds.
	BeatMap Beats(std::initializer_list<double> seconds) {
		BeatMap beats;
		for (double s : seconds)
			beats.push_back({ s, beats.empty() });
		return beats;
	}

	BeatMap BeatsEvery(double interval, double until) {
		BeatMap beats;
		for (double s = interval; s < until; s += interval)
			beats.push_back({ s, false });
		return beats;
	}

	using SongAt = std::function<std::optional<SongPosition>(int64_t outputFrame)>;

	SongAt SongInStep(double songFramesAhead = 0.0, double rate = 1.0) {
		return [=](int64_t outputFrame) { return SongPosition{ outputFrame * rate + songFramesAhead, rate, kRate }; };
	}

	// Mixes into silent stereo float buffers and returns the left channel.
	std::vector<float> Render(ClickMixer& mixer, int64_t frames, const SongAt& songAt, uint32_t outputRate = kRate) {
		std::vector<float> left;
		for (int64_t start = 0; start < frames; start += kBufferFrames) {
			std::vector<float> buffer(kBufferFrames * 2);
			mixer.MixInto(OutputBuffer{ buffer.data(), SampleFormat::Float32, 2, kBufferFrames, outputRate }, ClockReading{ start, songAt(start) });
			for (uint32_t i = 0; i < kBufferFrames; ++i)
				left.push_back(buffer[i * 2]);
		}
		return left;
	}

	// Output frames where a click starts. A click's first sample is 0 (it ramps in), so its start is one before the
	// first audible sample after a stretch of silence.
	std::vector<int64_t> ClickStarts(const std::vector<float>& samples) {
		std::vector<int64_t> starts;
		int64_t silentRun = kClickFrames;
		for (int64_t i = 0; i < static_cast<int64_t>(samples.size()); ++i) {
			const bool audible = std::abs(samples[static_cast<size_t>(i)]) > 1e-7f;
			if (audible && silentRun >= 200)
				starts.push_back(i - 1);
			silentRun = audible ? 0 : silentRun + 1;
		}
		return starts;
	}

	float Peak(const std::vector<float>& samples) {
		float peak = 0.f;
		for (float s : samples)
			peak = std::max(peak, std::abs(s));
		return peak;
	}

	// Whether audio of the given length counts as the song of a beat map ending at `lastBeatSeconds`
	bool CountsAsSong(double audioSeconds, double lastBeatSeconds, uint32_t sampleRate = kRate) {
		ClickMixer mixer;
		mixer.SetBeats(Beats({ 0.0, lastBeatSeconds }));
		return mixer.IsSongStream(static_cast<uint32_t>(audioSeconds * sampleRate), sampleRate);
	}

	const std::vector<std::string> kPhrases{ "COUNT", "verse", "END" };
	const std::vector<PhraseIteration> kIterations{ { 0, 2.0, 4.0 }, { 1, 4.0, 20.0 }, { 2, 20.0, 30.0 } };
}

// Click mixer

TEST(Metronome, ClickLandsOnTheBeatsSample) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.01, 0.5 }));
	const auto starts = ClickStarts(Render(mixer, kRate, SongInStep()));
	EXPECT_TRUE((starts == std::vector<int64_t>{ 480, 24000 })) << "click starts on the beat's exact output sample";
}

TEST(Metronome, SongPositionMapsToOutput) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.1 }));
	const auto starts = ClickStarts(Render(mixer, kRate / 2, SongInStep(1000.0)));
	EXPECT_TRUE((starts == std::vector<int64_t>{ 4800 - 1000 })) << "click follows the song position the clock reports";
}

TEST(Metronome, EveryBeatClicksOnce) {
	ClickMixer mixer;
	mixer.SetBeats(BeatsEvery(0.25, 2.0));
	EXPECT_TRUE(ClickStarts(Render(mixer, 2 * kRate, SongInStep())).size() == 7) << "every beat clicks exactly once";
}

// The clock's estimate and its next tag disagree by a little from buffer to buffer under Riff Repeater.
TEST(Metronome, JitteringClockStillClicksEachBeatOnce) {
	ClickMixer mixer;
	mixer.SetBeats(BeatsEvery(0.25, 2.0));
	auto jitter = [](int64_t outputFrame) {
		const double wobble = (outputFrame / kBufferFrames) % 2 ? 20.0 : -20.0;
		return std::optional<SongPosition>(SongPosition{ outputFrame + wobble, 1.0, kRate });
	};
	const auto starts = ClickStarts(Render(mixer, 2 * kRate, jitter));
	bool onTime = starts.size() == 7;
	for (size_t i = 0; onTime && i < starts.size(); ++i)
		onTime = Near(static_cast<double>(starts[i]), (i + 1) * 12000.0, 40.0);
	EXPECT_TRUE(onTime) << "a jittering song position neither doubles nor drops a beat";
}

TEST(Metronome, RiffRepeaterKeepsTheClickUnstretched) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.1 }));
	const auto samples = Render(mixer, kRate / 2, SongInStep(0.0, 0.5));
	const auto starts = ClickStarts(samples);
	int64_t lastAudible = 0;
	for (int64_t i = 0; i < static_cast<int64_t>(samples.size()); ++i) {
		if (std::abs(samples[static_cast<size_t>(i)]) > 1e-7f)
			lastAudible = i;
	}
	EXPECT_TRUE((starts == std::vector<int64_t>{ 9600 })) << "at half speed a beat lands at twice its output time";
	EXPECT_TRUE(!starts.empty() && lastAudible - starts[0] < kClickFrames) << "at half speed the click keeps its length";
}

TEST(Metronome, SeekBackPlaysBeatsAgain) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.1 }));

	// Back to the start every second.
	auto rewind = [](int64_t outputFrame) {
		const int64_t played = outputFrame % kRate;
		return std::optional<SongPosition>(SongPosition{ static_cast<double>(played), 1.0, kRate });
	};
	EXPECT_TRUE(ClickStarts(Render(mixer, 2 * kRate, rewind)).size() == 2) << "rewinding plays the beat again";
}

TEST(Metronome, MutedMixerIsSilent) {
	ClickMixer mixer;
	mixer.SetBeats(BeatsEvery(0.25, 1.0));
	mixer.Mute();
	EXPECT_TRUE(Peak(Render(mixer, kRate, SongInStep())) == 0.f) << "muted clicks are silent";
}

TEST(Metronome, PauseLetsTheSoundingClickFinish) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.01, 0.5 }));
	auto pausedAfterFirstBeat = [](int64_t outputFrame) -> std::optional<SongPosition> {
		if (outputFrame >= 512)
			return std::nullopt;
		return SongPosition{ static_cast<double>(outputFrame), 1.0, kRate };
	};
	const auto samples = Render(mixer, kRate, pausedAfterFirstBeat);
	EXPECT_TRUE((ClickStarts(samples) == std::vector<int64_t>{ 480 })) << "no new click while paused";
	EXPECT_TRUE(Peak(std::vector<float>(samples.begin() + 900, samples.begin() + 1200)) > 0.f) << "the click sounding at the pause finishes";
}

TEST(Metronome, OffsetMovesTheClicks) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.1 }));
	mixer.SetOffset(std::chrono::milliseconds(10));
	EXPECT_TRUE((ClickStarts(Render(mixer, kRate / 2, SongInStep())) == std::vector<int64_t>{ 4800 + 480 })) << "a positive offset clicks later";
}

TEST(Metronome, IntegerOutput) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.01 }));
	std::vector<int16_t> buffer(kBufferFrames * 2);
	bool audible = false;
	for (int64_t start = 0; start < 2048; start += kBufferFrames) {
		std::fill(buffer.begin(), buffer.end(), int16_t{ 0 });
		mixer.MixInto(OutputBuffer{ buffer.data(), SampleFormat::Int16, 2, kBufferFrames, kRate },
			ClockReading{ start, SongPosition{ static_cast<double>(start), 1.0, kRate } });
		for (int16_t s : buffer)
			audible = audible || s != 0;
	}
	EXPECT_TRUE(audible) << "16-bit output gets the click";
}

TEST(Metronome, UnsupportedRateIsSilent) {
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.01 }));
	EXPECT_TRUE(Peak(Render(mixer, 4096, SongInStep(), 22050)) == 0.f) << "an unsupported output rate stays silent";
}

TEST(Metronome, CustomSoundMatchesTheBuiltInLoudness) {
	ClickMixer builtIn;
	builtIn.SetBeats(Beats({ 0.01 }));
	const float builtInPeak = Peak(Render(builtIn, 4096, SongInStep()));

	MonoSound loud{ std::vector<float>(2400), 24000 };
	for (size_t i = 0; i < loud.samples.size(); ++i)
		loud.samples[i] = 0.9f * std::sin(i * 0.3f);
	ClickMixer custom;
	custom.SetBeats(Beats({ 0.01 }));
	custom.SetSounds(loud, std::nullopt);
	const float customPeak = Peak(Render(custom, 8192, SongInStep()));

	EXPECT_TRUE(Near(customPeak, builtInPeak, 0.02)) << "a custom sound plays as loud as the built-in click";
}

TEST(Metronome, CustomSoundIsCutToOneSecond) {
	MonoSound long_{ std::vector<float>(3 * kRate, 0.5f), kRate };
	ClickMixer mixer;
	mixer.SetBeats(Beats({ 0.01 }));
	mixer.SetSounds(long_, std::nullopt);
	const auto samples = Render(mixer, 3 * kRate, SongInStep());
	EXPECT_TRUE(Peak(std::vector<float>(samples.begin() + kRate + 1000, samples.end())) == 0.f) << "a long custom sound stops after a second";
}

TEST(Metronome, IsSongStream) {
	EXPECT_TRUE(CountsAsSong(100.0, 100.0)) << "audio reaching the last beat is the song";
	EXPECT_TRUE(CountsAsSong(90.0, 100.0)) << "audio ending before the last beat is still the song";
	EXPECT_TRUE(CountsAsSong(50.0, 100.0)) << "audio covering half the beat map is still the song";
	EXPECT_TRUE(!CountsAsSong(49.0, 100.0)) << "audio covering less than half the beat map is not the song (ambience loops)";
	EXPECT_TRUE(CountsAsSong(90.0, 100.0, 44100)) << "the audio's length is measured at its own sample rate";
}

// Song clock

TEST(Metronome, ClockReportsATagExactly) {
	SongClock clock;
	clock.TagSlot(3, 1000, kRate);
	const ClockReading reading = clock.Read(3, kBufferFrames, kRate);
	EXPECT_TRUE(reading.song && reading.song->songFrame == 1000.0 && reading.outputFrame == 0) << "a fresh tag is the buffer's song position";
}

TEST(Metronome, ClockEstimatesBetweenTags) {
	SongClock clock;
	clock.TagSlot(3, 1000, kRate);
	clock.Read(3, kBufferFrames, kRate);
	const ClockReading next = clock.Read(4, kBufferFrames, kRate);
	EXPECT_TRUE(next.song && Near(next.song->songFrame, 1000.0 + kBufferFrames, 0.01)) << "a buffer without a tag continues from the last one";
}

TEST(Metronome, ClockMeasuresRiffRepeaterSpeed) {
	SongClock clock;
	std::optional<SongPosition> last;
	for (uint32_t buffer = 0; buffer < 64; ++buffer) {
		const uint32_t slot = buffer % SongClock::kRingSlots;

		// One song block per two buffers.
		if (buffer % 2 == 0)
			clock.TagSlot(slot, buffer / 2 * kBufferFrames, kRate);
		last = clock.Read(slot, kBufferFrames, kRate).song;
	}
	EXPECT_TRUE(last && Near(last->songFramesPerOutputFrame, 0.5, 0.01)) << "half speed is measured as half a song frame per output frame";
}

TEST(Metronome, ClockGoesStaleWhenPaused) {
	SongClock clock;
	clock.TagSlot(0, 0, kRate);
	clock.Read(0, kBufferFrames, kRate);
	std::optional<SongPosition> song;
	for (uint32_t buffer = 1; buffer < 32; ++buffer)
		song = clock.Read(buffer % SongClock::kRingSlots, kBufferFrames, kRate).song;
	EXPECT_TRUE(!song) << "without tags the song counts as stopped";
}

TEST(Metronome, ClockResetsItsSpeedAfterASeek) {
	SongClock clock;
	for (uint32_t buffer = 0; buffer < 32; ++buffer) {
		const uint32_t slot = buffer % SongClock::kRingSlots;
		if (buffer % 2 == 0)
			clock.TagSlot(slot, buffer / 2 * kBufferFrames, kRate);
		clock.Read(slot, kBufferFrames, kRate);
	}
	clock.TagSlot(0, 10 * kRate, kRate);
	const auto song = clock.Read(0, kBufferFrames, kRate).song;
	EXPECT_TRUE(song && song->songFrame == 10.0 * kRate && song->songFramesPerOutputFrame == 1.0) << "a seek drops the measured speed";
}

TEST(Metronome, ClockAccountsForResampling) {
	SongClock clock;
	clock.TagSlot(0, 0, 44100);
	const auto song = clock.Read(0, kBufferFrames, kRate).song;
	EXPECT_TRUE(song && Near(song->songFramesPerOutputFrame, 44100.0 / kRate, 1e-9)) << "a 44.1 kHz song on a 48 kHz device advances slower";
}

// Count-in

TEST(Metronome, CountInWithClicksIsSilenced) {
	const auto range = Metronome::GameCountIn(kPhrases, kIterations, { { 2.0, "B0" }, { 2.5, "B0" }, { 3.0, "B0" } });
	EXPECT_TRUE(range && range->start == 2.0 && range->end == 4.0) << "COUNT with B0 events is the game's count-in";
	EXPECT_TRUE(Metronome::GameCountIn(kPhrases, kIterations, { { 3.0, "B1" } }).has_value()) << "B1 events count too";
}

TEST(Metronome, CountInWithoutClicksPlays) {
	EXPECT_TRUE(!Metronome::GameCountIn(kPhrases, kIterations, { { 2.0, "TS:4/4" } })) << "COUNT without B0/B1 events leaves the metronome on";
}

TEST(Metronome, ClicksWithoutCountInPlay) {
	const std::vector<std::string> noCount{ "intro", "verse" };
	EXPECT_TRUE(!Metronome::GameCountIn(noCount, kIterations, { { 2.0, "B0" } })) << "B0 events without a COUNT phrase leave the metronome on";
}

TEST(Metronome, ClicksOutsideCountInDontCount) {
	EXPECT_TRUE(!Metronome::GameCountIn(kPhrases, kIterations, { { 10.0, "B0" } })) << "B0 events outside COUNT don't make it a count-in";
}

TEST(Metronome, CountInRangeExcludesItsEnd) {
	EXPECT_TRUE(Metronome::GameCountIn(kPhrases, kIterations, { { 2.0, "B0" } }).has_value()) << "a B0 event on the COUNT phrase's first beat counts";
	EXPECT_TRUE(!Metronome::GameCountIn(kPhrases, kIterations, { { 4.0, "B0" } })) << "a B0 event where the next phrase starts doesn't count";
}

TEST(Metronome, CountInWithoutIterationPlays) {
	EXPECT_TRUE(!Metronome::GameCountIn(kPhrases, { { 1, 4.0, 20.0 } }, { { 3.0, "B0" } })) << "a COUNT phrase never placed in the chart is ignored";
}
