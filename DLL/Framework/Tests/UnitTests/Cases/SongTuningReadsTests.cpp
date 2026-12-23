// SongTuning's reads against a fake game laid out like the real one. The layout is what RSMods believes the game
// looks like, so these cases show how the code reacts to each state of the game, not that the offsets are right.

#include "GameReads/SongTuningReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

using namespace SongTuningReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kChart = 0x40000000;
	constexpr Address kChartStrings = 0x41000000;

	// A loaded chart whose tuning vector holds six strings.
	FakeGameMemory ChartWithTuning(const std::array<int16_t, 6>& semitones) {
		FakeGameMemory game;
		const Address end = kChartStrings + sizeof(semitones);
		game.Put(kChart + kChartTuningVector, std::array<Address, 3>{ kChartStrings, end, end });
		game.Put(kChartStrings, semitones);
		return game;
	}

	constexpr Address kTuner = 0x20000000;
	constexpr Address kTunerVtable = 0x01400000;

	// The single-player tuner menu as it stands once it has built the arrangement's tuning.
	FakeGameMemory OpenTuner(const std::array<int32_t, 6>& offsets, int32_t hasTuning = 1) {
		FakeGameMemory game;
		game.PutPointer(kTuner, kTunerVtable);
		game.Put(kTuner + kTunerStringOffsets, offsets);
		game.Put(kTuner + kTunerHasTuning, hasTuning);
		return game;
	}

	constexpr Address kChainBase = 0x00F5F000;
	constexpr Address kHeap = 0x10000000;
	const std::vector<unsigned int> kChain{ 0x20, 0x104, 0x8 };
	// Where PutChain stores the chain's second link.
	constexpr Address kSecondLink = kHeap + 0x1000 + 0x104;

	FakeGameMemory SongAtPitch(float hertz) {
		FakeGameMemory game;
		const Address pitch = game.PutChain(kChainBase, kChain, kHeap);
		game.Put(pitch, hertz);
		return game;
	}

	constexpr Address kManagerGlobal = 0x00F6057C;
	constexpr Address kManager = 0x30000000;
	constexpr Address kLeadRoute = 0x30001000;
	constexpr Address kBassRoute = 0x30002000;
	constexpr Address kLeadPitch = 0x31000000;
	constexpr Address kBassPitch = 0x32000000;

	struct PitchObject {
		int32_t guitarClass = 1;
		int32_t ceiling = 128;
		int32_t floorNote = 0;
		float hertz = 440.0f;
	};

	void PutPitchObject(FakeGameMemory& game, Address object, const PitchObject& fields) {
		game.Put(object + kLpPitchFields, std::array<int32_t, 3>{ fields.guitarClass, fields.ceiling, fields.floorNote });
		game.Put(object + kLpPitchReference, fields.hertz);
	}

	// Learn & Play's pitch manager with a live pitch object for lead and for bass.
	FakeGameMemory LearnAndPlay(const PitchObject& lead, const PitchObject& bass) {
		FakeGameMemory game;
		game.PutPointer(kManagerGlobal, kManager);
		game.PutPointer(kManager + kLpLeadRouteSlot, kLeadRoute);
		game.PutPointer(kManager + kLpBassRouteSlot, kBassRoute);
		game.PutPointer(kLeadRoute + 4, kLeadPitch);
		game.PutPointer(kBassRoute + 4, kBassPitch);
		PutPitchObject(game, kLeadPitch, lead);
		PutPitchObject(game, kBassPitch, bass);
		return game;
	}

	const PitchObject kGuitar{ 1, 128, 0, 432.0f };
	const PitchObject kBass{ 2, 128, 0, 220.0f };

	constexpr Address kPlayerRoute = 0x00456780;

	FakeGameMemory PlayerRouteOpeningWith(const std::array<uint8_t, 6>& bytes) {
		FakeGameMemory game;
		game.Put(kPlayerRoute, bytes);
		return game;
	}
}

TEST(SongTuningReads, ChartTuningReadsEachString) {
	EXPECT_EQ(ReadChartTuning(ChartWithTuning({ -2, 0, 0, 0, 0, 0 }), kChart), (StringTunings{ 254, 0, 0, 0, 0, 0 }))
		<< "drop D reads with the low string at 254";
	EXPECT_EQ(ReadChartTuning(ChartWithTuning({ 0, 0, 0, 0, 0, 0 }), kChart), StringTunings{})
		<< "E standard is all zeros and still a tuning";
}

