#include "PickupSession.hpp"
#include "Framework/Tests/UnitTests/PickupSynthetic.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {
	using namespace PickupSession;
	using PickupSynthetic::kPickupMm;

	constexpr std::uint32_t kRate = 48000;
	constexpr std::uint32_t kGuitar = 1;
	constexpr std::uint8_t kNeckSlot = 0;
	constexpr std::uint8_t kBridgeSlot = 2;
	constexpr std::array<int, 6> kStandard{ 40, 45, 50, 55, 59, 64 };
	// The capture reaches the worker this long after the charted time.
	constexpr double kLatency = 0.04;

	// Prompted training of a three-way guitar: neck, middle and bridge are physical positions 0, 2 and 4.
	PickupTrainingFile::TrainingFile Trained(std::size_t perPosition) {
		PickupSynthetic::Random random{};
		PickupPositionModel::Extractor extractor{};
		PickupTrainingFile::TrainingFile file{};
		auto& training = PickupTrainingFile::FindOrAdd(file, kGuitar);
		constexpr std::array<std::size_t, 3> kPhysical{ 0, 2, 4 };
		for (std::size_t slot = 0; slot < kPhysical.size(); ++slot) {
			for (std::size_t i = 0; i < perPosition; ++i) {
				const auto features = PickupSynthetic::RandomNote(extractor, random, static_cast<std::uint8_t>(slot));
				if (features.reason == PickupPositionModel::Abstain::None)
					PickupTrainingFile::AddPromptedRow(training, kPhysical[slot], features.values);
			}
		}

		return file;
	}

	// Fitted once: each case gets its own copy.
	const PickupTrainingFile::TrainingFile& FullyTrained() {
		static const auto trained = Trained(36);
		return trained;
	}

	Config ThreeWay(std::uint8_t slot, bool autoOn) {
		return { kGuitar, SwitchType::ThreeWay, slot, false, autoOn, true };
	}

	struct Song {
		std::vector<PickupSongNotes::Target> targets;
		std::vector<float> samples;
	};

	// Single notes 0.7 s apart on random strings and frets, all played over one pickup.
	Song Played(std::size_t notes, float pickupMm, std::uint32_t seed) {
		PickupSynthetic::Random random{ seed };
		Song song;
		song.samples.assign(static_cast<std::size_t>((1.0 + notes * 0.7 + 1.0) * kRate), 0.0f);
		for (float& sample : song.samples)
			sample = (random.Uniform() - 0.5f) * 2e-4f;

		for (std::size_t n = 0; n < notes; ++n) {
			const int string = random.Below(6);
			const int fret = random.Below(13);
			const float time = 1.0f + 0.7f * static_cast<float>(n);
			song.targets.push_back({ time, string, fret, false });

			PickupSynthetic::Pluck pluck{};
			pluck.f0 = PickupSynthetic::FrettedF0(string, fret);
			pluck.lengthMm = PickupPositionModel::VibratingLengthMm(PickupSynthetic::kScaleMm, fret);
			pluck.pickupMm = pickupMm;
			pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
			const auto note = PickupSynthetic::PluckedNote(pluck, random);
			const auto onset = static_cast<std::size_t>((time + kLatency) * kRate);
			for (std::size_t i = 0; i < note.size(); ++i)
				song.samples[onset + i] += note[i];
		}

		return song;
	}

	// Feeds the song through the segmenter as the worker does; returns the note index of the first switch.
	std::optional<std::size_t> PlaySong(Session& session, const Song& song) {
		session.BeginSong(song.targets, kStandard);
		PickupNotes::Segmenter segmenter(kRate);
		std::optional<std::size_t> firstSwitch;
		std::size_t note = 0;
		constexpr std::size_t kBlock = 480;
		for (std::size_t at = 0; at < song.samples.size(); at += kBlock) {
			const std::size_t count = (std::min)(kBlock, song.samples.size() - at);
			const double clock = static_cast<double>(at + count) / kRate - kLatency;
			segmenter.Append(std::span<const float>(song.samples).subspan(at, count), clock, [&](const PickupNotes::Segment& segment) {
				if (session.OnSegment(segment, kRate) && !firstSwitch)
					firstSwitch = note;
				++note;
			});
		}

		return firstSwitch;
	}
}

