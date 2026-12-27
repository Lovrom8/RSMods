#include "Framework/NotificationSlot.hpp"

#include <set>
#include <string>
#include <vector>

using namespace Framework::Notification;

namespace {
	// A game that shows banners until told they are over. A dismissed banner stays active until
	// FinishDismissals, as the real one plays its exit animation first.
	struct FakeGame {
		struct Banner {
			int id;
			Request request;
			bool dismissed;
		};

		bool uiReady = true;
		int nextId = 1;
		int showCalls = 0;
		int dismissCalls = 0;
		int isActiveCalls = 0;
		std::vector<Banner> banners;
		std::set<int> active;

		void FinishDismissals() {
			for (const Banner& banner : banners) {
				if (banner.dismissed)
					active.erase(banner.id);
			}
		}

		void Expire(int id) { active.erase(id); }

		const Banner& Last() const { return banners.back(); }
	};

	struct FakeBackend {
		using Handle = int;

		FakeGame* game = nullptr;

		std::optional<int> Show(const Request& request) {
			++game->showCalls;
			if (!game->uiReady)
				return std::nullopt;

			const int id = game->nextId++;
			game->banners.push_back({ id, request, false });
			game->active.insert(id);

			return id;
		}

		bool Dismiss(const int& handle) {
			++game->dismissCalls;
			if (!game->uiReady)
				return false;

			for (auto& banner : game->banners) {
				if (banner.id == handle)
					banner.dismissed = true;
			}

			return true;
		}

		std::optional<bool> IsActive(const int& handle) {
			++game->isActiveCalls;
			if (!game->uiReady)
				return std::nullopt;

			return game->active.count(handle) != 0;
		}
	};

	using TestSlot = Slot<FakeBackend>;

	Request Req(const char* body, Type type = Type::News, float seconds = 6.0f) {
		return Request{ type, "Header", body, seconds };
	}
}

// A request on an empty slot is on screen at once, with the fields it was given.
TEST(NotificationSlot, ShowsImmediatelyWhenEmpty) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });

	EXPECT_EQ(slot.Post(Req("first", Type::Mission, 4.5f)), SlotOutcome::Shown) << "outcome";

	ASSERT_EQ(game.banners.size(), 1u) << "one banner";
	EXPECT_EQ(game.Last().request.type, Type::Mission) << "type";
	EXPECT_EQ(game.Last().request.title, "Header") << "title";
	EXPECT_EQ(game.Last().request.body, "first") << "body";
	EXPECT_EQ(game.Last().request.seconds, 4.5f) << "lifetime";
	EXPECT_EQ(game.dismissCalls, 0) << "nothing to dismiss";
}

// Posting what the player already sees changes nothing, even with another lifetime.
TEST(NotificationSlot, IdenticalContentIsANoOp) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("same"));

	EXPECT_EQ(slot.Post(Req("same")), SlotOutcome::Nothing) << "same request";
	EXPECT_EQ(slot.Post(Req("same", Type::News, 20.0f)), SlotOutcome::Nothing) << "same request, longer lifetime";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "tick afterwards";

	EXPECT_EQ(game.showCalls, 1) << "shown once";
	EXPECT_EQ(game.dismissCalls, 0) << "never dismissed";
}

// A new request takes the old banner down and waits until the game says the old one is gone.
TEST(NotificationSlot, ReplacementWaitsForTheOldBannerToGoInactive) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));

	EXPECT_EQ(slot.Post(Req("new")), SlotOutcome::Nothing) << "replacement is deferred";
	EXPECT_EQ(game.dismissCalls, 1) << "old banner dismissed";
	EXPECT_EQ(game.showCalls, 1) << "new banner not shown yet";

	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "old banner still animating out";
	EXPECT_EQ(game.showCalls, 1) << "still not shown";

	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered once the old banner is inactive";
	EXPECT_EQ(game.Last().request.body, "new") << "the new text";
	EXPECT_EQ(game.dismissCalls, 1) << "dismissed only once";
}

// A banner whose own timer ran out needs no wait: the replacement shows in the same call.
TEST(NotificationSlot, ReplacementAfterNaturalExpiryShowsAtOnce) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));
	game.Expire(1);

	EXPECT_EQ(slot.Post(Req("new")), SlotOutcome::Shown) << "outcome";
	EXPECT_EQ(game.Last().request.body, "new") << "the new text";
}

// An unknown answer from the game (UI away) is not "inactive", so nothing is delivered on it.
TEST(NotificationSlot, UnknownActivityDoesNotDeliver) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));
	slot.Post(Req("new"));
	game.FinishDismissals();
	game.uiReady = false;

	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "UI away";
	EXPECT_EQ(game.showCalls, 1) << "no Show attempted on an unknown answer";

	game.uiReady = true;

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "UI back";
	EXPECT_EQ(game.Last().request.body, "new") << "the new text";
}

