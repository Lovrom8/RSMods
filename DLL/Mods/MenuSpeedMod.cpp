#include "../stdafx.h"
#include "MenuSpeedMod.hpp"

#include <algorithm>
#include <stdexcept>

#include "../GameState.hpp"
#include "../MenuSpeedPolicy.hpp"
#include "MenuSpeedClocks.hpp"
#include "MenuSpeedGuitarcade.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kEnabled[] = "MenuSpeedEnabled";
	constexpr char kMultiplier[] = "MenuSpeedMultiplier";
	constexpr char kInSongs[] = "MenuSpeedInSongs";
	constexpr char kSongMultiplier[] = "MenuSpeedSongMultiplier";

	constexpr int kMinMultiplier = 1;
	constexpr int kMaxMultiplier = 10;

	// The ini can be edited by hand, past the configurator's range.
	int Multiplier(const ModContext& c, const char* key) {
		return std::clamp(c.Int(key), kMinMultiplier, kMaxMultiplier);
	}
}

SettingDefs MenuSpeedMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Menu Speed")
			.Hint("Speeds up menus, tuners, camera moves and fades. Time the game counts in menus runs faster too.")
			.Default("off")
			.Heading(Framework::SettingHeading::GameAndWindow),
		SettingDef::Numeric(kMultiplier, "Menu Speed Multiplier")
			.Hint("How many times faster the game runs outside of songs.")
			.Range(kMinMultiplier, kMaxMultiplier)
			.Default("3")
			.WithVisibleWhen(kEnabled),
		SettingDef::Toggle(kInSongs, "Speed Up Song Animations")
			.Hint("Also speeds up camera moves and effects while you play a song. The song and note detection are not affected.")
			.Default("off")
			.WithVisibleWhen(kEnabled),
		SettingDef::Numeric(kSongMultiplier, "Song Animation Multiplier")
			.Hint("How many times faster animations run during a song.")
			.Range(kMinMultiplier, kMaxMultiplier)
			.Default("2")
			.WithVisibleWhen(kInSongs),
	};
}

bool MenuSpeedMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void MenuSpeedMod::OnEnabled(ModContext& c) {
	// An unknown game version gets no patches.
	if (GameVersion::Current() == Framework::GameVersion::Build::Unknown)
		throw std::runtime_error("Menu Speed does not support this game version");

	if (!MenuSpeedClocks::Install())
		throw std::runtime_error("Menu Speed could not hook the game's clocks");

	// Without these hooks only Guitarcade's score screens stay slow.
	MenuSpeedGuitarcade::Install();

	ReadSettings(c);
}

// The hooks stay installed and pass time through at normal speed.
void MenuSpeedMod::OnDisabled(ModContext&) {
	MenuSpeedClocks::SetSpeed(1);
}

void MenuSpeedMod::OnSettingsChanged(ModContext& c) {
	ReadSettings(c);
}

void MenuSpeedMod::OnMenuTick(ModContext&) {
	UpdateSpeed();
}

void MenuSpeedMod::OnSongTick(ModContext&) {
	UpdateSpeed();
}

void MenuSpeedMod::ReadSettings(const ModContext& c) {
	menuFactor_ = Multiplier(c, kMultiplier);
	songFactor_ = c.IsOn(kInSongs) ? Multiplier(c, kSongMultiplier) : 1;
}

// MainThread keeps currentMenu up to date, so reading it here copies nothing.
void MenuSpeedMod::UpdateSpeed() const {
	if (!GameState::currentMenu.starts_with("Guitarcade"))
		MenuSpeedGuitarcade::Reset();

	MenuSpeedClocks::SetSpeed(MenuSpeedPolicy::Speed(GameState::currentMenu, menuFactor_, songFactor_,
		MenuSpeedGuitarcade::RoundLive()));
}

static Framework::ModRegistrar<MenuSpeedMod> _menuSpeedModReg;
