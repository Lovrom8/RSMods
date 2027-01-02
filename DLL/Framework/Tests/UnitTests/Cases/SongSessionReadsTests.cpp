// The walk from the game's session to the song player, against a fake game laid out like the real one. The layout
// is what RSMods believes the game looks like; MemoryProtectionTests checks the real Offsets on Windows.

#include "GameReads/SongSessionReads.hpp"
#include "Framework/Tests/UnitTests/FakeGameMemory.h"

#include <limits>

using namespace SongSessionReads;

namespace {
	using Address = FakeGameMemory::Address;

	constexpr Address kRoot = 0x0135F54C;
	constexpr Address kService = 0x50000000;
	constexpr Address kSession = 0x50001000;
	constexpr Address kSplitGame = 0x50002000;
	constexpr Address kPlayerOne = 0x51000000;
	constexpr Address kPlayerTwo = 0x52000000;

	constexpr std::array<Address, 4> kSplitScreenTypes{ 0x011A0400, 0x011A0418, 0x011A0430, 0x011A0448 };
	constexpr std::array<Address, 4> kSongPlayerTypes{ 0x011D1400, 0x011D1430, 0x011D1460, 0x011D1490 };
	constexpr Address kLearnASongPlayer = kSongPlayerTypes[1];
	constexpr Address kScoreAttackPlayer = kSongPlayerTypes[2];
	constexpr Address kMenuType = 0x011E0000;
	constexpr Address kCountersType = 0x011F0000;
	constexpr Address kOtherComponentType = 0x011F0100;
	constexpr Address kTimeStretchType = 0x011F0200;

	const SessionLayout kLayout{ kRoot, kSplitScreenTypes, kSongPlayerTypes };

	// The session service and session, with activeGame as what the session is running.
	FakeGameMemory SessionRunning(Address activeGame) {
		FakeGameMemory game;
		game.PutPointer(kRoot, kService);
		game.PutPointer(kService + kServiceSession, kSession);
		game.PutPointer(kSession + kSessionActiveGame, activeGame);
		return game;
	}

	FakeGameMemory SinglePlayerSong(Address playerType) {
		FakeGameMemory game = SessionRunning(kPlayerOne);
		game.PutPointer(kPlayerOne, playerType);
		return game;
	}

	FakeGameMemory SplitScreenSong(Address splitType) {
		FakeGameMemory game = SessionRunning(kSplitGame);
		game.PutPointer(kSplitGame, splitType);
		game.PutPointer(kSplitGame + kSplitScreenPlayer[0], kPlayerOne);
		game.PutPointer(kSplitGame + kSplitScreenPlayer[1], kPlayerTwo);
		game.PutPointer(kPlayerOne, kLearnASongPlayer);
		game.PutPointer(kPlayerTwo, kLearnASongPlayer);
		return game;
	}

	constexpr Address kComponents = 0x53000000;
	constexpr Address kEntries = 0x53001000;

	struct Component {
		Address address = 0;
		Address type = 0;
		Address owner = 0;
	};

	// A song player's component vector: eight-byte entries with the component pointer second.
	void PutComponents(FakeGameMemory& game, Address player, const std::vector<Component>& components) {
		game.PutPointer(player + kPlayerComponents, kComponents);
		const Address end = kEntries + static_cast<Address>(components.size() * 8);
		game.Put(kComponents + 4, std::array<Address, 2>{ kEntries, end });
		for (size_t i = 0; i < components.size(); ++i) {
			const auto& component = components[i];
			game.PutPointer(kEntries + static_cast<Address>(i * 8) + 4, component.address);
			game.PutPointer(component.address, component.type);
			game.PutPointer(component.address + kComponentOwner, component.owner);
		}
	}
}

TEST(SongSessionReads, TransientDatabaseNeedsBothPointers) {
	FakeGameMemory game;
	EXPECT_FALSE(TransientDatabase(game, kRoot));

	game.PutPointer(kRoot, kService);
	EXPECT_FALSE(TransientDatabase(game, kRoot));

	game.PutPointer(kService + 0x14, kSession);
	EXPECT_EQ(TransientDatabase(game, kRoot), kSession);
}

TEST(SongSessionReads, NoPlayerOutsideASong) {
	EXPECT_EQ(CurrentPlayer(FakeGameMemory{}, kLayout, 0), 0u) << "before the session service exists";
	EXPECT_EQ(CurrentPlayer(SessionRunning(0), kLayout, 0), 0u) << "a session running nothing";

	FakeGameMemory menu = SessionRunning(kPlayerOne);
	menu.PutPointer(kPlayerOne, kMenuType);
	EXPECT_EQ(CurrentPlayer(menu, kLayout, 0), 0u) << "a session running something that isn't a song";

	EXPECT_EQ(CurrentPlayer(SessionRunning(0x8000), kLayout, 0), 0u) << "an active game below 64 KB is not a pointer";
}

