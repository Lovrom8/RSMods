#include "Framework/HudRegistry.hpp"

#include <cstdint>
#include <string>
#include <vector>

using Framework::HudRegistry;
using Framework::HudElement;
using Framework::HudText;
using Framework::HudPlacement;
using Framework::HudAnchor;
using Framework::HudArea;
using Framework::HudBand;
using Framework::HudAlign;
using Framework::IMod;

namespace {
	// Owners are opaque keys the registry never dereferences, so fake distinct addresses stand in for mods.
	const IMod* Owner(int n) { return reinterpret_cast<const IMod*>(static_cast<std::uintptr_t>(0x1000 + n)); }

	HudText Text(bool visible, std::string text) {
		HudText t;
		t.visible = visible;
		t.text = std::move(text);
		return t;
	}

	const HudElement* Find(const std::vector<HudElement>& v, const IMod* owner, const std::string& id) {
		for (const auto& e : v) {
			if (e.owner == owner && e.id == id)
				return &e;
		}
		return nullptr;
	}
}

TEST(HudRegistry, OnlyVisibleElementsReturned) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(true, "shown"));
	hud.Set(Owner(1), "b", { HudAnchor::TopLeft, 1 }, Text(false, "hidden"));
	const auto snap = hud.SnapshotVisible();
	EXPECT_TRUE(snap.size() == 1 && snap[0].id == "a") << "only visible elements returned";
}

TEST(HudRegistry, PlacementRoundTrips) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopRight, 7 }, Text(true, "x"));
	const auto snap = hud.SnapshotVisible();
	const HudElement* e = Find(snap, Owner(1), "a");
	EXPECT_TRUE(e && e->anchor == HudAnchor::TopRight && e->order == 7) << "anchor + order round-trip";
}

// Same (owner, id) upserts in place - replaces snapshot and placement, never duplicates.
TEST(HudRegistry, UpsertReplacesInPlace) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(true, "first"));
	hud.Set(Owner(1), "a", { HudAnchor::TopCenter, 3 }, Text(true, "second"));
	const auto snap = hud.SnapshotVisible();
	const HudElement* e = Find(snap, Owner(1), "a");
	EXPECT_TRUE(snap.size() == 1 && e && e->snapshot.text == "second"
		&& e->anchor == HudAnchor::TopCenter && e->order == 3) << "upsert replaces in place";
}

TEST(HudRegistry, HiddenUpsertRetracts) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(true, "on"));
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(false, "off"));
	EXPECT_TRUE(hud.SnapshotVisible().empty()) << "visible:false hides an element";
}

TEST(HudRegistry, IdIsScopedPerOwner) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(true, "one"));
	hud.Set(Owner(2), "a", { HudAnchor::TopLeft, 0 }, Text(true, "two"));
	EXPECT_TRUE(hud.SnapshotVisible().size() == 2) << "id is scoped per owner";
}

TEST(HudRegistry, RemoveModIsOwnerScoped) {
	HudRegistry hud;
	hud.Set(Owner(1), "a", { HudAnchor::TopLeft, 0 }, Text(true, "one"));
	hud.Set(Owner(1), "b", { HudAnchor::TopLeft, 1 }, Text(true, "two"));
	hud.Set(Owner(2), "a", { HudAnchor::TopLeft, 0 }, Text(true, "keep"));
	hud.RemoveMod(Owner(1));
	const auto snap = hud.SnapshotVisible();
	EXPECT_TRUE(snap.size() == 1 && snap[0].owner == Owner(2)) << "RemoveMod is owner-scoped";
}

