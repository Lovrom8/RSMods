// The scoring totals read out of the game's counters, laid out byte by byte as the game keeps them.
#include "NoteData.h"

#include <array>
#include <cstring>

namespace {
	template <typename NoteData>
	class Counters {
	public:
		Counters& Put(size_t offset, int32_t value) {
			std::memcpy(bytes_.data() + offset, &value, sizeof(value));
			return *this;
		}

		NoteData Read() const {
			NoteData data;
			std::memcpy(&data, bytes_.data(), sizeof(data));
			return data;
		}

	private:
		std::array<unsigned char, sizeof(NoteData)> bytes_{};
	};
}

TEST(NoteData, ScoreAttackCountsChordsWithSingleNotes) {
	const auto data = Counters<ScoreAttackNoteData>().Put(0x4C, 42).Put(0x50, 0).Put(0x5C, 12).Put(0x60, 6).Read();

	EXPECT_EQ(data.getTotalHits(), 54);
	EXPECT_EQ(data.getTotalMisses(), 6);
	EXPECT_EQ(data.getTotalNotes(), 60);
	EXPECT_FLOAT_EQ(data.getAccuracy(), 90.f);
}

TEST(NoteData, ScoreAttackWithOnlyChords) {
	EXPECT_FLOAT_EQ(Counters<ScoreAttackNoteData>().Put(0x5C, 3).Put(0x60, 1).Read().getAccuracy(), 75.f);
	EXPECT_FLOAT_EQ(Counters<ScoreAttackNoteData>().Put(0x60, 1).Read().getAccuracy(), 0.f);
}

TEST(NoteData, ScoreAttackFieldsAfterTheChordsKeepTheirPlace) {
	EXPECT_EQ(sizeof(ScoreAttackNoteData), 0xF0u);
}

TEST(NoteData, LearnASongTotals) {
	const auto data = Counters<LearnASongNoteData>().Put(0x30, 80).Put(0x40, 5).Read();

	EXPECT_EQ(data.getTotalHits(), 80);
	EXPECT_EQ(data.getTotalMisses(), 5);
	EXPECT_NEAR(data.getAccuracy(), 94.12f, 0.01f);
}

TEST(NoteData, NothingPlayedYetIsFullAccuracy) {
	EXPECT_FLOAT_EQ(LearnASongNoteData{}.getAccuracy(), 100.f);
	EXPECT_FLOAT_EQ(ScoreAttackNoteData{}.getAccuracy(), 100.f);
}