TEST(SongSessionReads, SinglePlayerFindsEachSongPlayer) {
	for (const Address type : kSongPlayerTypes) {
		const FakeGameMemory game = SinglePlayerSong(type);
		EXPECT_EQ(CurrentPlayer(game, kLayout, 0), kPlayerOne) << "player one in a song of type " << type;
		EXPECT_EQ(CurrentPlayer(game, kLayout, 1), 0u) << "no player two outside split screen";
		EXPECT_EQ(CurrentPlayer(game, kLayout, 2), 0u) << "no third player";
	}
}

TEST(SongSessionReads, SplitScreenFindsBothPlayers) {
	for (const Address type : kSplitScreenTypes) {
		const FakeGameMemory game = SplitScreenSong(type);
		EXPECT_EQ(CurrentPlayer(game, kLayout, 0), kPlayerOne) << "player one in split screen type " << type;
		EXPECT_EQ(CurrentPlayer(game, kLayout, 1), kPlayerTwo) << "player two in split screen type " << type;
	}

	FakeGameMemory oneJoined = SplitScreenSong(kSplitScreenTypes[0]);
	oneJoined.PutPointer(kSplitGame + kSplitScreenPlayer[1], 0);
	EXPECT_EQ(CurrentPlayer(oneJoined, kLayout, 1), 0u) << "player two before they join";

	FakeGameMemory secondInMenu = SplitScreenSong(kSplitScreenTypes[0]);
	secondInMenu.PutPointer(kPlayerTwo, kMenuType);
	EXPECT_EQ(CurrentPlayer(secondInMenu, kLayout, 1), 0u) << "player two still in a menu";
	EXPECT_EQ(CurrentPlayer(secondInMenu, kLayout, 0), kPlayerOne) << "player one unaffected";
}

TEST(SongSessionReads, ChartBelongsToThePlayer) {
	FakeGameMemory game = SplitScreenSong(kSplitScreenTypes[1]);
	game.PutPointer(kPlayerOne + kPlayerChart, 0x60000000);
	game.PutPointer(kPlayerTwo + kPlayerChart, 0x61000000);
	EXPECT_EQ(Chart(game, kLayout, 0), 0x60000000u) << "player one's chart";
	EXPECT_EQ(Chart(game, kLayout, 1), 0x61000000u) << "player two's chart";

	FakeGameMemory loading = SinglePlayerSong(kLearnASongPlayer);
	loading.PutPointer(kPlayerOne + kPlayerChart, 0);
	EXPECT_EQ(Chart(loading, kLayout, 0), 0u) << "a player whose chart hasn't loaded";
}

// Issue #71: RSMods 2.0 reached the chart through the end pointer of the session's queued mode name (+0x18, end at
// +0x28). Score Attack's name is too long for the string's inline buffer, so playing it once moved the name to the
// heap and every later song's tuning read failed until the game restarted.
TEST(SongSessionReads, ChartSurvivesALongQueuedModeName) {
	constexpr Address kQueuedNameEnd = kSession + 0x28;
	constexpr Address kInlineName = kSession + 0x18;
	constexpr Address kHeapName = 0x70000000;

	for (const Address type : { kLearnASongPlayer, kScoreAttackPlayer }) {
		FakeGameMemory game = SinglePlayerSong(type);
		game.PutPointer(kPlayerOne + kPlayerChart, 0x60000000);

		game.PutPointer(kQueuedNameEnd, kInlineName);
		EXPECT_EQ(Chart(game, kLayout, 0), 0x60000000u) << "a short name, stored inline";

		game.PutPointer(kQueuedNameEnd, kHeapName);
		EXPECT_EQ(Chart(game, kLayout, 0), 0x60000000u) << "after a long name moved to the heap";
	}
}
TEST(SongSessionReads, SongTimeReadsTheClock) {
	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	game.Put(kPlayerOne + kPlayerSongTime, 12.5f);
	EXPECT_EQ(SongTime(game, kPlayerOne), 12.5f) << "the player's clock";

	game.Put(kPlayerOne + kPlayerSongTime, std::numeric_limits<float>::quiet_NaN());
	EXPECT_FALSE(SongTime(game, kPlayerOne)) << "a clock that isn't a number";

	game.Put(kPlayerOne + kPlayerSongTime, std::numeric_limits<float>::infinity());
	EXPECT_FALSE(SongTime(game, kPlayerOne)) << "an infinite clock";

	EXPECT_FALSE(SongTime(game, 0)) << "no player";
	EXPECT_FALSE(SongTime(game, 0xFFFFFF00)) << "a player at the top of memory doesn't wrap";
	EXPECT_FALSE(SongTime(FakeGameMemory{}, kPlayerOne)) << "a freed player";
}

