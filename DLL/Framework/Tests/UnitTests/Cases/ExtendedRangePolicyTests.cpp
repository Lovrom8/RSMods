// Extended Range retries stop after a fixed number of unreadable tuning reads, and the colour scheme follows song,
// then tuner, then lesson.
#include "GameReads/ExtendedRangeReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"
#include "StringState.h"
#include "GameState.hpp"

using namespace ExtendedRangePolicy;

TEST(ExtendedRangePolicy, SplitSongSurvivesOnlyWithTheSameLiveCharts) {
	const GameState::SplitCharts charts{ 849150976, 849150624 };
	using GameState::KeepSplitSong;
	EXPECT_TRUE(KeepSplitSong("Split_Game", {}, charts));
	EXPECT_FALSE(KeepSplitSong("Split_Game", {}, { 0, 0 }));
	EXPECT_FALSE(KeepSplitSong("SelectionListDialog", {}, charts));

	for (auto menu : { "SelectionListDialog", "where are we actually", "SplitDuet_Pause", "Split_Game" })
		EXPECT_TRUE(KeepSplitSong(menu, charts, charts));

	EXPECT_FALSE(KeepSplitSong("", charts, { charts[0], 0 }));
	EXPECT_FALSE(KeepSplitSong("", charts, { charts[0] + 1, charts[1] }));
	EXPECT_FALSE(KeepSplitSong("", charts, { charts[0], charts[1] + 1 }));
	for (auto menu : { "Duet_SongReview", "H2H_SongReview", "LearnASong_PreSongTunerMP", "MP_Options", "MainMenu" })
		EXPECT_FALSE(KeepSplitSong(menu, charts, charts));
}

TEST(ExtendedRangePolicy, RetryBound) {
	EXPECT_TRUE(DecideDetection(true, 0) == DetectionOutcome::Accept) << "resolved read accepts on the first try";
	EXPECT_TRUE(DecideDetection(true, kMaxFailedReads) == DetectionOutcome::Accept) << "resolved read accepts even after failures";
	EXPECT_TRUE(DecideDetection(false, 1) == DetectionOutcome::Retry) << "first unresolved read retries";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads - 1) == DetectionOutcome::Retry) << "last retry inside the bound retries";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads) == DetectionOutcome::GiveUp) << "read at the bound gives up";
	EXPECT_TRUE(DecideDetection(false, kMaxFailedReads + 50) == DetectionOutcome::GiveUp) << "reads past the bound keep giving up";
}

TEST(ExtendedRangePolicy, SchemeChoice) {
	EXPECT_TRUE(ChooseScheme(false, true, true, true, true, true) == SchemeChoice::Untouched) << "no owned scheme leaves the table alone";
	EXPECT_TRUE(ChooseScheme(true, false, false, false, false, false) == SchemeChoice::Untouched) << "nothing attempted leaves the table alone";
	EXPECT_TRUE(ChooseScheme(true, true, true, false, false, false) == SchemeChoice::Extended) << "song in extended range selects extended";
	EXPECT_TRUE(ChooseScheme(true, true, false, false, false, false) == SchemeChoice::Default) << "song out of extended range selects default";
	EXPECT_TRUE(ChooseScheme(true, true, false, true, true, true) == SchemeChoice::Default) << "song beats a tuner and a lesson";
	EXPECT_TRUE(ChooseScheme(true, false, false, true, true, false) == SchemeChoice::Extended) << "tuner in extended range selects extended";
	EXPECT_TRUE(ChooseScheme(true, false, false, true, false, false) == SchemeChoice::Default) << "tuner out of extended range selects default";
	EXPECT_TRUE(ChooseScheme(true, false, false, false, false, true) == SchemeChoice::Default) << "lesson selects default";
	EXPECT_EQ(SchemeChoice::Extended, ChooseScheme(false, false, false, false, false, false, true)) << "manual override on works even without ownsScheme";
	EXPECT_EQ(SchemeChoice::Default, ChooseScheme(true, true, true, true, true, true, false)) << "manual override off beats song, tuner and lesson";
	EXPECT_EQ(SchemeChoice::Extended, ChooseScheme(true, true, false, false, false, false, true)) << "manual override on beats song default";
}