// Only the last of several requests made before the old banner left is ever shown.
TEST(NotificationSlot, LatestPendingRequestWins) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));
	slot.Post(Req("middle"));
	slot.Post(Req("last"));
	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered";

	ASSERT_EQ(game.banners.size(), 2u) << "old and last only";
	EXPECT_EQ(game.Last().request.body, "last") << "the last request";
	EXPECT_EQ(game.dismissCalls, 1) << "the old banner was dismissed once";
}

// Asking for the banner that is on its way out brings it back after it has gone.
TEST(NotificationSlot, RepostingTheLeavingBannerShowsItAgain) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("a"));
	slot.Post(Req("b"));

	EXPECT_EQ(slot.Post(Req("a")), SlotOutcome::Nothing) << "a is still leaving";

	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered";
	EXPECT_EQ(game.Last().request.body, "a") << "a is back, b was never shown";
	EXPECT_EQ(game.banners.size(), 2u) << "a twice";
}

// A different type with the same text is another banner.
TEST(NotificationSlot, ChangedTypeReplaces) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("text", Type::News));

	slot.Post(Req("text", Type::Mission));
	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered";
	EXPECT_EQ(game.Last().request.type, Type::Mission) << "the new type";
}

// Dismiss drops the pending request too, so it never appears after the old banner is gone.
TEST(NotificationSlot, DismissClearsPending) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));
	slot.Post(Req("new"));

	EXPECT_TRUE(slot.Dismiss()) << "something was pending";
	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "nothing to deliver";
	EXPECT_EQ(game.showCalls, 1) << "the pending request was never shown";
	EXPECT_FALSE(slot.Dismiss()) << "nothing left to take down";
}

// After Dismiss the slot still waits for the exit animation before the next banner appears.
TEST(NotificationSlot, PostAfterDismissWaitsForTheExitAnimation) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("old"));

	EXPECT_TRUE(slot.Dismiss()) << "banner taken down";
	EXPECT_EQ(slot.Post(Req("next")), SlotOutcome::Nothing) << "old banner still on screen";
	EXPECT_EQ(game.dismissCalls, 1) << "no second dismiss";

	game.FinishDismissals();

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered";
}

TEST(NotificationSlot, DismissOnAnEmptySlotDoesNothing) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });

	EXPECT_FALSE(slot.Dismiss()) << "nothing to dismiss";
	EXPECT_EQ(game.dismissCalls, 0) << "no call to the game";
}

// A request that cannot show yet is retried on later ticks, then dropped so a dead sender is not hammered.
TEST(NotificationSlot, FailedShowRetriesThenDrops) {
	FakeGame game;
	game.uiReady = false;
	TestSlot slot(FakeBackend{ &game }, 3);

	EXPECT_EQ(slot.Post(Req("a")), SlotOutcome::Nothing) << "first attempt";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "second attempt";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Dropped) << "third attempt gives up";
	EXPECT_EQ(game.showCalls, 3) << "three attempts";

	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "after dropping";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "after dropping, again";
	EXPECT_EQ(game.showCalls, 3) << "no more attempts";

	game.uiReady = true;

	EXPECT_EQ(slot.Post(Req("a")), SlotOutcome::Shown) << "a fresh request starts a fresh count";
}

TEST(NotificationSlot, FailedShowSucceedsOnALaterTick) {
	FakeGame game;
	game.uiReady = false;
	TestSlot slot(FakeBackend{ &game }, 3);
	slot.Post(Req("a"));

	game.uiReady = true;

	EXPECT_EQ(slot.Tick(), SlotOutcome::Shown) << "delivered when the UI is up";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "nothing further";
	EXPECT_EQ(game.showCalls, 2) << "one failure and one success";
}

// A caller that posts the same request every tick must not reset the retry count.
TEST(NotificationSlot, RepostingThePendingRequestKeepsTheRetryCount) {
	FakeGame game;
	game.uiReady = false;
	TestSlot slot(FakeBackend{ &game }, 3);

	EXPECT_EQ(slot.Post(Req("a")), SlotOutcome::Nothing) << "first attempt";
	EXPECT_EQ(slot.Post(Req("a")), SlotOutcome::Nothing) << "repost is a no-op";
	EXPECT_EQ(game.showCalls, 1) << "a repost makes no attempt";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Nothing) << "second attempt";
	EXPECT_EQ(slot.Tick(), SlotOutcome::Dropped) << "third attempt drops it";
}

// Idle ticks never reach the game.
TEST(NotificationSlot, TickIsQuietWhenNothingIsPending) {
	FakeGame game;
	TestSlot slot(FakeBackend{ &game });
	slot.Post(Req("a"));
	const int showCalls = game.showCalls;

	for (int tick = 0; tick < 5; ++tick)
		slot.Tick();

	EXPECT_EQ(game.showCalls, showCalls) << "no Show";
	EXPECT_EQ(game.dismissCalls, 0) << "no Dismiss";
	EXPECT_EQ(game.isActiveCalls, 0) << "no IsActive";
}