TEST(SongTuningReads, ChartTuningRejectsBadVectors) {
	EXPECT_FALSE(ReadChartTuning(ChartWithTuning({ 0, 0, 0, 0, 0, 300 }), kChart))
		<< "a string beyond two octaves rejects the whole tuning";

	FakeGameMemory fourStrings = ChartWithTuning({});
	fourStrings.Put(kChart + kChartTuningVector, std::array<Address, 3>{ kChartStrings, kChartStrings + 8, kChartStrings + 8 });
	EXPECT_FALSE(ReadChartTuning(fourStrings, kChart)) << "a vector of four strings is not a tuning";

	FakeGameMemory noStorage = ChartWithTuning({});
	noStorage.Put(kChart + kChartTuningVector, std::array<Address, 3>{ 0, 12, 12 });
	EXPECT_FALSE(ReadChartTuning(noStorage, kChart)) << "a vector without storage is not a tuning";

	FakeGameMemory freed = ChartWithTuning({ -2, 0, 0, 0, 0, 0 });
	freed.Erase(kChartStrings, 12);
	EXPECT_FALSE(ReadChartTuning(freed, kChart)) << "freed string storage reads nothing";
}

TEST(SongTuningReads, ChartTuningWithoutAChart) {
	EXPECT_FALSE(ReadChartTuning(ChartWithTuning({}), 0)) << "no chart outside a song reads nothing";
	EXPECT_FALSE(ReadChartTuning(ChartWithTuning({}), 0xFFFFFF00)) << "a chart at the top of memory doesn't wrap";
}

TEST(SongTuningReads, TunerTuningReadsEachString) {
	const auto cStandard = ReadTunerTuning(OpenTuner({ -4, -4, -4, -4, -4, -4 }), kTuner, kTunerVtable);
	EXPECT_EQ(cStandard.status, TunerRead::Status::Read);
	EXPECT_EQ(cStandard.strings, (StringTunings{ 252, 252, 252, 252, 252, 252 })) << "C standard reads as 252";

	const auto custom = ReadTunerTuning(OpenTuner({ -5, -3, -3, -2, -2, 1 }), kTuner, kTunerVtable);
	EXPECT_EQ(custom.status, TunerRead::Status::Read);
	EXPECT_EQ(custom.strings, (StringTunings{ 251, 253, 253, 254, 254, 1 })) << "a custom tuning keeps each string";

	const auto twoOctaves = ReadTunerTuning(OpenTuner({ -24, 0, 0, 0, 0, 24 }), kTuner, kTunerVtable);
	EXPECT_EQ(twoOctaves.status, TunerRead::Status::Read) << "exactly two octaves either way is still a tuning";
}

TEST(SongTuningReads, TunerThatIsNotLive) {
	const auto replaced = ReadTunerTuning(OpenTuner({}), kTuner, kTunerVtable + 0x40);
	EXPECT_EQ(replaced.status, TunerRead::Status::Unreadable) << "another menu in the tuner's place";

	FakeGameMemory freed = OpenTuner({});
	freed.Erase(kTuner + kTunerStringOffsets + 5 * 4, 4);
	EXPECT_EQ(ReadTunerTuning(freed, kTuner, kTunerVtable).status, TunerRead::Status::Unreadable)
		<< "a tuner missing its last string";
}

TEST(SongTuningReads, TunerWithoutAUsableTuning) {
	const auto empty = ReadTunerTuning(OpenTuner({}, 0), kTuner, kTunerVtable);
	EXPECT_EQ(empty.status, TunerRead::Status::NoTuning) << "a tuner still building its tuning has none to show";

	const auto wild = ReadTunerTuning(OpenTuner({ 0, 0, 0, 25, 0, 0 }), kTuner, kTunerVtable);
	EXPECT_EQ(wild.status, TunerRead::Status::OutOfRange) << "a string beyond two octaves";
	EXPECT_EQ(wild.badString, 3) << "names the string";
	EXPECT_EQ(wild.badOffset, 25) << "names its offset";
}

