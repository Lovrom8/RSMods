// The checks behind rsmods.patch, against a fake game: which sites are refused, that a group is written whole or not at
// all, and that it is reverted by its owner only. PluginHostTests covers the plugin's side of it and the mod lifecycle.

#include "Framework/IMod.hpp"
#include "Framework/PatchGroups.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Framework;
using GameVersion::Build;
using InstructionPatch::CapturedSite;

namespace {
	using Bytes = std::vector<std::uint8_t>;

	constexpr std::uint32_t kSteamBase = 0x00400000;
	constexpr std::uint32_t kLearnAndPlayBase = 0x00F70000;
	constexpr std::uint32_t kImageSize = 0x100;

	// The game's image, and what the DLL's side does with it.
	struct FakeGame {
		std::uintptr_t base = kSteamBase;
		Bytes image = Bytes(kImageSize, 0xCC);
		bool readable = true;
		PatchState commitResult = PatchState::Replaced;
		PatchState restoreResult = PatchState::Original;
		int commits = 0;
		int restores = 0;
		std::string lastDescription;
	} g_game;

	void Write(std::uintptr_t address, const Bytes& bytes) {
		std::ranges::copy(bytes, g_game.image.begin() + static_cast<std::ptrdiff_t>(address - g_game.base));
	}

	bool ReadGame(std::uintptr_t address, void* destination, std::size_t size) {
		if (!g_game.readable)
			return false;

		std::memcpy(destination, g_game.image.data() + (address - g_game.base), size);
		return true;
	}

	// Writes the fake image only when the attempt is told to succeed.
	class FakeTransaction final : public PatchTransaction {
	public:
		explicit FakeTransaction(std::vector<CapturedSite> sites) : sites_(std::move(sites)) {}

		PatchState Commit() override {
			++g_game.commits;
			if (g_game.commitResult != PatchState::Replaced)
				return g_game.commitResult;

			for (const CapturedSite& site : sites_)
				Write(site.address, site.replacement);
			return PatchState::Replaced;
		}

		PatchState Restore() override {
			++g_game.restores;
			if (g_game.restoreResult != PatchState::Original)
				return g_game.restoreResult;

			for (const CapturedSite& site : sites_)
				Write(site.address, site.original);
			return PatchState::Original;
		}

	private:
		std::vector<CapturedSite> sites_;
	};

	std::unique_ptr<PatchTransaction> OpenFake(std::string description, std::vector<CapturedSite> sites) {
		g_game.lastDescription = std::move(description);
		return std::make_unique<FakeTransaction>(std::move(sites));
	}

	class PatchOwner final : public IMod {
	public:
		MOD_ID(PatchOwner)
	};

	class OtherPatchOwner final : public IMod {
	public:
		MOD_ID(OtherPatchOwner)
	};

	bool RefusedFor(const std::optional<std::string>& refusal, std::string_view reason) {
		return refusal && refusal->find(reason) != std::string::npos;
	}

	class PatchGroupsTest : public testing::Test {
	protected:
		void SetUp() override {
			g_game = {};
			Run(Build::September2022, kSteamBase);
		}

		void Run(Build build, std::uint32_t base) {
			g_game.base = base;
			gameSites.Provide({ build, base, kImageSize }, &ReadGame);
			patches.Provide(&OpenFake);
		}

		// One site, matching the fake game's filler unless told otherwise.
		std::optional<std::string> ApplyOne(const IMod& mod, std::string_view name, std::uint32_t address,
			std::string_view expected, const Bytes& replacement) {
			const PatchSite site{ address, expected, replacement };
			return patches.Apply(mod, name, { &site, 1 });
		}

		GameSites gameSites;
		PatchGroups patches{ gameSites };
		PatchOwner owner;
		OtherPatchOwner other;
		const Bytes filler = Bytes(kImageSize, 0xCC);
	};
}

TEST_F(PatchGroupsTest, WritesEverySiteAndPutsThemBack) {
	Write(0x400010, { 0x74, 0x10 });
	Write(0x400020, { 0x55, 0x8B, 0xEC });
	const Bytes before = g_game.image;

	const Bytes always{ 0xEB, 0x10 }, ret{ 0xC3, 0x90, 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, "74 10", always }, { 0x400020, "55 8B EC", ret } };
	EXPECT_EQ(patches.Apply(owner, "no-fade", sites), std::nullopt) << "matching sites are written";
	EXPECT_EQ(g_game.lastDescription, "PatchOwner no-fade") << "the log names the mod and the group";
	EXPECT_EQ(g_game.commits, 1) << "in one transaction";
	EXPECT_TRUE(g_game.image[0x10] == 0xEB && g_game.image[0x20] == 0xC3) << "both sites hold their replacement";

	EXPECT_TRUE(patches.Revert(owner, "no-fade")) << "it reverts";
	EXPECT_EQ(g_game.image, before) << "to the game's own bytes";
	EXPECT_FALSE(patches.Revert(owner, "no-fade")) << "once";
	EXPECT_EQ(patches.Apply(owner, "no-fade", sites), std::nullopt) << "and applies again";
}

