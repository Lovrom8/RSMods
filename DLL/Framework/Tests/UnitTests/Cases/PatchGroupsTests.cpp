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
			patches.Provide({ { build, base, kImageSize }, &ReadGame, &OpenFake });
		}

		// One site, matching the fake game's filler unless told otherwise.
		std::optional<std::string> ApplyOne(const IMod& mod, std::string_view name, std::uint32_t address,
			const Bytes& expected, const Bytes& replacement, const Bytes& mask = {}) {
			const PatchSite site{ address, expected, mask, replacement };
			return patches.Apply(mod, name, { &site, 1 });
		}

		PatchGroups patches;
		PatchOwner owner;
		OtherPatchOwner other;
		const Bytes filler = Bytes(kImageSize, 0xCC);
	};
}

TEST_F(PatchGroupsTest, WritesEverySiteAndPutsThemBack) {
	Write(0x400010, { 0x74, 0x10 });
	Write(0x400020, { 0x55, 0x8B, 0xEC });
	const Bytes before = g_game.image;

	const Bytes jump{ 0x74, 0x10 }, always{ 0xEB, 0x10 }, entry{ 0x55, 0x8B, 0xEC }, ret{ 0xC3, 0x90, 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, jump, {}, always }, { 0x400020, entry, {}, ret } };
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

	EXPECT_EQ(ApplyOne(owner, "offset", 0x10, { 0xCC }, { 0x90 }), std::nullopt);
	EXPECT_EQ(g_game.image[0x10], 0x90) << "an RVA is taken from the live base";
}

TEST_F(PatchGroupsTest, RefusesAnUnknownBuild) {
	Run(Build::Unknown, kSteamBase);
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "unknown", 0x400010, { 0xCC }, { 0x90 }), "game build"));

	PatchGroups unprovided;
	const Bytes expected{ 0xCC }, replacement{ 0x90 };
	const PatchSite site{ 0x400010, expected, {}, replacement };
	EXPECT_TRUE(RefusedFor(unprovided.Apply(owner, "outside", { &site, 1 }), "game build")) << "nor outside the game";
	EXPECT_TRUE(g_game.commits == 0 && g_game.image == filler) << "nothing is written";
}

TEST_F(PatchGroupsTest, RefusesABuildWithoutSites) {
	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "empty", {}), "no sites for this game build (Sept 2022)"));
}

// The second site differs in its last byte, so the first isn't written either.
TEST_F(PatchGroupsTest, OneMismatchRefusesTheWholeGroup) {
	const Bytes matching{ 0xCC, 0xCC }, differing{ 0xCC, 0xCD }, replacement{ 0x90, 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, matching, {}, replacement }, { 0x400020, differing, {}, replacement } };

	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "mismatch", sites), "0x400020 doesn't hold the expected bytes"));
	EXPECT_TRUE(g_game.commits == 0 && g_game.image == filler) << "nothing is written";
}

TEST_F(PatchGroupsTest, RefusesASiteItCannotRead) {
	g_game.readable = false;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "unreadable", 0x400010, { 0xCC }, { 0x90 }), "can't be read"));
	EXPECT_EQ(g_game.commits, 0);
}

TEST_F(PatchGroupsTest, RefusesASiteOutsideTheExecutable) {
	const Bytes two{ 0xCC, 0xCC }, replacement{ 0x90, 0x90 };
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "below", 0x3FFFFF, two, replacement), "isn't inside")) << "it starts below the image";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "past", 0x4000FF, two, replacement), "isn't inside")) << "it runs past the end";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "zero", 0, two, replacement), "isn't inside")) << "it has no address";
	EXPECT_EQ(ApplyOne(owner, "last", 0x4000FE, two, replacement), std::nullopt) << "the image's last bytes are inside";
}

TEST_F(PatchGroupsTest, RefusesAnOverlap) {
	const Bytes four(4, 0xCC), nops(4, 0x90);
	ASSERT_EQ(ApplyOne(owner, "first", 0x400010, four, nops), std::nullopt);

	EXPECT_TRUE(RefusedFor(ApplyOne(other, "tail", 0x400013, four, nops), "overlaps PatchOwner's patch first"));
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "head", 0x40000D, four, nops), "overlaps PatchOwner's patch first"));
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "own", 0x400011, { 0x90 }, { 0xCC }), "overlaps PatchOwner's patch first"))
		<< "a mod's own patch counts, even when the bytes match what it wrote";
	EXPECT_EQ(ApplyOne(other, "after", 0x400014, four, nops), std::nullopt) << "touching isn't overlapping";
	EXPECT_EQ(ApplyOne(other, "before", 0x40000C, four, nops), std::nullopt);

	const std::vector<PatchSite> selfOverlapping = { { 0x400040, four, {}, nops }, { 0x400042, four, {}, nops } };
	EXPECT_TRUE(RefusedFor(patches.Apply(owner, "self", selfOverlapping), "another site of its group"));

	ASSERT_TRUE(patches.Revert(owner, "first"));
	EXPECT_EQ(ApplyOne(other, "tail", 0x400011, { 0xCC }, { 0x90 }), std::nullopt) << "a reverted patch frees its sites";
}

TEST_F(PatchGroupsTest, NamesAreUniqueWithinAMod) {
	ASSERT_EQ(ApplyOne(owner, "name", 0x400010, { 0xCC }, { 0x90 }), std::nullopt);
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "name", 0x400020, { 0xCC }, { 0x90 }), "already has a group with that name"));
	EXPECT_EQ(ApplyOne(other, "name", 0x400030, { 0xCC }, { 0x90 }), std::nullopt) << "another mod may use it";

	EXPECT_TRUE(patches.Revert(other, "name"));
	EXPECT_EQ(g_game.image[0x10], 0x90) << "a mod reverts only its own";
}