TEST(ExtendedRangePolicy, SummarizeTuningHandlesBassPaddingAndDrop) {
	// 6-string Drop B (-5, -3, -3, -3, -3, -3)
	const std::array<unsigned char, 6> dropB{ 251, 253, 253, 253, 253, 253 };
	const auto guitarDropB = SummarizeTuning(dropB, false, true);
	EXPECT_EQ(-5, guitarDropB.lowest);
	EXPECT_TRUE(guitarDropB.dropTuning);
	EXPECT_FALSE(guitarDropB.bass4);

	// 4-string bass Drop B with unconfigured top two strings (0, 0)
	const std::array<unsigned char, 6> paddedBassDropB{ 251, 253, 253, 253, 0, 0 };
	const auto fixedBass = SummarizeTuning(paddedBassDropB, false, true);
	EXPECT_EQ(-5, fixedBass.lowest);
	EXPECT_TRUE(fixedBass.dropTuning);
	EXPECT_TRUE(fixedBass.bass4);

	// Same tuning on bass path even with FixBassTuning off
	const auto bassPath = SummarizeTuning(paddedBassDropB, true, false);
	EXPECT_EQ(-5, bassPath.lowest);
	EXPECT_TRUE(bassPath.dropTuning);
	EXPECT_TRUE(bassPath.bass4);

	// On guitar path with FixBassTuning off, top two zeros prevent drop match
	const auto unfixed = SummarizeTuning(paddedBassDropB, false, false);
	EXPECT_EQ(-5, unfixed.lowest);
	EXPECT_FALSE(unfixed.dropTuning);
	EXPECT_FALSE(unfixed.bass4);

	// 4-string bass +7 with 0, 0 padding: bass4 ignores top two strings so lowest is +7
	const std::array<unsigned char, 6> bassHigh{ 7, 7, 7, 7, 0, 0 };
	const auto highBass = SummarizeTuning(bassHigh, true, false);
	EXPECT_EQ(7, highBass.lowest);
	EXPECT_FALSE(highBass.dropTuning);
	EXPECT_TRUE(highBass.bass4);
}

TEST(ExtendedRangePolicy, ExtendedTunerPegsFollowTheEnabledString) {
	for (int state : { PegsTuning, PegsInTune, PegsNotInTune }) {
		EXPECT_TRUE(UseStringForPeg(true, 1, state));
		EXPECT_FALSE(UseStringForPeg(true, 0, state));
		EXPECT_FALSE(UseStringForPeg(false, 1, state));
	}

	for (int state : { Enabled, Glow, PegsReset, PegsInactive, Text, BodyNorm })
		EXPECT_FALSE(UseStringForPeg(true, 1, state));
}

TEST(ExtendedRangePolicy, PreSongTunerCanSwitchWithoutSongPlayer) {
	EXPECT_FALSE(CanSelectScheme(false, false));
	EXPECT_TRUE(CanSelectScheme(true, false));
	EXPECT_TRUE(CanSelectScheme(false, true));

	StableReading tuner;
	for (const bool extended : { true, false }) {
		EXPECT_FALSE(tuner.Feed(true, extended));
		const bool settled = tuner.Feed(true, extended);
		const auto choice = ChooseScheme(true, false, false, settled, extended, false);
		EXPECT_EQ(extended ? SchemeChoice::Extended : SchemeChoice::Default, choice);
	}
}