TEST_F(PatchGroupsTest, LearnAndPlayAddressesAreOffsets) {
	Run(Build::LearnAndPlayDec2024, kLearnAndPlayBase);

	EXPECT_EQ(ApplyOne(owner, "offset", 0x10, "CC", { 0x90 }), std::nullopt);
	EXPECT_EQ(g_game.image[0x10], 0x90) << "an RVA is taken from the live base";
}

TEST_F(PatchGroupsTest, RefusesAnUnknownBuild) {
	Run(Build::Unknown, kSteamBase);
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "unknown", 0x400010, "CC", { 0x90 }), "game build"));

	GameSites nowhere;
	PatchGroups unprovided(nowhere);
	const Bytes replacement{ 0x90 };
	const PatchSite site{ 0x400010, "CC", replacement };
	EXPECT_TRUE(RefusedFor(unprovided.Apply(owner, "outside", { &site, 1 }), "game build")) << "nor outside the game";
	EXPECT_TRUE(g_game.commits == 0 && g_game.image == filler) << "nothing is written";
}

TEST_F(PatchGroupsTest, RefusesABuildWithoutSites) {
	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "empty", {}), "no sites for this game build (Sept 2022)"));
}

// The second site differs in its last byte, so the first isn't written either.
TEST_F(PatchGroupsTest, OneMismatchRefusesTheWholeGroup) {
	const Bytes replacement{ 0x90, 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, "CC CC", replacement }, { 0x400020, "CC CD", replacement } };

	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "mismatch", sites), "0x400020 doesn't hold the expected bytes"));
	EXPECT_TRUE(g_game.commits == 0 && g_game.image == filler) << "nothing is written";
}

TEST_F(PatchGroupsTest, RefusesASiteItCannotRead) {
	g_game.readable = false;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "unreadable", 0x400010, "CC", { 0x90 }), "can't be read"));
	EXPECT_EQ(g_game.commits, 0);
}

TEST_F(PatchGroupsTest, RefusesASiteOutsideTheExecutable) {
	const std::string_view two = "CC CC";
	const Bytes replacement{ 0x90, 0x90 };
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "below", 0x3FFFFF, two, replacement), "isn't inside")) << "it starts below the image";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "past", 0x4000FF, two, replacement), "isn't inside")) << "it runs past the end";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "zero", 0, two, replacement), "isn't inside")) << "it has no address";
	EXPECT_EQ(ApplyOne(owner, "last", 0x4000FE, two, replacement), std::nullopt) << "the image's last bytes are inside";
}

TEST_F(PatchGroupsTest, RefusesAnOverlap) {
	const std::string_view four = "CC CC CC CC";
	const Bytes nops(4, 0x90);
	ASSERT_EQ(ApplyOne(owner, "first", 0x400010, four, nops), std::nullopt);

	EXPECT_TRUE(RefusedFor(ApplyOne(other, "tail", 0x400013, four, nops), "overlaps PatchOwner's patch first"));
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "head", 0x40000D, four, nops), "overlaps PatchOwner's patch first"));
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "own", 0x400011, "90", { 0xCC }), "overlaps PatchOwner's patch first"))
		<< "a mod's own patch counts, even when the bytes match what it wrote";
	EXPECT_EQ(ApplyOne(other, "after", 0x400014, four, nops), std::nullopt) << "touching isn't overlapping";
	EXPECT_EQ(ApplyOne(other, "before", 0x40000C, four, nops), std::nullopt);

	const std::vector<PatchSite> selfOverlapping = { { 0x400040, four, nops }, { 0x400042, four, nops } };
	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "self", selfOverlapping), "another site of its group"));

	ASSERT_TRUE(patches.Revert(owner, "first"));
	EXPECT_EQ(ApplyOne(other, "tail", 0x400011, "CC", { 0x90 }), std::nullopt) << "a reverted patch frees its sites";
}

TEST_F(PatchGroupsTest, NamesAreUniqueWithinAMod) {
	ASSERT_EQ(ApplyOne(owner, "name", 0x400010, "CC", { 0x90 }), std::nullopt);
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "name", 0x400020, "CC", { 0x90 }), "already has a group with that name"));
	EXPECT_EQ(ApplyOne(other, "name", 0x400030, "CC", { 0x90 }), std::nullopt) << "another mod may use it";

	EXPECT_TRUE(patches.Revert(other, "name"));
	EXPECT_EQ(g_game.image[0x10], 0x90) << "a mod reverts only its own";
}

