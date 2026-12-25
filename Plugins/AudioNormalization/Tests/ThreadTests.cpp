// The hand-offs between MainThread, the two audio threads and the thread that draws. Build with
// CXXFLAGS=-fsanitize=thread to have the races looked for as well.

#include "Latest.hpp"
#include "PlaybackNormalizer.hpp"

using namespace AudioNorm;

TEST(Latest, NeverMixesTwoValues) {
	struct Value {
		std::array<std::uint32_t, 64> copies{};
	};
	Latest<Value> latest;
	std::atomic<bool> done = false;

	std::thread writer([&] {
		for (std::uint32_t number = 1; number <= 200000; ++number) {
			Value value;
			value.copies.fill(number);
			latest.Write(value);
		}
		done = true;
	});

	std::uint32_t last = 0;
	bool whole = true;
	bool inOrder = true;
	for (bool finished = false; !finished;) {
		finished = done;
		const Value& value = latest.Read();
		whole = whole && std::ranges::count(value.copies, value.copies[0]) == 64;
		inOrder = inOrder && value.copies[0] >= last;
		last = value.copies[0];
	}
	writer.join();

	EXPECT_TRUE(whole);
	EXPECT_TRUE(inOrder);
	EXPECT_EQ(last, 200000u) << "the last value always arrives";
}

TEST(PlaybackNormalizer, RunsOnFourThreads) {
	PlaybackNormalizer playback;
	std::atomic<bool> done = false;
	constexpr std::uint32_t frames = 480;

	const auto audioThread = [&](auto process) {
		return std::thread([&done, process] {
			std::array<float, frames> left{};
			std::array<float, frames> right{};
			float* channels[] = { left.data(), right.data() };
			for (std::uint32_t block = 0; !done; ++block) {
				left.fill(block % 2 ? 0.2f : -0.2f);
				right.fill(block % 3 ? 0.1f : -0.1f);
				process(block, channels);
			}
		});
	};

	std::thread music = audioThread([&](std::uint32_t block, float* const* channels) {
		constexpr std::uint32_t length = 30 * 48000;
		playback.ProcessMusic({ sizeof(RSPlaybackBlock), 48000, 2, frames, 1 + block / 3000, block * frames % length, length, 0x3, 1 }, channels);
	});
	std::thread mix = audioThread([&](std::uint32_t, float* const* channels) {
		playback.ProcessMix({ sizeof(RSPlaybackBlock), 48000, 2, frames, 0, 0, 0, 0x3, 1 }, channels);
	});
	std::thread draw([&] {
		while (!done)
			playback.ReadLevels();
	});

	std::uint32_t songRuns = 0;
	std::uint32_t previewRuns = 0;
	for (int round = 0; round < 400; ++round) {
		const bool song = round / 40 % 2 == 0;
		playback.SetMode(song ? Mode::Song : Mode::Previews);
		playback.SetPreviewRange({ -28.0f, 20.0f, 26.0f });
		playback.SetSongGain(static_cast<float>(round % 10) - 5.0f);
		if (round % 40 == 0) {
			playback.MeasureSong(0.0f, round % 80 == 0);
			playback.StartPreview({});
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		songRuns = std::max(songRuns, playback.ReadSong().run);
		previewRuns = std::max(previewRuns, playback.ReadPreview().run);
		playback.ReadMix();
	}
	done = true;
	music.join();
	mix.join();
	draw.join();

	EXPECT_GT(songRuns, 5u);
	EXPECT_GT(previewRuns, 3u);
}
