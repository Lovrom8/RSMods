#include "PickupSessionProfile.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {
	using namespace PickupPositionModel;
	using namespace PickupSessionProfile;

	struct Random {
		std::uint32_t state = 777u;

		float Centred() {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			return static_cast<float>(state >> 8) / 16777216.0f - 0.5f;
		}
	};

	// Two clusters standing in for neck (0) and bridge (4) notes; spread 1, centres 3 apart on two features.
	FeatureVector ClusterNote(Random& random, std::uint8_t position) {
		FeatureVector values{};
		for (float& value : values)
			value = random.Centred();
		const float centre = position == 0 ? 1.5f : -1.5f;
		values[0] += centre;
		values[1] -= centre;
		return values;
	}

	std::vector<Row> PromptedRows(Random& random, int perPosition) {
		std::vector<Row> rows;
		for (int i = 0; i < perPosition; ++i) {
			rows.push_back({ ClusterNote(random, 0), 0 });
			rows.push_back({ ClusterNote(random, 4), 4 });
		}

		return rows;
	}

	Model TrainedModel(Random& random) {
		return Fit(PromptedRows(random, 40));
	}

	SongNote Played(Random& random, std::uint8_t played, std::uint8_t selected) {
		SongNote note{};
		note.features.values = ClusterNote(random, played);
		note.charted = true;
		note.manualPosition = true;
		note.position = selected;
		return note;
	}

	std::vector<SongNote> Song(Random& random, std::size_t count, std::uint8_t position) {
		std::vector<SongNote> notes;
		for (std::size_t i = 0; i < count; ++i)
			notes.push_back(Played(random, position, position));
		return notes;
	}
}

TEST(PickupSessionProfile, ConsistentManualSongAddsItsNotes) {
	Random random{};
	const Model model = TrainedModel(random);
	ASSERT_TRUE(model.trained);
	Pool pool{};

	const SongResult result = CollectSong(model, Song(random, 12, 4), pool);

	EXPECT_EQ(result.verdict, Verdict::Added);
	EXPECT_GE(result.added, 10u);
	EXPECT_EQ(pool.rows[4].size(), result.added);
	EXPECT_TRUE(pool.rows[0].empty());
}

TEST(PickupSessionProfile, AutoChosenPositionNeverLabelsRows) {
	Random random{};
	const Model model = TrainedModel(random);
	auto notes = Song(random, 20, 4);
	for (auto& note : notes)
		note.manualPosition = false;
	Pool pool{};

	EXPECT_EQ(CollectSong(model, notes, pool).verdict, Verdict::TooFewNotes);
	EXPECT_TRUE(pool.rows[4].empty());
}

TEST(PickupSessionProfile, UnchartedAbstainedAndOutOfSetNotesAreSkipped) {
	Random random{};
	const Model model = TrainedModel(random);
	auto notes = Song(random, 30, 0);
	for (std::size_t i = 0; i < notes.size(); ++i) {
		if (i % 3 == 0)
			notes[i].charted = false;
		else if (i % 3 == 1)
			notes[i].features.reason = Abstain::Clipped;
		else
			notes[i].features.values.fill(40.0f);
	}
	Pool pool{};

	const SongResult result = CollectSong(model, notes, pool);

	EXPECT_EQ(result.eligible, 0u);
	EXPECT_TRUE(pool.rows[0].empty());
}

// The control: notes played over the bridge while the neck stayed selected must not teach the neck class.
TEST(PickupSessionProfile, DisagreeingSongIsRejectedWhole) {
	Random random{};
	const Model model = TrainedModel(random);
	std::vector<SongNote> notes;
	for (int i = 0; i < 30; ++i)
		notes.push_back(Played(random, i % 5 < 2 ? 4 : 0, 0));
	Pool pool{};

	const SongResult result = CollectSong(model, notes, pool);

	EXPECT_EQ(result.verdict, Verdict::Disagreed);
	EXPECT_GT(result.disagreeing, 0u);
	EXPECT_TRUE(pool.rows[0].empty());
	EXPECT_TRUE(pool.rows[4].empty());
}

TEST(PickupSessionProfile, UntrainedModelCollectsNothing) {
	Random random{};
	Pool pool{};

	EXPECT_EQ(CollectSong(Model{}, Song(random, 20, 0), pool).verdict, Verdict::Untrained);
	EXPECT_TRUE(pool.rows[0].empty());
}

TEST(PickupSessionProfile, PoolIsCappedAndReplacesTheOldestRows) {
	Pool pool{};
	FeatureVector values{};
	for (std::size_t i = 0; i < kMaximumRowsPerPosition + 2; ++i) {
		values[0] = static_cast<float>(i);
		AddToPool(pool, 1, values);
	}

	ASSERT_EQ(pool.rows[1].size(), kMaximumRowsPerPosition);
	EXPECT_FLOAT_EQ(pool.rows[1][0][0], static_cast<float>(kMaximumRowsPerPosition));
	EXPECT_FLOAT_EQ(pool.rows[1][1][0], static_cast<float>(kMaximumRowsPerPosition + 1));
	EXPECT_FLOAT_EQ(pool.rows[1][2][0], 2.0f);
}

