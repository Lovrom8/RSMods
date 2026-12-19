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
