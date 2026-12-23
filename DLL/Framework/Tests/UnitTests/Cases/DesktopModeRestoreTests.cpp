#include "DesktopModeRestore.hpp"

#include <string>
#include <vector>

namespace {
	using DesktopModeRestore::Mode;
	using DesktopModeRestore::Window;
	using DesktopModeRestore::ShouldReapply;
	using DesktopModeRestore::ShouldRestore;

	constexpr Mode game{ 1366, 768, 32, 60 };
	constexpr Mode desktop{ 1920, 1200, 32, 60 };
	constexpr unsigned long popup = 0x80000000UL;
	constexpr unsigned long minimized = 0x20000000UL;
	constexpr unsigned long visible = 0x10000000UL;
	constexpr unsigned long overlapped = 0x00CF0000UL;
	constexpr Window fullscreen{ popup | visible, true };
	constexpr Window minimizedFullscreen{ popup | visible | minimized, true };

	constexpr Mode modes[] = {
		{}, game, desktop, { 1366, 768, 32, 59 }, { 1366, 768, 16, 60 }, { 1920, 1200, 32, 144 }, { 0, 768, 32, 60 },
	};
	constexpr unsigned long styles[] = {
		popup | visible, popup | visible | minimized, overlapped | visible, overlapped | visible | minimized, popup,
	};
}

TEST(DesktopModeRestoreTests, RestoresAfterMinimizeInGameMode) {
	EXPECT_TRUE(ShouldRestore(game, desktop, true, true));
}

TEST(DesktopModeRestoreTests, KeepsModeWhenNotMinimized) {
	EXPECT_FALSE(ShouldRestore(game, desktop, true, false));
}

TEST(DesktopModeRestoreTests, KeepsModeWhenWindowWasNotTopmost) {
	EXPECT_FALSE(ShouldRestore(game, desktop, false, true));
}

TEST(DesktopModeRestoreTests, NothingToRestoreAtDesktopMode) {
	EXPECT_FALSE(ShouldRestore(desktop, desktop, true, true));
}

TEST(DesktopModeRestoreTests, RefreshRateAloneCounts) {
	EXPECT_TRUE(ShouldRestore({ 1920, 1200, 32, 144 }, desktop, true, true));
}

TEST(DesktopModeRestoreTests, UnreadModesDoNothing) {
	EXPECT_FALSE(ShouldRestore({}, desktop, true, true));
	EXPECT_FALSE(ShouldRestore(game, {}, true, true));
}

TEST(DesktopModeRestoreTests, ReappliesOnCleanReturn) {
	EXPECT_TRUE(ShouldReapply(game, desktop, minimizedFullscreen, desktop, minimizedFullscreen));
}

TEST(DesktopModeRestoreTests, ReappliesWhenAlreadyRestoredFromMinimize) {
	EXPECT_TRUE(ShouldReapply(game, desktop, minimizedFullscreen, desktop, fullscreen));
}

TEST(DesktopModeRestoreTests, DropsWhenModeChangedWhileAway) {
	EXPECT_FALSE(ShouldReapply(game, desktop, minimizedFullscreen, game, minimizedFullscreen));
	EXPECT_FALSE(ShouldReapply(game, desktop, minimizedFullscreen, { 1280, 720, 32, 60 }, minimizedFullscreen));
}

TEST(DesktopModeRestoreTests, DropsWhenGameLeftFullscreenWhileAway) {
	// Leaving fullscreen gives the frame back and drops topmost.
	EXPECT_FALSE(ShouldReapply(game, desktop, minimizedFullscreen, desktop, { overlapped | visible | minimized, false }));
	EXPECT_FALSE(ShouldReapply(game, desktop, minimizedFullscreen, desktop, { overlapped | visible | minimized, true }));
	EXPECT_FALSE(ShouldReapply(game, desktop, minimizedFullscreen, desktop, { popup | visible | minimized, false }));
}

TEST(DesktopModeRestoreTests, NeverReappliesForAWindowThatWasNotTopmost) {
	constexpr Window plain{ popup | visible | minimized, false };
	EXPECT_FALSE(ShouldReapply(game, desktop, plain, desktop, plain));
}

TEST(DesktopModeRestoreTests, NeverReappliesWithoutStoredMode) {
	EXPECT_FALSE(ShouldReapply({}, desktop, minimizedFullscreen, desktop, minimizedFullscreen));
	EXPECT_FALSE(ShouldReapply(desktop, desktop, minimizedFullscreen, desktop, minimizedFullscreen));
}