// Full-display bands match the old overlay's LONG-truncated formulas exactly.
TEST(HudRegistry, FullDisplayBandsMatchLegacy) {
	const float w = 1920.0f;
	const float h = 1080.0f;
	const HudArea full{ 0.0f, 0.0f, w, h };
	const auto legacy = [](float v) { return static_cast<float>(static_cast<long>(v)); };

	const HudBand tr = Framework::AnchorBand(HudAnchor::TopRight, full);
	EXPECT_TRUE(tr.left == legacy(w - w / 16.0f) && tr.right == legacy(w - w / 96.0f)
		&& tr.top == legacy(h / 54.0f) && tr.align == HudAlign::Right) << "TopRight matches legacy band";

	const HudBand tc = Framework::AnchorBand(HudAnchor::TopCenter, full);
	EXPECT_TRUE(tc.left == legacy(w / 2.0f - w / 38.4f)
		&& tc.right == legacy(w / 2.0f + w / 38.4f) && tc.align == HudAlign::Center) << "TopCenter matches legacy band";

	const HudBand hl = Framework::AnchorBand(HudAnchor::HighwayLeft, full);
	EXPECT_TRUE(hl.left == legacy(w / 5.5f) && hl.top == legacy(h / 1.75f)
		&& hl.align == HudAlign::Left) << "HighwayLeft matches legacy band";

	const HudBand tl = Framework::AnchorBand(HudAnchor::TopLeft, full);
	EXPECT_TRUE(tl.left == legacy(w / 96.0f) && tl.top == legacy(h / 54.0f)) << "TopLeft matches legacy band";

	const HudBand br = Framework::AnchorBand(HudAnchor::BottomRight, full);
	EXPECT_TRUE(br.left == tr.left && br.right == tr.right
		&& br.upward && br.bottom == legacy(h - h / 54.0f) && br.align == HudAlign::Right)
		<< "BottomRight mirrors TopRight from the bottom edge";
	EXPECT_TRUE(!tr.upward && !tl.upward) << "top anchors stack downward";
}

// A confined area shifts every band by its left edge and scales by its width.
TEST(HudRegistry, ConfinedAreaShiftsBands) {
	const HudArea band{ 1280.0f, 0.0f, 2560.0f, 1440.0f };
	const HudArea plain{ 0.0f, 0.0f, 2560.0f, 1440.0f };
	const HudBand confined = Framework::AnchorBand(HudAnchor::TopRight, band);
	const HudBand reference = Framework::AnchorBand(HudAnchor::TopRight, plain);
	EXPECT_TRUE(confined.left == reference.left + 1280.0f
		&& confined.right == reference.right + 1280.0f && confined.top == reference.top)
		<< "confined band is the 16:9 band shifted";
}

// 32:9 is confined to a centred 16:9 band; displays not wider than the aspect stay full.
TEST(HudRegistry, CenteredArea) {
	const HudArea wide = Framework::CenteredArea(5120.0f, 1440.0f, 16.0f / 9.0f);
	EXPECT_TRUE(wide.left == 1280.0f && wide.width == 2560.0f && wide.height == 1440.0f) << "32:9 centres a 16:9 band";

	const HudArea exact = Framework::CenteredArea(1920.0f, 1080.0f, 16.0f / 9.0f);
	EXPECT_TRUE(exact.left == 0.0f && exact.width == 1920.0f) << "16:9 display stays full";

	const HudArea narrow = Framework::CenteredArea(1280.0f, 1024.0f, 16.0f / 9.0f);
	EXPECT_TRUE(narrow.left == 0.0f && narrow.width == 1280.0f) << "narrower display stays full";

	const HudArea none = Framework::CenteredArea(5120.0f, 1440.0f, 0.0f);
	EXPECT_TRUE(none.left == 0.0f && none.width == 5120.0f) << "aspect 0 means whole display";
}

// SetLayoutAspect drives LayoutArea; 0 and junk values fall back to the whole display.
TEST(HudRegistry, SetLayoutAspect) {
	HudRegistry hud;
	EXPECT_TRUE(hud.LayoutArea(5120.0f, 1440.0f).width == 5120.0f) << "default layout is the whole display";

	hud.SetLayoutAspect(16.0f / 9.0f);
	const HudArea confined = hud.LayoutArea(5120.0f, 1440.0f);
	EXPECT_TRUE(confined.left == 1280.0f && confined.width == 2560.0f) << "SetLayoutAspect confines the layout";

	hud.SetLayoutAspect(0.0f);
	EXPECT_TRUE(hud.LayoutArea(5120.0f, 1440.0f).width == 5120.0f) << "SetLayoutAspect(0) restores the whole display";

	hud.SetLayoutAspect(-2.0f);
	EXPECT_TRUE(hud.LayoutArea(5120.0f, 1440.0f).width == 5120.0f) << "negative aspect is ignored";
}