TEST(SongSessionReads, NoteDataFindsTheCountersComponent) {
	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(game, kPlayerOne, {
		{ 0x54000000, kOtherComponentType, kPlayerOne },
		{ 0x54001000, kCountersType, kPlayerOne },
	});
	EXPECT_EQ(NoteData(game, kPlayerOne, kLearnASongPlayer, kCountersType), 0x54001000u)
		<< "the counters component past another component";
}

TEST(SongSessionReads, NoteDataSkipsAnotherPlayersComponent) {
	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(game, kPlayerOne, {
		{ 0x54000000, kCountersType, kPlayerTwo },
		{ 0x54001000, kCountersType, kPlayerOne },
	});
	EXPECT_EQ(NoteData(game, kPlayerOne, kLearnASongPlayer, kCountersType), 0x54001000u)
		<< "a component owned by player two is not player one's";
}

TEST(SongSessionReads, NoteDataNeedsTheExpectedPlayer) {
	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(game, kPlayerOne, { { 0x54001000, kCountersType, kPlayerOne } });
	EXPECT_EQ(NoteData(game, kPlayerOne, kScoreAttackPlayer, kCountersType), 0u) << "a Learn a Song player asked as Score Attack";
	EXPECT_EQ(NoteData(game, kPlayerOne, 0, kCountersType), 0u) << "a version without the player type";
	EXPECT_EQ(NoteData(game, kPlayerOne, kLearnASongPlayer, 0), 0u) << "a version without the component type";
}

TEST(SongSessionReads, NoteDataRejectsBrokenVectors) {
	FakeGameMemory oversized = SinglePlayerSong(kLearnASongPlayer);
	std::vector<Component> many(65, Component{ 0x54001000, kCountersType, kPlayerOne });
	PutComponents(oversized, kPlayerOne, many);
	EXPECT_EQ(NoteData(oversized, kPlayerOne, kLearnASongPlayer, kCountersType), 0u) << "more than 64 entries";

	FakeGameMemory partial = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(partial, kPlayerOne, { { 0x54001000, kCountersType, kPlayerOne } });
	partial.Put(kComponents + 4, std::array<Address, 2>{ kEntries, kEntries + 12 });
	EXPECT_EQ(NoteData(partial, kPlayerOne, kLearnASongPlayer, kCountersType), 0u) << "a vector ending mid-entry";

	FakeGameMemory empty = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(empty, kPlayerOne, {});
	EXPECT_EQ(NoteData(empty, kPlayerOne, kLearnASongPlayer, kCountersType), 0u) << "an empty vector";

	FakeGameMemory lowStorage = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(lowStorage, kPlayerOne, { { 0x54001000, kCountersType, kPlayerOne } });
	lowStorage.Put(kComponents + 4, std::array<Address, 2>{ 0x8000, 0x8008 });
	EXPECT_EQ(NoteData(lowStorage, kPlayerOne, kLearnASongPlayer, kCountersType), 0u) << "storage below 64 KB";
}

TEST(SongSessionReads, RiffRepeaterSpeedReadsTheTimeStretchComponent) {
	constexpr Address kTimeStretch = 0x54001000;

	for (const Address type : kSongPlayerTypes) {
		FakeGameMemory game = SinglePlayerSong(type);
		PutComponents(game, kPlayerOne, {
			{ 0x54000000, kCountersType, kPlayerOne },
			{ kTimeStretch, kTimeStretchType, kPlayerOne },
		});
		game.Put(kTimeStretch + kTimeStretchRequestedSpeed, 100.0f);
		game.Put(kTimeStretch + kTimeStretchSpeed, 80.0f);
		const auto speed = RiffRepeaterSpeed(game, kPlayerOne, kTimeStretchType);
		ASSERT_TRUE(speed) << "a song of type " << type;
		EXPECT_EQ(speed->current, 80.0f) << "the song is still slowed";
		EXPECT_EQ(speed->requested, 100.0f) << "and on its way back to normal speed";
	}
}