// push [operand]; the operand is relocated, so only the opcode is known.
TEST_F(PatchGroupsTest, AMaskSkipsOnlyAddressesInTheGame) {
	Run(Build::LearnAndPlayDec2024, kLearnAndPlayBase);
	const Bytes expected{ 0x68, 0, 0, 0, 0 }, replacement{ 0x68, 1, 2, 3, 4 }, mask{ 0xFF, 0, 0, 0, 0 };

	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x80, 0x00, 0xF7, 0x00 });
	EXPECT_EQ(ApplyOne(owner, "operand", 0x10, expected, replacement, mask), std::nullopt) << "0x00F70080 is in the image";
	EXPECT_EQ(g_game.image[0x11], 1) << "skipped bytes are replaced too";
	ASSERT_TRUE(patches.Revert(owner, "operand"));
	EXPECT_EQ(g_game.image[0x11], 0x80) << "and restored to what the game had";

	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x00, 0x00, 0x00, 0x10 });
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "retargeted", 0x10, expected, replacement, mask), "skips more than addresses"))
		<< "an operand RSMods already pointed elsewhere";

	Write(kLearnAndPlayBase + 0x10, { 0x68, 0x80, 0x00, 0xF7, 0x00 });
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "part", 0x10, expected, replacement, { 0xFF, 0, 0, 0xFF, 0xFF }), "doesn't hold"))
		<< "a compared byte still has to match";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "short", 0x10, { 0x68, 0x80, 0, 0, 0 }, replacement, { 0xFF, 0xFF, 0, 0, 0 }),
		"skips more than addresses")) << "part of an operand can't be skipped";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "bits", 0x10, { 0x68, 0x80, 0, 0xF7, 0 }, replacement, { 0x0F, 0xFF, 0xFF, 0xFF, 0xFF }),
		"skips more than addresses")) << "a mask byte is 0xFF or 0";
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "nothing", 0x11, { 0, 0, 0, 0 }, { 1, 2, 3, 4 }, { 0, 0, 0, 0 }), "compares nothing"));
	EXPECT_EQ(g_game.commits, 1);
}

TEST_F(PatchGroupsTest, RefusesAGroupThatChangesNothing) {
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "same", 0x400010, { 0xCC }, { 0xCC }), "the game's own"));

	const Bytes filled{ 0xCC }, replacement{ 0x90 };
	const std::vector<PatchSite> sites = { { 0x400010, filled, {}, filled }, { 0x400020, filled, {}, replacement } };
	EXPECT_EQ(patches.Apply(owner, "checked", sites), std::nullopt) << "a site may be there only to be checked";
}

TEST_F(PatchGroupsTest, AFailedWriteLeavesNothingBehind) {
	g_game.commitResult = PatchState::Original;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "failed", 0x400010, { 0xCC }, { 0x90 }), "the write failed"));

	g_game.commitResult = PatchState::Replaced;
	EXPECT_EQ(ApplyOne(owner, "failed", 0x400010, { 0xCC }, { 0x90 }), std::nullopt) << "its name and sites are free";
}

TEST_F(PatchGroupsTest, AnUnresolvedWriteKeepsItsSitesAndIsLeftAlone) {
	g_game.commitResult = PatchState::Unresolved;
	EXPECT_TRUE(RefusedFor(ApplyOne(owner, "stuck", 0x400010, { 0xCC }, { 0x90 }), "couldn't be confirmed"));

	g_game.commitResult = PatchState::Replaced;
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "later", 0x400010, { 0xCC }, { 0x90 }), "overlaps PatchOwner's patch stuck"));
	EXPECT_FALSE(patches.Revert(owner, "stuck"));
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_EQ(g_game.restores, 0) << "bytes nobody can vouch for aren't written again";
}

TEST_F(PatchGroupsTest, RevertAllTakesOutOnlyTheOwnersGroups) {
	ASSERT_EQ(ApplyOne(owner, "one", 0x400010, { 0xCC }, { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(other, "two", 0x400020, { 0xCC }, { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(owner, "three", 0x400030, { 0xCC }, { 0x90 }), std::nullopt);

	EXPECT_TRUE(patches.RevertAll(owner));
	EXPECT_TRUE(g_game.image[0x10] == 0xCC && g_game.image[0x30] == 0xCC) << "the owner's are out";
	EXPECT_EQ(g_game.image[0x20], 0x90) << "the other mod's stays";
	EXPECT_TRUE(patches.RevertAll(owner)) << "nothing left to revert is no failure";
}

TEST_F(PatchGroupsTest, ARevertThatFailsIsReportedOnceAndNotRetried) {
	ASSERT_EQ(ApplyOne(owner, "overwritten", 0x400010, { 0xCC }, { 0x90 }), std::nullopt);
	ASSERT_EQ(ApplyOne(owner, "fine", 0x400020, { 0xCC }, { 0x90 }), std::nullopt);
	ASSERT_TRUE(patches.Revert(owner, "fine"));

	g_game.restoreResult = PatchState::Unresolved;
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_FALSE(patches.RevertAll(owner));
	EXPECT_EQ(g_game.restores, 2) << "one for each group";
	EXPECT_TRUE(RefusedFor(ApplyOne(other, "later", 0x400010, { 0x90 }, { 0xCC }), "overlaps")) << "its sites stay taken";
}