TEST(ExtendedRangePolicy, StableReading) {
	StableReading reading;
	EXPECT_FALSE(reading.Feed(true, true)) << "one read alone isn't settled";
	EXPECT_TRUE(reading.Feed(true, true)) << "a second matching read settles it";
	EXPECT_TRUE(reading.Feed(true, true)) << "it stays settled while reads keep matching";

	EXPECT_FALSE(reading.Feed(true, false)) << "a different answer isn't settled on its first read";
	EXPECT_TRUE(reading.Feed(true, false)) << "the different answer settles on its second read";

	EXPECT_FALSE(reading.Feed(false, false)) << "an unresolved read never settles";
	EXPECT_FALSE(reading.Feed(true, false)) << "an unresolved read starts over";
	EXPECT_TRUE(reading.Feed(true, false)) << "and two resolved reads settle again";

	reading.Reset();
	EXPECT_FALSE(reading.Feed(true, false)) << "a reset tuner starts over";
}

TEST(ExtendedRangePolicy, StandardGuitar) {
	for (unsigned lane = 0; lane < 6; ++lane)
		EXPECT_EQ(lane, ColorSlot(lane, false));
}

TEST(ExtendedRangePolicy, SevenStringGuitar) {
	const unsigned expected[] = { 6, 0, 1, 2, 3, 4, 5 };
	for (unsigned lane = 0; lane < 7; ++lane)
		EXPECT_EQ(expected[lane], ColorSlot(lane, true));
}

TEST(ExtendedRangePolicy, ToggleOffRestoresLowE) {
	EXPECT_EQ(6u, ColorSlot(0, true));
	EXPECT_EQ(0u, ColorSlot(0, false));
}

TEST(ExtendedRangePolicy, FiveStringBass) {
	const unsigned expected[] = { 6, 0, 1, 2, 3 };
	for (unsigned lane = 0; lane < 5; ++lane)
		EXPECT_EQ(expected[lane], ColorSlot(lane, true));
}

TEST(ExtendedRangePolicy, ManualToggleAfterStandardDetection) {
	EXPECT_FALSE(UseSongColors(false, true, false, false));
	EXPECT_FALSE(UseSongColors(true, false, false, false));
	EXPECT_TRUE(UseSongColors(true, true, false, false));
	EXPECT_TRUE(UseSongColors(true, false, true, false));
	EXPECT_TRUE(UseSongColors(true, false, false, true));
}

TEST(ExtendedRangePolicy, SharedRampSurvivesBothToggleDirections) {
	for (bool extended : { false, true, false }) {
		const auto choice = ChooseScheme(true, true, extended, false, false, false);
		EXPECT_EQ(extended ? SchemeChoice::Extended : SchemeChoice::Default, choice);
		EXPECT_TRUE(UseSongColors(true, true, false, false));
		EXPECT_TRUE(UseSongColors(true, false, true, false));
		EXPECT_FALSE(UseSongColors(true, false, false, false));
	}
}

TEST(ExtendedRangePolicy, PlayerSelectorsAreIndependent) {
	FakeGameMemory game;
	constexpr unsigned manager = 0x40000000;
	game.Put(manager + 0x348, 0u);
	game.Put(manager + 0x34C, 1u);
	game.PutPointer(manager + Enabled, 0x41000000);
	game.PutPointer(manager + Enabled + 0x2A0, 0x42000000);

	auto firstString = [&](unsigned player) {
		const int mode = ExtendedRangeReads::ModeOf(game, manager, player);
		return ExtendedRangeReads::StockColor(game, manager, mode, 0, Enabled);
	};
	EXPECT_EQ(0x41000000u, firstString(0));
	EXPECT_EQ(0x42000000u, firstString(1));

	game.Put(manager + 0x348, 1u);
	EXPECT_EQ(0x42000000u, firstString(0));
	game.Put(manager + 0x348, 2u);
	EXPECT_EQ(0u, firstString(0));
	EXPECT_EQ(0x42000000u, firstString(1));
}

TEST(ExtendedRangePolicy, ExtraStringsNeverIndexTheNextState) {
	FakeGameMemory game;
	constexpr unsigned manager = 0x40000000;
	game.PutPointer(manager + Disabled, 0x41000000);
	game.PutPointer(manager + Disabled + 4, 0x42000000);
	EXPECT_EQ(0x41000000u, ExtendedRangeReads::StockColor(game, manager, 0, 0, Disabled));
	EXPECT_EQ(0u, ExtendedRangeReads::StockColor(game, manager, 0, 6, Enabled));
	EXPECT_EQ(0u, ExtendedRangeReads::StockColor(game, manager, 0, 7, Enabled));
}