TEST(PickupSession, AutoSwitchesToThePickupThePlayerUses) {
	Session session(FullyTrained());
	session.Configure(ThreeWay(kNeckSlot, true));
	ASSERT_TRUE(session.CurrentProgress().trained);
	ASSERT_TRUE(session.CurrentProgress().autoAvailable);

	const auto firstSwitch = PlaySong(session, Played(20, kPickupMm[kBridgeSlot], 5u));
	ASSERT_TRUE(firstSwitch);
	EXPECT_LE(*firstSwitch, 8u);
}

TEST(PickupSession, AutoOffNeverSwitches) {
	Session session(FullyTrained());
	session.Configure(ThreeWay(kNeckSlot, false));
	EXPECT_FALSE(PlaySong(session, Played(12, kPickupMm[kBridgeSlot], 5u)));
}

// Fewer than 30 prompted notes and no accepted songs: Auto stays locked even when the player turned it on.
TEST(PickupSession, AutoStaysLockedUntilEveryPositionIsReady) {
	Session session(Trained(12));
	session.Configure(ThreeWay(kNeckSlot, true));
	ASSERT_TRUE(session.CurrentProgress().trained);
	EXPECT_FALSE(session.CurrentProgress().autoAvailable);
	EXPECT_FALSE(PlaySong(session, Played(12, kPickupMm[kBridgeSlot], 5u)));
}

// Notes on a position the player chose train the pool; the same notes on a position Auto chose never do.
TEST(PickupSession, OnlyHandChosenPositionsLabelTheSongPool) {
	Session byHand(FullyTrained());
	byHand.Configure(ThreeWay(kBridgeSlot, false));
	PlaySong(byHand, Played(12, kPickupMm[kBridgeSlot], 7u));
	const auto accepted = byHand.EndSong();
	EXPECT_EQ(accepted.profile.verdict, PickupSessionProfile::Verdict::Added);
	EXPECT_TRUE(byHand.TakeTrainingChanged());
	EXPECT_EQ(byHand.CurrentProgress().slot[kBridgeSlot].songs, 1u);
	EXPECT_FALSE(byHand.Stored().instruments.front().positions[4].song.empty()) << "the bridge is physical position 4";

	Session byAuto(FullyTrained());
	auto config = ThreeWay(kBridgeSlot, true);
	config.autoChosen = true;
	byAuto.Configure(config);
	PlaySong(byAuto, Played(12, kPickupMm[kBridgeSlot], 7u));
	EXPECT_NE(byAuto.EndSong().profile.verdict, PickupSessionProfile::Verdict::Added);
	EXPECT_FALSE(byAuto.TakeTrainingChanged());
}

// The player says neck but plays the bridge: the song disagrees with the model and adds nothing.
TEST(PickupSession, SongAgainstTheChosenPositionIsRejected) {
	Session session(FullyTrained());
	session.Configure(ThreeWay(kNeckSlot, false));
	PlaySong(session, Played(12, kPickupMm[kBridgeSlot], 9u));
	EXPECT_EQ(session.EndSong().profile.verdict, PickupSessionProfile::Verdict::Disagreed);
	EXPECT_FALSE(session.TakeTrainingChanged());
}

// An onset that no charted note is near never reaches the model.
TEST(PickupSession, NotesOffTheChartAreIgnored) {
	Session session(FullyTrained());
	session.Configure(ThreeWay(kNeckSlot, true));
	Song song = Played(10, kPickupMm[kBridgeSlot], 5u);
	for (auto& target : song.targets)
		target.time += 0.35f;
	EXPECT_FALSE(PlaySong(session, song));
	EXPECT_EQ(session.EndSong().charted, 0u);
}

TEST(PickupSession, IneligibleInstrumentIsNeverFitted) {
	Session session(FullyTrained());
	auto config = ThreeWay(kNeckSlot, true);
	config.eligible = false;
	session.Configure(config);
	EXPECT_FALSE(session.CurrentProgress().trained);
}

namespace {
	std::vector<PickupSongNotes::Target> GhostTargets() {
		std::vector<PickupSongNotes::Target> targets;
		for (const auto& block : PickupGhostChart::kBlocks) {
			for (const auto& cell : PickupGhostChart::kCells)
				targets.push_back({ block.firstNote + cell.offset, cell.string, cell.fret, false });
		}

		return targets;
	}