TEST(SongTuningReads, TrueTuningRoundsDown) {
	EXPECT_EQ(ReadTrueTuning(SongAtPitch(440.0f), kChainBase, kChain), 440) << "A440";
	EXPECT_EQ(ReadTrueTuning(SongAtPitch(432.9f), kChainBase, kChain), 432) << "A432.9 rounds down";
	EXPECT_EQ(ReadTrueTuning(SongAtPitch(220.0f), kChainBase, kChain), 220) << "bass an octave down";
}

TEST(SongTuningReads, TrueTuningHzKeepsTheFraction) {
	EXPECT_EQ(ReadTrueTuningHz(SongAtPitch(432.9f), kChainBase, kChain), 432.9f);
}

TEST(SongTuningReads, TrueTuningRejectsBrokenChainsAndPitches) {
	FakeGameMemory nullLink = SongAtPitch(440.0f);
	nullLink.PutPointer(kSecondLink, 0);
	EXPECT_FALSE(ReadTrueTuning(nullLink, kChainBase, kChain)) << "a null link outside a song";

	FakeGameMemory lowLink = SongAtPitch(440.0f);
	lowLink.PutPointer(kSecondLink, 0x8000);
	EXPECT_FALSE(ReadTrueTuning(lowLink, kChainBase, kChain)) << "a link below 64 KB is not a pointer";

	EXPECT_FALSE(ReadTrueTuning(SongAtPitch(0.0f), kChainBase, kChain)) << "a zero reference";
	EXPECT_FALSE(ReadTrueTuning(SongAtPitch(4000.0f), kChainBase, kChain)) << "a reference above 2 kHz";
}

TEST(SongTuningReads, LearnAndPlayReadsTheLiveObject) {
	const FakeGameMemory game = LearnAndPlay(kGuitar, kBass);
	EXPECT_EQ(LpCaptureChannel(0), 0) << "player 0 uses capture channel 0";
	EXPECT_EQ(LpCaptureChannel(1), 2) << "player 1 uses capture channel 2";
	EXPECT_EQ(LpCaptureChannel(2), -1) << "out-of-range player has no capture channel";
	EXPECT_EQ(ReadLpPitchReference(game, kManagerGlobal, LpCaptureChannel(0), kLeadPitch), 432.0f) << "player 0 reads its own object";
	EXPECT_EQ(ReadLpPitchReference(game, kManagerGlobal, LpCaptureChannel(1), kBassPitch), 220.0f) << "player 1 reads its own object";
}

TEST(SongTuningReads, LearnAndPlayRejectsOtherObjects) {
	const FakeGameMemory game = LearnAndPlay(kGuitar, kBass);
	EXPECT_FALSE(ReadLpPitchReference(game, kManagerGlobal, 1, kLeadPitch)) << "rhythm has no object of its own";
	EXPECT_FALSE(ReadLpPitchReference(game, kManagerGlobal, 0, kBassPitch))
		<< "an object captured before the route changed is stale";
	EXPECT_FALSE(ReadLpPitchReference(game, kManagerGlobal, 0, 0)) << "nothing captured yet";

	FakeGameMemory noManager = LearnAndPlay(kGuitar, kBass);
	noManager.PutPointer(kManagerGlobal, 0);
	EXPECT_FALSE(ReadLpPitchReference(noManager, kManagerGlobal, 0, kLeadPitch)) << "no manager outside a lesson";
}

TEST(SongTuningReads, LearnAndPlayRejectsUnlikelyFields) {
	EXPECT_FALSE(ReadLpPitchReference(LearnAndPlay({ 0xFF, 128, 0, 440.0f }, kBass), kManagerGlobal, 0, kLeadPitch))
		<< "an unknown guitar class";
	EXPECT_FALSE(ReadLpPitchReference(LearnAndPlay({ 1, 127, 0, 440.0f }, kBass), kManagerGlobal, 0, kLeadPitch))
		<< "a note ceiling other than 128";
	EXPECT_FALSE(ReadLpPitchReference(LearnAndPlay({ 1, 128, 0, 4000.0f }, kBass), kManagerGlobal, 0, kLeadPitch))
		<< "a reference above 2 kHz";
}

