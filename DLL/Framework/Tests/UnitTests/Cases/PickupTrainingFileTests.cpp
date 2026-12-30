#include "PickupTrainingFile.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace {
	using namespace PickupTrainingFile;
	using InstrumentPolicy::SwitchType;

	FeatureVector TrainingRow(float seed) {
		FeatureVector row{};
		for (std::size_t f = 0; f < row.size(); ++f)
			row[f] = std::sin(seed * 7.13f + static_cast<float>(f) * 0.37f) * 0.1234567f + seed * 1e-7f;
		return row;
	}

	// Every position of a five-way instrument full: prompted rows and a full song pool.
	InstrumentTraining FullyTrained(std::uint32_t instrument) {
		InstrumentTraining training{ instrument, {} };
		for (std::size_t position = 0; position < kPositions; ++position) {
			for (std::size_t r = 0; r < kMaximumPromptedRows; ++r)
				EXPECT_TRUE(AddPromptedRow(training, position, TrainingRow(static_cast<float>(instrument * 1000 + r))));

			auto& stored = training.positions[position];
			for (std::size_t r = 0; r < PickupSessionProfile::kMaximumRowsPerPosition; ++r)
				stored.song.push_back(TrainingRow(static_cast<float>(r) + 0.5f));
			stored.songNext = 3;
			stored.acceptedSongs = 2;
		}

		return training;
	}

	TrainingFile SmallFile() {
		TrainingFile file{};
		auto& training = FindOrAdd(file, 3);
		for (int i = 0; i < 3; ++i) {
			EXPECT_TRUE(AddPromptedRow(training, 0, TrainingRow(static_cast<float>(i))));
			EXPECT_TRUE(AddPromptedRow(training, 4, TrainingRow(static_cast<float>(10 + i))));
		}
		training.positions[2].song.push_back(TrainingRow(20.0f));
		training.positions[2].acceptedSongs = 1;
		return file;
	}
}

TEST(PickupTrainingFile, RoundTripsExactly) {
	const TrainingFile source = SmallFile();
	const auto text = Serialize(source);
	ASSERT_TRUE(text);
	EXPECT_EQ(text->rfind("pickupTraining=1\n", 0), 0u);

	TrainingFile parsed{};
	ASSERT_TRUE(Parse(*text, parsed));
	ASSERT_EQ(parsed.instruments.size(), 1u);
	const auto& positions = parsed.instruments.front().positions;
	EXPECT_EQ(positions[0].prompted, source.instruments.front().positions[0].prompted);
	EXPECT_EQ(positions[4].prompted, source.instruments.front().positions[4].prompted);
	EXPECT_EQ(positions[2].song, source.instruments.front().positions[2].song);
	EXPECT_EQ(positions[2].acceptedSongs, 1u);
	EXPECT_TRUE(positions[1].prompted.empty());
	EXPECT_EQ(Serialize(parsed), text);
}

// Eight fully trained five-way instruments made the instruments file 1.1 MB, over its 1 MB limit, so every profile
// was refused at the next boot. Training now has its own file and limit; the instruments file holds none of it.
TEST(PickupTrainingFile, EightTrainedInstrumentsLeaveTheInstrumentsFileReadable) {
	InstrumentPolicy::ProfileFile instruments{};
	TrainingFile training{};
	for (std::uint32_t i = 1; i <= 8; ++i) {
		instruments.instruments.push_back({ .name = "Guitar " + std::to_string(i) });
		instruments.instruments.back().id = i;
		training.instruments.push_back(FullyTrained(i));
	}

	const std::string instrumentText = InstrumentPolicy::Serialize(instruments);
	InstrumentPolicy::ProfileFile parsedInstruments{};
	EXPECT_LT(instrumentText.size(), 64u * 1024u);
	EXPECT_TRUE(InstrumentPolicy::Parse(instrumentText, parsedInstruments));

	const auto trainingText = Serialize(training);
	ASSERT_TRUE(trainingText);
	TrainingFile parsedTraining{};
	EXPECT_TRUE(Parse(*trainingText, parsedTraining));
	EXPECT_EQ(parsedTraining.instruments.size(), 8u);
}

// The limit holds on save as well as on load: a file that would be too large is not written, and one that is too
// large is refused whole.
TEST(PickupTrainingFile, SizeLimitHoldsOnSaveAndLoad) {
	TrainingFile training{};
	for (std::uint32_t i = 1; i <= InstrumentPolicy::kMaximumProfiles; ++i)
		training.instruments.push_back(FullyTrained(i));
	EXPECT_FALSE(Serialize(training));

	std::string oversized = "pickupTraining=1\n";
	oversized.append(kMaximumFileBytes, '#');
	TrainingFile parsed = SmallFile();
	EXPECT_FALSE(Parse(oversized, parsed));
	EXPECT_EQ(parsed.instruments.size(), 1u) << "a refused file leaves the training as it was";
}

TEST(PickupTrainingFile, FileOfAnotherVersionIsRefused) {
	TrainingFile parsed{};
	EXPECT_FALSE(Parse("pickupTraining=2\nblock=1,0,prompted,1,0,0,0\n", parsed));
	EXPECT_FALSE(Parse("", parsed));
	EXPECT_TRUE(Parse("pickupTraining=1\r\n", parsed));
	EXPECT_TRUE(parsed.instruments.empty());
}

TEST(PickupTrainingFile, PromptedRowsAreCappedAndFinite) {
	InstrumentTraining training{ 1, {} };
	auto broken = TrainingRow(1.0f);
	broken[3] = std::numeric_limits<float>::quiet_NaN();
	EXPECT_FALSE(AddPromptedRow(training, 0, broken));
	EXPECT_FALSE(AddPromptedRow(training, kPositions, TrainingRow(1.0f)));

	for (std::size_t i = 0; i < kMaximumPromptedRows; ++i)
		EXPECT_TRUE(AddPromptedRow(training, 1, TrainingRow(static_cast<float>(i))));
	EXPECT_FALSE(AddPromptedRow(training, 1, TrainingRow(1.0f)));
}

TEST(PickupTrainingFile, ModelRowsWeighPoolRowsLower) {
	const TrainingFile file = SmallFile();
	const auto rows = ModelRows(file.instruments.front(), SwitchType::FiveWay);
	ASSERT_EQ(rows.size(), 7u);
	std::size_t pool = 0;
	for (const auto& row : rows) {
		if (row.weight == PickupSessionProfile::kPoolWeight)
			++pool;
	}
	EXPECT_EQ(pool, 1u);
	EXPECT_EQ(PromptedRows(file.instruments.front(), SwitchType::FiveWay).size(), 6u);
}

TEST(PickupTrainingFile, NewInstrumentsStartAboveTrainedIds) {
	TrainingFile file{};
	EXPECT_EQ(FirstFreeId(file), 1u);
	FindOrAdd(file, 9);
	FindOrAdd(file, 4);
	EXPECT_EQ(FirstFreeId(file), 10u);
	EXPECT_EQ(file.instruments.size(), 2u);
	EXPECT_EQ(&FindOrAdd(file, 9), &file.instruments.front());
}