TEST(ExtendedRangePolicy, FreshSongAfterDrop) {
	EXPECT_TRUE(IsLowEnough(-6, true, -5, true));
	EXPECT_FALSE(IsLowEnough(-6, true, -5, false));
	EXPECT_FALSE(NewChart(10, 10));
	EXPECT_FALSE(NewChart(10, 0));
	EXPECT_TRUE(NewChart(10, 11));
	EXPECT_FALSE(IsLowEnough(0, false, -5, true));
	EXPECT_TRUE(IsLowEnough(-9, true, -5, false));
}

TEST(ExtendedRangePolicy, LessonDrawsWithoutSongPlayer) {
	EXPECT_TRUE(CanSelectScheme(false, false, true));
	EXPECT_EQ(SchemeChoice::Default, ChooseScheme(true, false, true, false, true, true));
}

TEST(ExtendedRangePolicy, OppositeTuningsUseSeparateGlowRows) {
	FakeGameMemory game;
	constexpr unsigned manager = 0x40000000;
	game.PutPointer(manager + 0x398, 0x41000000);
	game.PutPointer(manager + 0x638, 0x42000000);

	const std::array<unsigned char, 6> standard{};
	const std::array<unsigned char, 6> low{ 251, 251, 251, 251, 251, 251 };
	for (const bool tuner : { true, false }) {
		for (unsigned player = 0; player < 2; ++player) {
			const bool extended = (player == 1) == tuner;
			const int lowest = Lowest(extended ? low : standard, false);
			const unsigned mode = IsLowEnough(lowest, false, -5, false) ? 1u : 0u;
			game.Put(manager + ModeOffset(player), mode);
			const int selected = ExtendedRangeReads::ModeOf(game, manager, player);
			EXPECT_EQ(extended ? 0x42000000u : 0x41000000u,
				ExtendedRangeReads::StockColor(game, manager, selected, 0, Glow));
		}
	}
	EXPECT_EQ(7, Lowest({ 7, 7, 7, 7, 0, 0 }, true));
	EXPECT_EQ(0, Lowest({ 7, 7, 7, 7, 0, 0 }, false));
	EXPECT_EQ(DecideTuning(Lowest({ 7, 7, 7, 7, 0, 0 }, true), false, -5, false, 220), true);
	EXPECT_EQ(0, Lowest(standard, false));
}

TEST(ExtendedRangePolicy, TuningDecidedWithTheReference) {
	EXPECT_EQ(DecideTuning(-5, false, -5, false, 440), true) << "B standard at A440";
	EXPECT_EQ(DecideTuning(-4, false, -5, false, 440), false) << "C standard at A440";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 220), true) << "E standard at A220 sounds an octave lower";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 260), true) << "260 Hz still counts as an octave down";
	EXPECT_EQ(DecideTuning(0, false, -5, false, 261), false) << "above 260 Hz does not";
}

TEST(ExtendedRangePolicy, DropTuningsNeedTheSettingOrTwoMoreSemitones) {
	EXPECT_EQ(DecideTuning(-5, true, -5, true, 440), true) << "drop tuning with drop tunings on";
	EXPECT_EQ(DecideTuning(-5, true, -5, false, 440), false) << "drop tuning with drop tunings off";
	EXPECT_EQ(DecideTuning(-7, true, -5, false, 440), true) << "two semitones past the threshold the other strings qualify too";
}

// Issue #71: the game has no reference pitch in Disconnected mode, which turned Extended Range off for every song.
TEST(ExtendedRangePolicy, MissingReferenceKeepsALowTuningExtended) {
	EXPECT_EQ(DecideTuning(-5, false, -5, false, std::nullopt), true) << "B standard is low enough at any reference";
	EXPECT_EQ(DecideTuning(-3, true, -2, true, std::nullopt), true) << "so is Eb drop Db from D standard down";
}

