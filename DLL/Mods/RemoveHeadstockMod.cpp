#include "../stdafx.h"
#include "RemoveHeadstockMod.hpp"
#include "../D3D/D3D.hpp"
#include "../D3D/D3DHelper.hpp"
using Framework::ModContext;
using Framework::DrawContext;
using Framework::DrawResult;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Settings::When;
using Framework::GamePhase;
using Framework::SettingDefs;
using Framework::SettingDef;
namespace Setting = Settings::Setting;

SettingDefs RemoveHeadstockMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::RemoveHeadstockEnabled, "Headstock", "Remove Headstock")
			.Hint("Stops the headstock of the guitar being drawn.\n\"Headless\" guitar mode. Just cleans up some more of the UI.")
			.Heading(Framework::SettingHeading::HighwayAndScenery),
		SettingDef::Enum(Setting::RemoveHeadstockWhen, "Remove Headstock Mode")
			.Hint("When to hide the headstock: always, only in a song, or toggled by a hotkey.")
			.Choices({ "song", "startup" }, "song")
			.WithVisibleWhen(Setting::RemoveHeadstockEnabled)
	};
}

bool RemoveHeadstockMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::RemoveHeadstockEnabled);
}

void RemoveHeadstockMod::SyncState(ModContext& c) {
	const When when = c.When(Setting::RemoveHeadstockWhen);
	removeHeadstockInThisMenu.store(when == When::Startup || (when == When::Song && c.phase == GamePhase::Song), std::memory_order_relaxed);
}

void RemoveHeadstockMod::OnTick(ModContext&) {
	const std::string& currentMenu = GameState::currentMenu;
	if (currentMenu == "SelectionListDialog")
		return;

	const bool inTuner = GameState::Menus::IsInTuningMenus();
	const bool multiplayerTuner = inTuner && GameState::Menus::IsInMultiplayerTunerMenus();
	auto mode = TunerMode::None;
	if (inTuner)
		mode = multiplayerTuner ? TunerMode::Multiplayer : TunerMode::SinglePlayer;

	tunerMode.store(mode, std::memory_order_relaxed);
}

void RemoveHeadstockMod::OnInitialize(ModContext& c) {
	// Remove Headstock Artifacts
	c.Draw().Register("RemoveHeadstockArtifacts", 0, DrawPath::Indexed, [this](DrawContext& ctx) -> DrawResult {
		if (!removeHeadstockInThisMenu.load(std::memory_order_relaxed))
			return { DrawOutcome::Pass };

		if (tunerMode.load(std::memory_order_relaxed) == TunerMode::None)
			return { DrawOutcome::Pass };

		if (IsExtraRemoved(tuningLetters, ctx.thicc) ||
			IsExtraRemoved(tunerHighlight, ctx.thicc) ||
			IsExtraRemoved(leftyFix, ctx.thicc)) {
			return { DrawOutcome::Hide };
		}

		return { DrawOutcome::Pass };
	});

	// Remove Headstock
	c.Draw().Register("RemoveHeadstock", 1, DrawPath::Indexed, [this](DrawContext& ctx) -> DrawResult {
		const UINT stride = ctx.mesh.Stride;
		const bool possibleHeadstock = (stride == 44 || stride == 56 || stride == 60 || stride == 68 || stride == 76 || stride == 84);
		if (!possibleHeadstock)
			return { DrawOutcome::Pass };

		if (!removeHeadstockInThisMenu.load(std::memory_order_relaxed))
			return { DrawOutcome::Show };

		// Both players can share a texture with other meshes.
		if (IsExtraRemoved(headstockThicc, ctx.thicc))
			return { DrawOutcome::Hide };

		return { DrawOutcome::Pass };
	});
}

void RemoveHeadstockMod::OnEnabled(ModContext& c) {
	SyncState(c);
	active = true;
}

void RemoveHeadstockMod::OnSettingsChanged(ModContext& c) {
	if (active)
		SyncState(c);
}

void RemoveHeadstockMod::OnSongEnter(ModContext& c) {
	SyncState(c);
}

void RemoveHeadstockMod::OnSongExit(ModContext& c) {
	SyncState(c);
}

void RemoveHeadstockMod::OnDisabled(ModContext&) {
	active = false;
	removeHeadstockInThisMenu.store(false, std::memory_order_relaxed);
	tunerMode.store(TunerMode::None, std::memory_order_relaxed);
}

static Framework::ModRegistrar<RemoveHeadstockMod> _removeHeadstockReg;