TEST(SongSessionReads, RiffRepeaterSpeedNeedsAReadableComponent) {
	constexpr Address kTimeStretch = 0x54001000;

	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	EXPECT_FALSE(RiffRepeaterSpeed(game, 0, kTimeStretchType)) << "no player";

	PutComponents(game, kPlayerOne, { { kTimeStretch, kTimeStretchType, kPlayerOne } });
	EXPECT_FALSE(RiffRepeaterSpeed(game, kPlayerOne, kTimeStretchType)) << "a speed that can't be read";

	game.Put(kTimeStretch + kTimeStretchSpeed, 80.0f);
	EXPECT_FALSE(RiffRepeaterSpeed(game, kPlayerOne, kTimeStretchType)) << "a requested speed that can't be read";

	game.Put(kTimeStretch + kTimeStretchRequestedSpeed, 80.0f);
	EXPECT_FALSE(RiffRepeaterSpeed(game, kPlayerOne, 0)) << "a version without the component type";

	game.Put(kTimeStretch + kTimeStretchSpeed, std::numeric_limits<float>::quiet_NaN());
	EXPECT_FALSE(RiffRepeaterSpeed(game, kPlayerOne, kTimeStretchType)) << "a speed that isn't a number";

	PutComponents(game, kPlayerOne, { { 0x54000000, kCountersType, kPlayerOne } });
	EXPECT_FALSE(RiffRepeaterSpeed(game, kPlayerOne, kTimeStretchType)) << "a player without the component";
}

TEST(SongSessionReads, ScoredOnlySinceRestartComparesKeptSections) {
	constexpr Address kCounters = 0x54001000;

	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	EXPECT_FALSE(ScoredOnlySinceRestart(game, kPlayerOne, kCountersType)) << "no scoring component";

	PutComponents(game, kPlayerOne, { { kCounters, kCountersType, kPlayerOne } });
	game.Put(kCounters + kSectionsHitSinceRestart, std::uint32_t{ 12 });
	game.Put(kCounters + kKeptSectionsHit, std::uint32_t{ 12 });
	game.Put(kCounters + kSectionsAccurateSinceRestart, std::uint32_t{ 9 });
	EXPECT_FALSE(ScoredOnlySinceRestart(game, kPlayerOne, kCountersType)) << "a count that can't be read";

	game.Put(kCounters + kKeptSectionsAccurate, std::uint32_t{ 9 });
	EXPECT_TRUE(ScoredOnlySinceRestart(game, kPlayerOne, kCountersType)) << "every kept section was played again";

	game.Put(kCounters + kKeptSectionsHit, std::uint32_t{ 13 });
	EXPECT_FALSE(ScoredOnlySinceRestart(game, kPlayerOne, kCountersType)) << "a hit section from before the restart";

	game.Put(kCounters + kKeptSectionsHit, std::uint32_t{ 12 });
	game.Put(kCounters + kKeptSectionsAccurate, std::uint32_t{ 10 });
	EXPECT_FALSE(ScoredOnlySinceRestart(game, kPlayerOne, kCountersType)) << "an accurate section from before the restart";
}

// The game thread can free or reuse an object while the walk is between two of its reads.

TEST(SongSessionReads, PlayerReplacedWhileWalkingToIt) {
	FakeGameMemory game = SinglePlayerSong(kLearnASongPlayer);
	game.ChangeAfterReading(kSession + kSessionActiveGame, [&game] { game.PutPointer(kPlayerOne, kMenuType); });
	EXPECT_EQ(CurrentPlayer(game, kLayout, 0), 0u) << "the song player became a menu after the session named it";
}

TEST(SongSessionReads, SplitScreenEndsWhileWalkingToAPlayer) {
	FakeGameMemory game = SplitScreenSong(kSplitScreenTypes[0]);
	game.ChangeAfterReading(kSplitGame, [&game] { game.Erase(kSplitGame + kSplitScreenPlayer[1], 4); });
	EXPECT_EQ(CurrentPlayer(game, kLayout, 1), 0u) << "player two's slot was freed after the split-screen game was read";
}

TEST(SongSessionReads, NoteDataRejectsAComponentChangedMidSearch) {
	constexpr Address kCounters = 0x54001000;

	FakeGameMemory reused = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(reused, kPlayerOne, { { kCounters, kCountersType, kPlayerOne } });
	reused.ChangeAfterReading(kEntries + 4, [&reused] { reused.PutPointer(kCounters + kComponentOwner, kPlayerTwo); });
	EXPECT_EQ(NoteData(reused, kPlayerOne, kLearnASongPlayer, kCountersType), 0u)
		<< "the component was reused by player two after the vector named it";

	FakeGameMemory freed = SinglePlayerSong(kLearnASongPlayer);
	PutComponents(freed, kPlayerOne, { { kCounters, kCountersType, kPlayerOne } });
	freed.ChangeAfterReading(kEntries + 4, [&freed] { freed.Erase(kCounters, kComponentOwner + 4); });
	EXPECT_EQ(NoteData(freed, kPlayerOne, kLearnASongPlayer, kCountersType), 0u)
		<< "the component was freed after the vector named it";
}