TEST(ExtendedRangePolicy, MissingReferenceLeavesAHighTuningOpen) {
	EXPECT_EQ(DecideTuning(0, false, -5, false, std::nullopt), std::nullopt) << "E standard could still be an A220 bass chart";
	EXPECT_EQ(DecideTuning(-5, true, -5, false, std::nullopt), std::nullopt) << "a drop tuning that only qualifies an octave down";
}

TEST(ExtendedRangePolicy, MissingReferenceNeverContradictsAReadOne) {
	for (int lowest = -24; lowest <= 24; ++lowest) {
		for (const bool drop : { false, true }) {
			for (const bool allowDrop : { false, true }) {
				if (DecideTuning(lowest, drop, -5, allowDrop, std::nullopt) != true)
					continue;

				EXPECT_EQ(DecideTuning(lowest, drop, -5, allowDrop, 440), true) << lowest;
				EXPECT_EQ(DecideTuning(lowest, drop, -5, allowDrop, 220), true) << lowest;
			}
		}
	}
}

TEST(ExtendedRangePolicy, ColorPatchBatchLimitStaysBelowMaxSites) {
	constexpr size_t kTotalColorWrites = 12 * 6;
	EXPECT_GT(kTotalColorWrites, 64u);
	EXPECT_LE(kColorPatchBatchLimit, 64u);
	EXPECT_GT(kColorPatchBatchLimit, 0u);

	size_t batches = 0;
	size_t inBatch = 0;
	for (size_t i = 0; i < kTotalColorWrites; ++i) {
		if (inBatch >= kColorPatchBatchLimit) {
			++batches;
			inBatch = 0;
		}
		++inBatch;
	}
	if (inBatch > 0)
		++batches;

	EXPECT_EQ(2u, batches);
	EXPECT_LE(inBatch, 64u);
}

TEST(ExtendedRangePolicy, SelectRampVariantHandlesSoloAndSplitScreen) {
	EXPECT_EQ(RampVariant::NormalOnly, SelectRampVariant(false, 0, -1));
	EXPECT_EQ(RampVariant::ExtendedOnly, SelectRampVariant(false, 1, -1));
	EXPECT_EQ(RampVariant::NormalOnly, SelectRampVariant(false, -1, -1));
	EXPECT_EQ(RampVariant::NormalOnly, SelectRampVariant(true, 0, 0));
	EXPECT_EQ(RampVariant::ExtendedOnly, SelectRampVariant(true, 1, 1));
	EXPECT_EQ(RampVariant::Split, SelectRampVariant(true, 0, 1));
	EXPECT_EQ(RampVariant::Split, SelectRampVariant(true, 1, 0));
	EXPECT_EQ(RampVariant::ExtendedOnly, SelectRampVariant(true, -1, 1));
}

TEST(ExtendedRangePolicy, ClassifyRampFilenameAndLiveSession) {
	EXPECT_EQ(RampKind::Note, ClassifyRampFilename("assets/textures/note_gradient_map.dds"));
	EXPECT_EQ(RampKind::Note, ClassifyRampFilename("C:\\Game\\NOTE_GRADIENT_MAP.DDS"));
	EXPECT_EQ(RampKind::Additive, ClassifyRampFilename("textures/gradient_map_additive.dds"));
	EXPECT_EQ(RampKind::NotRamp, ClassifyRampFilename("textures/other.dds"));
	EXPECT_EQ(RampKind::NotRamp, ClassifyRampFilename(""));
	EXPECT_EQ(RampKind::NotRamp, ClassifyRampFilename(nullptr));

	EXPECT_FALSE(IsLiveSession(0, 0, false));
	EXPECT_TRUE(IsLiveSession(1, 0, false));
	EXPECT_TRUE(IsLiveSession(0, 2, false));
	EXPECT_TRUE(IsLiveSession(0, 0, true));
}