	// Each block's count-in and notes, played over the neck, middle and bridge combs of a three-way guitar.
	void PlayGhost(Session& session, const std::vector<PickupSongNotes::Target>& targets) {
		session.BeginSong(targets, kStandard);
		PickupSynthetic::Random random{ 404u };
		for (std::size_t b = 0; b < PickupGhostChart::kBlocks.size(); ++b) {
			const double start = PickupGhostChart::kBlocks[b].firstNote - 2.0;
			std::vector<float> samples(static_cast<std::size_t>(57.0 * kRate));
			for (float& sample : samples)
				sample = (random.Uniform() - 0.5f) * 2e-4f;

			for (const auto& cell : PickupGhostChart::kCells) {
				PickupSynthetic::Pluck pluck{};
				pluck.f0 = PickupSynthetic::FrettedF0(cell.string, cell.fret);
				pluck.lengthMm = PickupPositionModel::VibratingLengthMm(PickupSynthetic::kScaleMm, cell.fret);
				pluck.pickupMm = kPickupMm[b];
				pluck.pluckMm = 70.0f + 70.0f * random.Uniform();
				const auto note = PickupSynthetic::PluckedNote(pluck, random);
				const auto onset = static_cast<std::size_t>((2.0 + cell.offset + kLatency) * kRate);
				for (std::size_t i = 0; i < note.size(); ++i)
					samples[onset + i] += note[i];
			}

			PickupNotes::Segmenter segmenter(kRate);
			constexpr std::size_t kBlock = 4096;
			for (std::size_t at = 0; at < samples.size(); at += kBlock) {
				const std::size_t count = (std::min)(kBlock, samples.size() - at);
				const double clock = start + static_cast<double>(at + count) / kRate - kLatency;
				const auto block = std::span<const float>(samples).subspan(at, count);
				session.OnSamples(block, clock, kRate);
				segmenter.Append(block, clock, [&](const PickupNotes::Segment& segment) { session.OnSegment(segment, kRate); });
			}
		}
	}
}

TEST(PickupSession, ArmedGhostSongTrainsEveryPosition) {
	Session session(PickupTrainingFile::TrainingFile{});
	session.Configure(ThreeWay(kNeckSlot, false));
	ASSERT_FALSE(session.CurrentProgress().trained);
	session.ArmGhost();

	PlayGhost(session, GhostTargets());
	ASSERT_TRUE(session.Ghost());
	session.EndSong();

	EXPECT_TRUE(session.TakeTrainingChanged());
	const auto ghost = session.TakeGhostResult();
	ASSERT_TRUE(ghost);
	EXPECT_EQ(ghost->notes.size(), 108u);
	for (const std::size_t physical : { 0u, 2u, 4u }) {
		EXPECT_GE(ghost->rows[physical], 30u) << "position " << physical;
		EXPECT_TRUE(ghost->stored[physical]);
		EXPECT_EQ(session.Stored().instruments.front().positions[physical].prompted.size(), ghost->rows[physical]);
	}
	for (const auto& noise : ghost->noise)
		EXPECT_NEAR(static_cast<double>(noise.size()), 1.2 * kRate, 4096.0);

	EXPECT_TRUE(session.CurrentProgress().trained);
	EXPECT_TRUE(session.CurrentProgress().autoAvailable);
	EXPECT_FALSE(session.GhostArmed()) << "one action trains once";
}

TEST(PickupSession, GhostSongWithoutTheActionTrainsNothing) {
	Session session(PickupTrainingFile::TrainingFile{});
	session.Configure(ThreeWay(kNeckSlot, false));
	PlayGhost(session, GhostTargets());
	EXPECT_FALSE(session.Ghost());
	session.EndSong();
	EXPECT_FALSE(session.TakeTrainingChanged());
	EXPECT_FALSE(session.TakeGhostResult());
}

TEST(PickupSession, ArmedTrainingWaitsForTheGhostChart) {
	Session session(PickupTrainingFile::TrainingFile{});
	session.Configure(ThreeWay(kNeckSlot, false));
	session.ArmGhost();
	auto targets = GhostTargets();
	targets[40].fret += 1;
	session.BeginSong(targets, kStandard);
	EXPECT_FALSE(session.Ghost());
	EXPECT_TRUE(session.GhostArmed());
}

TEST(PickupSession, StatusLineNamesWhatStillLocksAuto) {
	Progress progress{};
	EXPECT_EQ(StatusLine(progress, SwitchType::ThreeWay), "Not trained yet");

	progress.trained = true;
	progress.slots = 3;
	progress.slot[0] = { 30.0f, 0, true };
	progress.slot[1] = { 0.0f, 0, false };
	progress.slot[2] = { 12.0f, 1, false };
	EXPECT_EQ(StatusLine(progress, SwitchType::ThreeWay), "Bridge: 1 of 3 songs");

	progress.autoAvailable = true;
	EXPECT_EQ(StatusLine(progress, SwitchType::ThreeWay), "Auto ready");
}
