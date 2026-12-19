#include "Framework/ResourceLedger.hpp"

#include <string>
#include <unordered_set>
#include <vector>

namespace {
	testing::AssertionResult IsSet(const std::unordered_set<std::string>& got,
		const std::unordered_set<std::string>& want)
	{
		if (got == want)
			return testing::AssertionSuccess();

		auto join = [](const std::unordered_set<std::string>& s) {
			std::string out;
			for (const auto& x : s) { if (!out.empty()) out += ","; out += x; }
			return out.empty() ? "{}" : "{" + out + "}";
		};
		return testing::AssertionFailure() << "got=" << join(got) << " want=" << join(want);
	}

	// Stable sentinel addresses for tests.
	const char kOwnerA = 0;
	const char kOwnerB = 0;
	const char kOwnerC = 0;
}

// Fresh ledger per logical group via unique local instances.
TEST(ResourceLedger, Claim) {
	{
		Framework::ResourceLedger ledger;
		EXPECT_TRUE(ledger.TryClaim(&kOwnerA, { "string-colors" })) << "claim on free resource succeeds";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "string-colors" });
		// Same owner may re-claim its own resources.
		EXPECT_TRUE(ledger.TryClaim(&kOwnerA, { "string-colors", "note-visuals" })) << "owner may overwrite its own claim";
	}

	{
		// TryClaim takes its resource list by value; an lvalue caller is still supported
		// and the caller's vector is left untouched (it is copied, not consumed).
		Framework::ResourceLedger ledger;
		std::vector<std::string> wanted = { "string-colors", "note-visuals" };
		EXPECT_TRUE(ledger.TryClaim(&kOwnerA, wanted)) << "TryClaim accepts an lvalue resource list";
		EXPECT_TRUE(wanted.size() == 2) << "TryClaim does not mutate the caller's lvalue";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "string-colors" });
		EXPECT_FALSE(ledger.TryClaim(&kOwnerB, { "string-colors" })) << "TryClaim fails when resource held by another owner";
	}
}

TEST(ResourceLedger, AllOrNothing) {
	// All-or-nothing: if one resource is taken, no resources are claimed.
	Framework::ResourceLedger ledger;
	ledger.TryClaim(&kOwnerA, { "string-colors" });
	const bool claimed = ledger.TryClaim(&kOwnerB, { "note-visuals", "string-colors" });
	EXPECT_FALSE(claimed) << "all-or-nothing: partial conflict claims nothing";
	// Verify B holds nothing (note-visuals must still be free).
	EXPECT_TRUE(ledger.TryClaim(&kOwnerC, { "note-visuals" })) << "all-or-nothing: free resource not claimed on partial failure";
}

TEST(ResourceLedger, ReleaseAndPublish) {
	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "player-volume" });
		ledger.Release(&kOwnerA);
		EXPECT_TRUE(ledger.TryClaim(&kOwnerB, { "player-volume" })) << "Release frees resource for a new owner";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.Release(&kOwnerA); // safe on empty ledger
		EXPECT_TRUE(true) << "Release on non-holding owner is a no-op (no crash)";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "song-speed", "scroll-speed" });
		// Publish replaces the held set; scroll-speed is dropped.
		ledger.Publish(&kOwnerA, { "song-speed" });
		// scroll-speed is now free — another owner can take it.
		EXPECT_TRUE(ledger.TryClaim(&kOwnerB, { "scroll-speed" })) << "Publish drops absent resources from previous claim";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.Publish(&kOwnerA, {});
		EXPECT_TRUE(ledger.TryClaim(&kOwnerB, { "any-resource" })) << "Publish with empty set is equivalent to Release";
	}
}

TEST(ResourceLedger, HeldExcluding) {
	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "string-colors" });
		ledger.TryClaim(&kOwnerB, { "note-visuals" });
		const auto held = ledger.HeldExcluding(&kOwnerA);
		EXPECT_TRUE(IsSet(held, { "note-visuals" })) << "HeldExcluding omits the caller's own resources";
	}

	{
		Framework::ResourceLedger ledger;
		ledger.TryClaim(&kOwnerA, { "string-colors" });
		ledger.TryClaim(&kOwnerB, { "note-visuals" });
		const auto held = ledger.HeldExcluding(&kOwnerC);
		EXPECT_TRUE(IsSet(held, { "string-colors", "note-visuals" })) << "HeldExcluding returns all other owners' resources";
	}

	{
		Framework::ResourceLedger ledger;
		EXPECT_TRUE(ledger.HeldExcluding(&kOwnerA).empty()) << "HeldExcluding on empty ledger returns empty set";
	}
}

TEST(ResourceLedger, Contention) {
	// Contention: two owners race on the same resource; first wins, second loses.
	Framework::ResourceLedger ledger;
	const bool firstWon  = ledger.TryClaim(&kOwnerA, { "tone-slot" });
	const bool secondWon = ledger.TryClaim(&kOwnerB, { "tone-slot" });
	EXPECT_TRUE(firstWon) << "contention: first TryClaim wins";
	EXPECT_FALSE(secondWon) << "contention: second TryClaim loses";
}