TEST(DesktopModeRestoreLaws, RestoreNeedsIconicTopmostAndDifferentValidModes) {
	for (const Mode& current : modes)
		for (const Mode& registry : modes)
			for (int flags = 0; flags < 4; ++flags) {
				const bool topmost = (flags & 1) != 0;
				const bool iconic = (flags & 2) != 0;
				const bool want = topmost && iconic && DesktopModeRestore::Valid(current)
					&& DesktopModeRestore::Valid(registry) && !DesktopModeRestore::Same(current, registry);
				EXPECT_EQ(ShouldRestore(current, registry, topmost, iconic), want);
			}
}

TEST(DesktopModeRestoreLaws, ReapplyOnlyOntoTheRestoredDesktop) {
	for (const Mode& storedGame : modes)
		for (const Mode& current : modes)
			for (unsigned long style : styles)
				for (int topmost = 0; topmost < 2; ++topmost) {
					const Window now{ style, topmost != 0 };
					if (ShouldReapply(storedGame, desktop, minimizedFullscreen, current, now)) {
						EXPECT_TRUE(DesktopModeRestore::Same(current, desktop));
						EXPECT_FALSE(DesktopModeRestore::Same(storedGame, desktop));
						EXPECT_TRUE(now.topmost);
						EXPECT_EQ(now.style & ~DesktopModeRestore::kTransientStyleBits, popup);
					}
				}
}

TEST(DesktopModeRestoreLaws, UntouchedRoundTripReapplies) {
	// Whatever was restored comes back if nothing changed while away, minimized or not.
	for (const Mode& current : modes)
		for (const Mode& registry : modes)
			for (unsigned long style : styles) {
				if (!ShouldRestore(current, registry, true, true))
					continue;
				const Window stored{ style | minimized, true };
				EXPECT_TRUE(ShouldReapply(current, registry, stored, registry, stored));
				EXPECT_TRUE(ShouldReapply(current, registry, stored, registry, { style & ~minimized, true }));
			}
}

TEST(DesktopModeRestoreLaws, AnyNonTransientStyleChangeDrops) {
	for (int bit = 0; bit < 32; ++bit) {
		const unsigned long flip = 1UL << bit;
		const Window changed{ minimizedFullscreen.style ^ flip, true };
		const bool transient = (flip & DesktopModeRestore::kTransientStyleBits) != 0;
		EXPECT_EQ(ShouldReapply(game, desktop, minimizedFullscreen, desktop, changed), transient) << "bit " << bit;
	}
}

TEST(DesktopModeRestoreTests, GateNeedsDxvkAndNoWine) {
	EXPECT_TRUE(DesktopModeRestore::Applies(false, true));
	EXPECT_FALSE(DesktopModeRestore::Applies(true, true));
	EXPECT_FALSE(DesktopModeRestore::Applies(false, false));
}

namespace {
	// The decisions ForwardActivateApp takes, driven by the same predicates and the same single stored mode.
	struct Sequence {
		bool stored = false;
		Window storedWindow;
		Mode restoredDesktop;
		std::vector<std::string> decisions;

		void Loss(Mode current, Mode registry, bool topmost, bool iconicAfter, Window window) {
			if (stored)
				return;
			if (ShouldRestore(current, registry, topmost, iconicAfter)) {
				decisions.push_back("restore");
				stored = true;
				storedWindow = window;
				restoredDesktop = registry;
			}
		}

		void Return(Mode current, Window window) {
			if (!stored)
				return;
			stored = false;
			if (ShouldReapply(game, restoredDesktop, storedWindow, current, window))
				decisions.push_back("reapply");
		}
	};
}

TEST(DesktopModeRestoreTests, LossAndReturnSequenceRestoresAndReappliesOnce) {
	Sequence sequence;
	sequence.Loss(game, desktop, true, true, minimizedFullscreen);
	sequence.Loss(desktop, desktop, true, true, minimizedFullscreen);
	sequence.Return(desktop, minimizedFullscreen);
	sequence.Return(game, fullscreen);
	EXPECT_EQ(sequence.decisions, (std::vector<std::string>{ "restore", "reapply" }));

	sequence.Loss(game, desktop, true, true, minimizedFullscreen);
	sequence.Return(desktop, minimizedFullscreen);
	EXPECT_EQ(sequence.decisions, (std::vector<std::string>{ "restore", "reapply", "restore", "reapply" }));
}

TEST(DesktopModeRestoreTests, SequenceDropsTheStoredModeOnAChangedReturn) {
	Sequence sequence;
	sequence.Loss(game, desktop, true, true, minimizedFullscreen);
	sequence.Return({ 1280, 720, 32, 60 }, minimizedFullscreen);
	sequence.Return(desktop, minimizedFullscreen);
	EXPECT_EQ(sequence.decisions, (std::vector<std::string>{ "restore" }));
}
