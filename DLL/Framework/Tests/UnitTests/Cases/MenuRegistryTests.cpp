#include "Framework/MenuRegistry.hpp"

#include <cstdint>
#include <string>
#include <vector>

using Framework::MenuRegistry;
using Framework::MenuEntry;
using Framework::Availability;
using Framework::IMod;

namespace {
	const IMod* Owner(int n) { return reinterpret_cast<const IMod*>(static_cast<std::uintptr_t>(0x2000 + n)); }
}

// Entries are ordered by order ascending, then title.
TEST(MenuRegistry, RegistrationAndSorting) {
	MenuRegistry menus;
	int calledA = 0;
	int calledB = 0;
	int calledC = 0;

	menus.Register(Owner(1), "b", "Beta", 20, [&] { ++calledB; });
	menus.Register(Owner(1), "a", "Alpha", 10, [&] { ++calledA; });
	menus.Register(Owner(2), "c", "Charlie", 10, [&] { ++calledC; });

	const auto entries = menus.GetEntries();
	ASSERT_TRUE(entries.size() == 3) << "returns all 3 entries";
	EXPECT_TRUE(entries[0].title == "Alpha" &&
		entries[1].title == "Charlie" &&
		entries[2].title == "Beta") << "sorted by order asc, then title asc";

	entries[0].drawFn();
	entries[1].drawFn();
	entries[2].drawFn();
	EXPECT_TRUE(calledA == 1 && calledB == 1 && calledC == 1) << "drawFn called properly";
}

TEST(MenuRegistry, UpsertReplacesInPlace) {
	MenuRegistry menus;
	menus.Register(Owner(1), "settings", "Old Title", 5, [] {});
	menus.Register(Owner(1), "settings", "New Title", 15, [] {}, Availability::Initialized, true, true);

	const auto all = menus.GetEntries();
	EXPECT_TRUE(all.size() == 1 &&
		all[0].title == "New Title" &&
		all[0].order == 15 &&
		all[0].availability == Availability::Initialized &&
		all[0].standaloneWindow == true &&
		all[0].playerFacing == true) << "upsert replaces in place";
}

TEST(MenuRegistry, IdIsScopedPerOwner) {
	MenuRegistry menus;
	menus.Register(Owner(1), "menu", "Menu 1", 10, [] {});
	menus.Register(Owner(2), "menu", "Menu 2", 10, [] {});

	EXPECT_TRUE(menus.GetEntries().size() == 2) << "id is scoped per owner";
}

TEST(MenuRegistry, RemoveModIsOwnerScoped) {
	MenuRegistry menus;
	menus.Register(Owner(1), "m1", "Menu 1", 10, [] {});
	menus.Register(Owner(1), "m2", "Menu 2", 20, [] {});
	menus.Register(Owner(2), "m3", "Menu 3", 30, [] {});

	menus.RemoveMod(Owner(1));
	const auto all = menus.GetEntries();
	EXPECT_TRUE(all.size() == 1 && all[0].owner == Owner(2)) << "RemoveMod is owner-scoped";
}

TEST(MenuRegistry, PublishedAvailabilityGatesEntries) {
	MenuRegistry menus;
	menus.Register(Owner(1), "active_only", "Active Item", 10, [] {}, Availability::Active);
	menus.Register(Owner(2), "initialized", "Initialized Item", 20, [] {}, Availability::Initialized);
	menus.Register(Owner(3), "unsettled_active", "Unsettled Item", 30, [] {}, Availability::Active);
	menus.Register(Owner(4), "inactive_active", "Inactive Item", 40, [] {}, Availability::Active);

	// Owner 2 and 4 are initialized but not active; owner 3 isn't settled at all.
	menus.PublishAvailability({
		{ Owner(1), Availability::Active },
		{ Owner(2), Availability::Initialized },
		{ Owner(4), Availability::Initialized }
	});

	const auto entries = menus.GetEntries();
	EXPECT_TRUE(entries.size() == 2 &&
		entries[0].id == "active_only" &&
		entries[1].id == "initialized") << "snapshotted availability gates entries";
}

// Overlays are Active-only, player-facing, and a later Register with the same id turns one back into a menu.
TEST(MenuRegistry, Overlays) {
	MenuRegistry menus;
	menus.RegisterOverlay(Owner(1), "hud", 5, [] {});
	menus.RegisterOverlay(Owner(2), "hud", 5, [] {});
	menus.PublishAvailability({
		{ Owner(1), Availability::Active },
		{ Owner(2), Availability::Initialized }
	});

	auto entries = menus.GetEntries();
	EXPECT_TRUE(entries.size() == 1 && entries[0].owner == Owner(1) && entries[0].overlay && entries[0].playerFacing)
		<< "overlay shows only while its owner is Active";

	menus.Register(Owner(1), "hud", "Menu", 5, [] {});
	entries = menus.GetEntries();
	EXPECT_TRUE(entries.size() == 1 && !entries[0].overlay) << "re-registering as a menu clears overlay";
}

// One font load per owner, in order; RemoveMod drops a pending one; a loaded owner never loads again.
TEST(MenuRegistry, FontLoads) {
	MenuRegistry menus;
	int ran = 0;
	menus.RegisterFonts(Owner(1), [&] { ran += 1; });
	menus.RegisterFonts(Owner(1), [&] { ran += 10; });
	menus.RegisterFonts(Owner(2), [&] { ran += 100; });
	menus.RegisterFonts(Owner(3), [&] { ran += 1000; });
	menus.RemoveMod(Owner(3));

	auto loads = menus.TakePendingFonts();
	for (const auto& load : loads)
		load.fn();
	EXPECT_TRUE(ran == 110 && loads.size() == 2 && loads[0].owner == Owner(1) && loads[1].owner == Owner(2))
		<< "pending font loads: re-registering replaces, removed owner dropped, oldest first";
	EXPECT_TRUE(menus.TakePendingFonts().empty()) << "font loads are taken once";

	menus.RegisterFonts(Owner(1), [&] { ran += 1; });
	EXPECT_TRUE(menus.TakePendingFonts().empty()) << "a retried mod's fonts are not added to the atlas again";

	menus.RegisterFonts(Owner(3), [&] { ran += 1000; });
	EXPECT_TRUE(menus.TakePendingFonts().size() == 1) << "an owner whose load was dropped before it ran still loads";
}