TEST(PickupSessionProfile, PoolRowsFitAtLowerWeight) {
	Random random{};
	std::vector<Row> prompted;
	for (int i = 0; i < 10; ++i) {
		prompted.push_back({ ClusterNote(random, 0), 0 });
		prompted.push_back({ ClusterNote(random, 4), 4 });
	}
	Pool pool{};
	AddToPool(pool, 4, ClusterNote(random, 4));

	const auto rows = WithPool(prompted, pool);

	ASSERT_EQ(rows.size(), prompted.size() + 1);
	EXPECT_FLOAT_EQ(rows.back().weight, kPoolWeight);
	EXPECT_EQ(rows.back().position, 4);
	EXPECT_TRUE(Fit(rows).trained);
}

TEST(PickupSessionProfile, AutoNeedsTheTrainingWeightOnEveryPosition) {
	Random random{};
	auto prompted = PromptedRows(random, static_cast<int>(kWeightForAuto) - 1);
	const Model model = Fit(prompted);
	ASSERT_TRUE(model.trained);
	const Pool pool{};

	EXPECT_FALSE(AutoAvailable(model, prompted, pool));

	prompted.push_back({ ClusterNote(random, 0), 0 });
	EXPECT_FALSE(AutoAvailable(model, prompted, pool));

	prompted.push_back({ ClusterNote(random, 4), 4 });
	EXPECT_TRUE(AutoAvailable(model, prompted, pool));
	EXPECT_FALSE(AutoAvailable(Model{}, prompted, pool));
}

TEST(PickupSessionProfile, AutoNeedsAcceptedSongsOnEveryPosition) {
	Random random{};
	const auto prompted = PromptedRows(random, 10);
	const Model model = Fit(prompted);
	ASSERT_TRUE(model.trained);
	Pool pool{};

	for (std::size_t song = 0; song + 1 < kSongsForAuto; ++song) {
		ASSERT_EQ(CollectSong(model, Song(random, 12, 0), pool).verdict, Verdict::Added);
		ASSERT_EQ(CollectSong(model, Song(random, 12, 4), pool).verdict, Verdict::Added);
	}
	EXPECT_EQ(pool.acceptedSongs[0], kSongsForAuto - 1);
	EXPECT_FALSE(AutoAvailable(model, prompted, pool));

	ASSERT_EQ(CollectSong(model, Song(random, 12, 0), pool).verdict, Verdict::Added);
	EXPECT_FALSE(AutoAvailable(model, prompted, pool));

	ASSERT_EQ(CollectSong(model, Song(random, 12, 4), pool).verdict, Verdict::Added);
	EXPECT_TRUE(AutoAvailable(model, prompted, pool));
}

TEST(PickupSessionProfile, RejectedAndShortSongsDoNotCount) {
	Random random{};
	const auto prompted = PromptedRows(random, 10);
	const Model model = Fit(prompted);
	Pool pool{};

	for (std::size_t song = 0; song < kSongsForAuto + 2; ++song) {
		std::vector<SongNote> disagreeing;
		for (int i = 0; i < 30; ++i)
			disagreeing.push_back(Played(random, i % 2 == 0 ? 4 : 0, 0));
		ASSERT_EQ(CollectSong(model, disagreeing, pool).verdict, Verdict::Disagreed);
		ASSERT_EQ(CollectSong(model, Song(random, kMinimumJudgedNotes - 1, 0), pool).verdict, Verdict::TooFewNotes);
	}

	EXPECT_EQ(pool.acceptedSongs[0], 0u);
	EXPECT_TRUE(pool.rows[0].empty());
	EXPECT_FALSE(AutoAvailable(model, prompted, pool));
}

TEST(PickupSessionProfile, SongWhileAutoPausedForChangedInputIsRejected) {
	Random random{};
	const Model model = TrainedModel(random);
	auto notes = Song(random, 12, 4);
	Pool control{};
	ASSERT_EQ(CollectSong(model, notes, control).verdict, Verdict::Added);

	notes.back().inputChanged = true;
	Pool pool{};
	const SongResult result = CollectSong(model, notes, pool);

	EXPECT_EQ(result.verdict, Verdict::InputChanged);
	EXPECT_EQ(result.added, 0u);
	EXPECT_TRUE(pool.rows[4].empty());
	EXPECT_EQ(pool.acceptedSongs[4], 0u);
}

// Notes the live guard explained as another fingering neither train the position nor count against the song.
TEST(PickupSessionProfile, AlternateFingeringNotesAreNotProfiled) {
	Random random{};
	const Model model = TrainedModel(random);
	std::vector<SongNote> notes;
	for (int i = 0; i < 30; ++i)
		notes.push_back(Played(random, i % 5 < 2 ? 4 : 0, 0));
	Pool control{};
	ASSERT_EQ(CollectSong(model, notes, control).verdict, Verdict::Disagreed);

	for (int i = 0; i < 30; ++i)
		notes[static_cast<std::size_t>(i)].alternateFingering = i % 5 < 2;
	Pool pool{};
	const SongResult result = CollectSong(model, notes, pool);

	EXPECT_EQ(result.verdict, Verdict::Added);
	EXPECT_EQ(result.disagreeing, 0u);
	EXPECT_EQ(result.added, pool.rows[0].size());
	EXPECT_LE(result.added, 18u);
	EXPECT_TRUE(pool.rows[4].empty());
}