TEST(SongTuningReads, PlayerRoutePrologue) {
	EXPECT_TRUE(PlayerRouteLooksRight(PlayerRouteOpeningWith({ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C }), kPlayerRoute))
		<< "the Sept 2022 build";
	EXPECT_TRUE(PlayerRouteLooksRight(PlayerRouteOpeningWith({ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08 }), kPlayerRoute))
		<< "the Dec 2024 build";
	EXPECT_FALSE(PlayerRouteLooksRight(PlayerRouteOpeningWith({ 0xE9, 0, 0, 0, 0, 0 }), kPlayerRoute))
		<< "a function another tool hooked";
	EXPECT_FALSE(PlayerRouteLooksRight(FakeGameMemory{}, kPlayerRoute)) << "an unmapped address";
	EXPECT_FALSE(PlayerRouteLooksRight(PlayerRouteOpeningWith({ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C }), 0))
		<< "no address";
}

// The game thread can free or reuse an object while a read is between two of its steps.

TEST(SongTuningReads, ChartTuningWhenTheStringsAreFreedMidRead) {
	FakeGameMemory game = ChartWithTuning({ -2, 0, 0, 0, 0, 0 });
	game.ChangeAfterReading(kChart + kChartTuningVector, [&game] { game.Erase(kChartStrings, 12); });
	EXPECT_FALSE(ReadChartTuning(game, kChart)) << "the strings were freed after the vector was read";
}

TEST(SongTuningReads, TrueTuningWhenTheChainBreaksMidWalk) {
	FakeGameMemory game = SongAtPitch(440.0f);
	game.ChangeAfterReading(kChainBase, [&game] { game.Erase(kSecondLink, 4); });
	EXPECT_FALSE(ReadTrueTuning(game, kChainBase, kChain)) << "a later link was freed after the walk began";
}

TEST(SongTuningReads, LearnAndPlayObjectChangedAfterTheLiveCheck) {
	FakeGameMemory reused = LearnAndPlay(kGuitar, kBass);
	reused.ChangeAfterReading(kLeadRoute + 4, [&reused] { PutPitchObject(reused, kLeadPitch, { 0, 0, 0, 0.0f }); });
	EXPECT_FALSE(ReadLpPitchReference(reused, kManagerGlobal, 0, kLeadPitch))
		<< "the pitch object was reused for something else after the manager named it";

	FakeGameMemory freed = LearnAndPlay(kGuitar, kBass);
	freed.ChangeAfterReading(kLeadRoute + 4, [&freed] { freed.Erase(kLeadPitch + kLpPitchFields, 12); });
	EXPECT_FALSE(ReadLpPitchReference(freed, kManagerGlobal, 0, kLeadPitch))
		<< "the pitch object was freed after the manager named it";
}

TEST(SongTuningReads, TunerReplacedWhileItsTuningIsRead) {
	constexpr Address kOtherMenu = kTunerVtable + 0x40;
	const std::array<int32_t, 6> otherFields{ 5, 5, 5, 5, 5, 5 };

	FakeGameMemory replaced = OpenTuner({ -2, 0, 0, 0, 0, 0 });
	replaced.ChangeAfterReading(kTuner, [&replaced, otherFields] {
		replaced.PutPointer(kTuner, kOtherMenu);
		replaced.Put(kTuner + kTunerStringOffsets, otherFields);
	});
	EXPECT_EQ(ReadTunerTuning(replaced, kTuner, kTunerVtable).status, TunerRead::Status::Unreadable)
		<< "another menu took the tuner's place after its vtable was read";

	FakeGameMemory built = OpenTuner(otherFields);
	built.PutPointer(kTuner, kOtherMenu);
	built.ChangeAfterReading(kTuner + kTunerHasTuning, [&built] { built.PutPointer(kTuner, kTunerVtable); });
	EXPECT_EQ(ReadTunerTuning(built, kTuner, kTunerVtable).status, TunerRead::Status::Unreadable)
		<< "the tuner was built in another menu's place after that menu's fields were read";
}

TEST(SongTuningReads, LearnAndPlayObjectSwappedWhileItsFieldsAreRead) {
	FakeGameMemory game = LearnAndPlay(kGuitar, kBass);
	game.ChangeAfterReading(kLeadPitch + kLpPitchReference, [&game] { game.PutPointer(kLeadRoute + 4, kBassPitch); });
	EXPECT_FALSE(ReadLpPitchReference(game, kManagerGlobal, 0, kLeadPitch))
		<< "the manager swapped in another object while the captured one's fields were read";
}