// push 0x80 bytes into the image: the operand is wherever the image is.
TEST_F(PatchGroupsTest, AnAddressIsComparedWhereTheImageIs) {
	const Bytes replacement{ 0x68, 1, 2, 3, 4 };

	Run(Build::LearnAndPlayDec2024, kLearnAndPlayBase);
	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x80, 0x00, 0xF7, 0x00 });
	EXPECT_EQ(ApplyOne(owner, "operand", 0x10, "68 @80", replacement), std::nullopt) << "it holds 0x00F70080";
	EXPECT_EQ(g_game.image[0x11], 1) << "the address is replaced too";
	ASSERT_TRUE(patches.Revert(owner, "operand"));
	EXPECT_EQ(g_game.image[0x11], 0x80) << "and restored";

	Run(Build::LearnAndPlayDec2024, 0x00A20000);
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "moved", 0x10, "68 @80", replacement), "doesn't hold")) << "another run, another address";
	Write(0x00A20010, { 0x68, 0x80, 0x00, 0xA2, 0x00 });
	EXPECT_EQ(ApplyOne(owner, "moved", 0x10, "68 @80", replacement), std::nullopt);
}

// Something else has patched the operand. Only pointing where the plugin says it does is good enough.
TEST_F(PatchGroupsTest, RefusesAnAddressThatPointsElsewhere) {
	Run(Build::LearnAndPlayDec2024, kLearnAndPlayBase);
	const Bytes replacement{ 0x68, 1, 2, 3, 4 };

	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x84, 0x00, 0xF7, 0x00 });
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "inside", 0x10, "68 @80", replacement), "doesn't hold")) << "still inside the game";
	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x00, 0x00, 0x00, 0x10 });
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "outside", 0x10, "68 @80", replacement), "doesn't hold")) << "outside it";
	EXPECT_EQ(g_game.commits, 0);
}

TEST_F(PatchGroupsTest, RefusesExpectedBytesItCannotRead) {
	for (const std::string_view text : { "", "C", "CG", "CCC", "0xCC", "??", "CC @", "CC,CC" })
		EXPECT_TRUE(RefusedFor(ApplyOne(owner, "text", 0x400010, text, { 0x90 }), "aren't hex bytes")) << '"' << text << '"';

	EXPECT_EQ(g_game.commits, 0);
}

TEST_F(PatchGroupsTest, ReplacesAsManyBytesAsItExpects) {
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "short", 0x400010, "CC CC", { 0x90 }), "expects 2 bytes and replaces 1"));
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "long", 0x400010, "CC", { 0x90, 0x90 }), "expects 1 bytes and replaces 2"));
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "address", 0x400010, "@80", { 0x90 }), "expects 4 bytes and replaces 1"));
	EXPECT_EQ(g_game.commits, 0);
}

TEST_F(PatchGroupsTest, RefusesAGroupThatChangesNothing) {
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "same", 0x400010, "CC", { 0xCC }), "the game's own"));

	const Bytes same{ 0xCC }, replacement{ 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, "CC", same }, { 0x400020, "CC", replacement } };
	EXPECT_EQ(patches.Apply(owner, "checked", sites), std::nullopt) << "a site may be there only to be checked";
}

TEST_F(PatchGroupsTest, AFailedWriteLeavesNothingBehind) {
	g_game.commitResult = PatchState::Original;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "failed", 0x400010, "CC", { 0x90 }), "the write failed"));

	g_game.commitResult = PatchState::Replaced;
	EXPECT_EQ(ApplyOne(owner, "failed", 0x400010, "CC", { 0x90 }), std::nullopt) << "its name and sites are free";
}

TEST_F(PatchGroupsTest, AnUnresolvedWriteKeepsItsSitesAndIsLeftAlone) {
	g_game.commitResult = PatchState::Unresolved;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "stuck", 0x400010, "CC", { 0x90 }), "couldn't be confirmed"));

	g_game.commitResult = PatchState::Replaced;
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "later", 0x400010, "CC", { 0x90 }), "overlaps PatchOwner's patch stuck"));
	EXPECT_FALSE(patches.Revert(owner, "stuck"));
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_EQ(g_game.restores, 0) << "bytes nobody can vouch for aren't written again";
}

TEST_F(PatchGroupsTest, RevertAllTakesOutOnlyTheOwnersGroups) {
	ASSERT_EQ(ApplyOne(owner, "one", 0x400010, "CC", { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(other, "two", 0x400020, "CC", { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(owner, "three", 0x400030, "CC", { 0x90 }), std::nullopt);

	EXPECT_TRUE(patches.RevertAll(owner));
	EXPECT_TRUE(g_game.image[0x10] == 0xCC && g_game.image[0x30] == 0xCC) << "the owner's are out";
	EXPECT_EQ(g_game.image[0x20], 0x90) << "the other mod's stays";
	EXPECT_TRUE(patches.RevertAll(owner)) << "nothing left to revert is no failure";
}

TEST_F(PatchGroupsTest, ARevertThatFailsIsReportedOnceAndNotRetried) {
	ASSERT_EQ(ApplyOne(owner, "overwritten", 0x400010, "CC", { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(owner, "fine", 0x400020, "CC", { 0x90 }), std::nullopt);
	ASSERT_TRUE(patches.Revert(owner, "fine"));

	g_game.restoreResult = PatchState::Unresolved;
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_EQ(g_game.restores, 2) << "one for each group";
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "later", 0x400010, "90", { 0xCC }), "overlaps")) << "its sites stay taken";
}