TEST(ExtendedRangePolicy, WalkTextureRampsDiscoversValidRampsAndStopsOnCycles) {
	FakeGameMemory game;
	uint32_t nextAddr = 0x100000u;
	auto alloc = [&](uint32_t size) {
		const uint32_t addr = nextAddr;
		nextAddr += (size + 0xFu) & ~0xFu;
		return addr;
	};

	const auto headAddr = alloc(4);
	const uint32_t vt54 = 0x011EA2A0u;
	const uint32_t vt50 = 0x011E8C58u;
	const uint32_t vtRd = 0x0121A688u;

	auto addNode = [&](uint32_t vt, const char* file, uint32_t w, uint32_t h, bool badOwner) {
		const auto node = alloc(0x50);
		const auto rendData = alloc(0x80);
		const auto d3d = alloc(0x10);
		game.Put<uint32_t>(node, vt);
		game.Put<uint32_t>(node + ExtendedRangeReads::TextureNodeLayout::kRendData, rendData);
		game.Put<uint32_t>(node + ExtendedRangeReads::TextureNodeLayout::kFile, 0u);
		game.Put<uint32_t>(node + ExtendedRangeReads::TextureNodeLayout::kPlatFile, 0u);
		if (file) {
			const auto strAddr = alloc(64);
			game.PutBytes(strAddr, file, std::strlen(file) + 1);
			game.Put<uint32_t>(node + ExtendedRangeReads::TextureNodeLayout::kFile, strAddr);
		}
		game.Put<uint32_t>(rendData, vtRd);
		game.Put<uint32_t>(rendData + ExtendedRangeReads::TextureNodeLayout::kRdOwner,
			badOwner ? node + 4u : node);
		game.Put<uint32_t>(rendData + ExtendedRangeReads::TextureNodeLayout::kRdWidth, w);
		game.Put<uint32_t>(rendData + ExtendedRangeReads::TextureNodeLayout::kRdHeight, h);
		game.Put<uint32_t>(rendData + ExtendedRangeReads::TextureNodeLayout::kRdD3d, d3d);
		return std::pair{ node, d3d };
	};

	const auto [n1, d1] = addNode(vt54, "ui/note_gradient_map.dds", 256, 128, false);
	const auto [n2, d2] = addNode(vt54, "ui\\gradient_map_additive.dds", 256, 128, false);
	const auto [n3, d3] = addNode(vt50, nullptr, 256, 128, false);
	const auto [n4, d4] = addNode(vt54, "ui/note_gradient_map.dds", 128, 128, false);
	const auto [n5, d5] = addNode(vt54, "ui/note_gradient_map.dds", 256, 128, true);

	game.Put<uint32_t>(headAddr, n1);
	game.Put<uint32_t>(n1 + ExtendedRangeReads::TextureNodeLayout::kNext, n2);
	game.Put<uint32_t>(n2 + ExtendedRangeReads::TextureNodeLayout::kNext, n3);
	game.Put<uint32_t>(n3 + ExtendedRangeReads::TextureNodeLayout::kNext, n4);
	game.Put<uint32_t>(n4 + ExtendedRangeReads::TextureNodeLayout::kNext, n5);
	// Introduce a cycle back to n1 to verify bounded termination.
	game.Put<uint32_t>(n5 + ExtendedRangeReads::TextureNodeLayout::kNext, n1);

	const ExtendedRangeReads::TextureListAddresses addrs{ headAddr, vt54, vt50, vtRd };
	std::vector<ExtendedRangeReads::DiscoveredRamp> found;
	EXPECT_TRUE(ExtendedRangeReads::WalkTextureRamps(game, addrs, found));
	ASSERT_EQ(3u, found.size());
	EXPECT_EQ(d1, found[0].d3d);
	EXPECT_EQ(RampKind::Note, found[0].kind);
	EXPECT_EQ(d2, found[1].d3d);
	EXPECT_EQ(RampKind::Additive, found[1].kind);
	EXPECT_EQ(d3, found[2].d3d);
	EXPECT_EQ(RampKind::EmbeddedRamp, found[2].kind);
}

