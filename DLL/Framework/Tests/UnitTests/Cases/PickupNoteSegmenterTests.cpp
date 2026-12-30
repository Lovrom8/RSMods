#include "PickupNoteSegmenter.hpp"
#include "Framework/Tests/UnitTests/PickupSynthetic.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {
	using namespace PickupNotes;

	constexpr std::uint32_t kRate = 48000;
	// The song clock reads this much more than the sample index says.
	constexpr double kClockOffset = 10.0;

	struct Stream {
		std::vector<float> samples;
		std::vector<std::size_t> onsets;
	};

	// Quiet noise with plucked notes 0.7 s apart.
	Stream Plucks(std::size_t notes) {
		PickupSynthetic::Random random{ 99u };
		Stream stream;
		stream.samples.resize(static_cast<std::size_t>(0.3 * kRate + notes * 0.7 * kRate + kRate));
		for (float& sample : stream.samples)
			sample = (random.Uniform() - 0.5f) * 2e-4f;

		for (std::size_t n = 0; n < notes; ++n) {
			PickupSynthetic::Pluck pluck{};
			pluck.f0 = PickupSynthetic::FrettedF0(static_cast<int>(n % 6), 3);
			pluck.lengthMm = PickupPositionModel::VibratingLengthMm(PickupSynthetic::kScaleMm, 3);
			const auto note = PickupSynthetic::PluckedNote(pluck, random);
			const auto onset = static_cast<std::size_t>(0.3 * kRate + n * 0.7 * kRate);
			for (std::size_t i = 0; i < note.size(); ++i)
				stream.samples[onset + i] += note[i];
			stream.onsets.push_back(onset);
		}

		return stream;
	}

	struct Found {
		std::uint64_t onset = 0;
		double songTime = 0.0;
		std::size_t size = 0;
		bool matchesStream = false;
	};

	// Feeds the stream in blocks of varying size, each with the song clock at its end.
	std::vector<Found> Segments(const Stream& stream, std::size_t blockSeed, bool clockRunning = true) {
		Segmenter segmenter(kRate);
		std::vector<Found> found;
		std::size_t position = 0;
		std::size_t block = blockSeed;
		while (position < stream.samples.size()) {
			block = (block * 7919 + 13) % 1200 + 1;
			const std::size_t count = (std::min)(block, stream.samples.size() - position);
			const double clock = clockRunning ? kClockOffset + static_cast<double>(position + count) / kRate : kNoSongTime;
			segmenter.Append(std::span<const float>(stream.samples).subspan(position, count), clock, [&](const Segment& segment) {
				bool matches = true;
				for (std::size_t i = 0; i < segment.samples.size(); ++i) {
					const std::size_t at = static_cast<std::size_t>(segment.onsetSample) - segment.onsetOffset + i;
					matches = matches && segment.samples[i] == stream.samples[at];
				}
				found.push_back({ segment.onsetSample, segment.onsetSongTime, segment.samples.size(), matches });
			});
			position += count;
		}

		return found;
	}
}

TEST(PickupNoteSegmenter, CutsOneSegmentPerPluckAtItsOnset) {
	const Stream stream = Plucks(6);
	const auto found = Segments(stream, 1);
	ASSERT_EQ(found.size(), stream.onsets.size());
	for (std::size_t n = 0; n < found.size(); ++n) {
		EXPECT_LE(static_cast<double>(found[n].onset), static_cast<double>(stream.onsets[n]) + 32.0) << "note " << n;
		EXPECT_GE(static_cast<double>(found[n].onset) + 32.0, static_cast<double>(stream.onsets[n])) << "note " << n;
		EXPECT_NEAR(found[n].songTime, kClockOffset + static_cast<double>(stream.onsets[n]) / kRate, 0.002);
		EXPECT_EQ(found[n].size, static_cast<std::size_t>((kPreOnsetSeconds + kPostOnsetSeconds) * kRate));
		EXPECT_TRUE(found[n].matchesStream) << "note " << n;
	}
}

TEST(PickupNoteSegmenter, BlockSizesDoNotMoveTheOnsets) {
	const Stream stream = Plucks(4);
	const auto first = Segments(stream, 1);
	const auto second = Segments(stream, 77);
	ASSERT_EQ(first.size(), second.size());
	for (std::size_t n = 0; n < first.size(); ++n)
		EXPECT_EQ(first[n].onset, second[n].onset);
}

TEST(PickupNoteSegmenter, QuietNoiseHasNoNotes) {
	Stream stream = Plucks(0);
	EXPECT_TRUE(Segments(stream, 3).empty());
}

TEST(PickupNoteSegmenter, OutsideASongTheOnsetHasNoSongTime) {
	const auto found = Segments(Plucks(2), 5, false);
	ASSERT_EQ(found.size(), 2u);
	EXPECT_TRUE(std::isnan(found.front().songTime));
}

// The window the worker hands the model gives the same clean features as the model's own tests.
TEST(PickupNoteSegmenter, ClassifierWindowGivesCleanFeatures) {
	const Stream stream = Plucks(1);
	Segmenter segmenter(kRate);
	PickupPositionModel::Extractor extractor{};
	int classified = 0;
	segmenter.Append(stream.samples, 1.0, [&](const Segment& segment) {
		const auto window = ClassifierWindow(segment, kRate);
		ASSERT_EQ(window.size(), kWindowSamples);

		PickupPositionModel::NoteInput input{};
		input.samples = window;
		input.sampleRate = static_cast<float>(kRate);
		input.expectedF0 = PickupSynthetic::FrettedF0(0, 3);
		input.vibratingLengthMm = PickupPositionModel::VibratingLengthMm(PickupSynthetic::kScaleMm, 3);
		EXPECT_EQ(extractor.Extract(input).reason, PickupPositionModel::Abstain::None);
		++classified;
	});

	EXPECT_EQ(classified, 1);
}
