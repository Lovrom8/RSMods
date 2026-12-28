#include "Framework/HudRegistry.hpp"
#include "Framework/ModContext.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <string>

using Framework::HudAnchor;
using Framework::HudBinder;
using Framework::HudRegistry;
using Framework::HudSlot;
using Framework::IMod;

namespace {
	struct FakeHudContext {
		HudRegistry& registry;
		const IMod* mod;

		HudBinder Hud() { return HudBinder{ registry, mod }; }
	};
}

TEST(HudSlot, SetAndClearPublishAndHideElement) {
	HudRegistry registry;
	FakeHudContext ctx{ registry, TestHelpers::FakeOwner(0x2000, 1) };

	constexpr HudSlot kSlot{ "timer", { HudAnchor::TopRight, 5 } };
	kSlot.Set(ctx, "01:23", static_cast<int>(0xFF00FF00), 28);

	auto visible = registry.SnapshotVisible();
	ASSERT_EQ(visible.size(), 1u);
	EXPECT_EQ(visible[0].id, "timer");
	EXPECT_EQ(visible[0].anchor, HudAnchor::TopRight);
	EXPECT_EQ(visible[0].order, 5);
	EXPECT_TRUE(visible[0].snapshot.visible);
	EXPECT_EQ(visible[0].snapshot.text, "01:23");
	EXPECT_EQ(visible[0].snapshot.colorHex, static_cast<int>(0xFF00FF00));
	EXPECT_EQ(visible[0].snapshot.fontHeight, 28);

	kSlot.Clear(ctx);
	EXPECT_TRUE(registry.SnapshotVisible().empty());
}

TEST(HudSlot, UpdateSwitchesVisibilityInPlace) {
	HudRegistry registry;
	FakeHudContext ctx{ registry, TestHelpers::FakeOwner(0x2000, 2) };

	constexpr HudSlot kSlot{ "note", { HudAnchor::HighwayLeft, 0 } };
	kSlot.Update(ctx, true, "A4");

	auto visible = registry.SnapshotVisible();
	ASSERT_EQ(visible.size(), 1u);
	EXPECT_EQ(visible[0].snapshot.text, "A4");

	kSlot.Update(ctx, false, "ignored");
	EXPECT_TRUE(registry.SnapshotVisible().empty());
}