TEST(ExtendedRangePolicy, SessionModeAndLessonPausePersistence) {
	EXPECT_TRUE(CanSelectScheme(false, false, false, true));
	EXPECT_TRUE(IsLiveSession(0, 0, false, true));
	EXPECT_FALSE(IsLiveSession(0, 0, false, false));

	EXPECT_TRUE(KeepLessonActive("GuidedExperience_Game", false, false));
	EXPECT_TRUE(KeepLessonActive("GuidedExperience_Pause", false, false));
	EXPECT_TRUE(KeepLessonActive("SelectionListDialog", true, false));
	EXPECT_TRUE(KeepLessonActive("MixerMenu", true, false));
	EXPECT_TRUE(KeepLessonActive("EndOfLessonOverlay", true, true));
	EXPECT_FALSE(KeepLessonActive("MainMenu", true, true));
	EXPECT_FALSE(KeepLessonActive("LessonsMenu", true, true));
	EXPECT_FALSE(KeepLessonActive("MainMenu", false, false));
}

TEST(ExtendedRangePolicy, MultiplayerP2SchemeAndRevert) {
	// P2 with manual override off reverts to Default; with manual override on switches to Extended.
	EXPECT_EQ(SchemeChoice::Extended, ChooseScheme(true, true, false, false, false, false, true));
	EXPECT_EQ(SchemeChoice::Default, ChooseScheme(true, true, true, false, false, false, false));
	// When ER ownership is disabled and no manual override is held, scheme is untouched (caller restores CB).
	EXPECT_EQ(SchemeChoice::Untouched, ChooseScheme(false, true, true, false, false, false, std::nullopt));
	// Ramp variant reflects P2 revert cleanly.
	EXPECT_EQ(RampVariant::NormalOnly, SelectRampVariant(true, 0, 0));
	EXPECT_EQ(RampVariant::ExtendedOnly, SelectRampVariant(true, 1, 1));
	EXPECT_EQ(RampVariant::Split, SelectRampVariant(true, 0, 1));
}

namespace {
	int FakeRsxrStringCount(int playerIndex) {
		return playerIndex == 0 ? 7 : 0;
	}

	int FakeRsxrEightString(int) {
		return 8;
	}
}

TEST(ExtendedRangePolicy, RsxrStringCountSkipsExtendedRangePerPlayer) {
	EXPECT_FALSE(ShouldSkipExtendedRangeForRsxr(0));
	EXPECT_TRUE(ShouldSkipExtendedRangeForRsxr(7));
	EXPECT_TRUE(ShouldSkipExtendedRangeForRsxr(8));

	EXPECT_FALSE(ShouldSkipExtendedRangeForRsxr(nullptr, 0));
	EXPECT_TRUE(ShouldSkipExtendedRangeForRsxr(&FakeRsxrStringCount, 0));
	EXPECT_FALSE(ShouldSkipExtendedRangeForRsxr(&FakeRsxrStringCount, 1));
	EXPECT_TRUE(ShouldSkipExtendedRangeForRsxr(&FakeRsxrEightString, 0));
}

TEST(ExtendedRangePolicy, LowBColorPackingAndResolution) {
	EXPECT_EQ(0x0000C68Eu, PackRgb24(0.0f, 198.0f / 255.0f, 142.0f / 255.0f));
	EXPECT_EQ(0x00FFFFFFu, PackRgb24(1.5f, 1.0f, 2.0f));
	EXPECT_EQ(0x00000000u, PackRgb24(-0.5f, 0.0f, -1.0f));

	EXPECT_EQ(kZagLowBColor, ResolveLowBColor(true, false, false, 0));
	EXPECT_EQ(0x00123456u, ResolveLowBColor(false, true, true, 0xFF123456u));
	EXPECT_EQ(kDefaultLowBColor, ResolveLowBColor(false, true, false, 0x00123456u));
	EXPECT_EQ(kDefaultLowBColor, ResolveLowBColor(false, false, false, 0));
}
