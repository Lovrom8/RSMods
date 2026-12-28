#include "../stdafx.h"
#include "MenuSpeedMod.hpp"

#include <stdexcept>

#include "../GameState.hpp"
#include "../MenuSpeedPolicy.hpp"
#include "../SongSession.hpp"
#include "MenuSpeedClocks.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kEnabled[] = "MenuSpeedEnabled";
	constexpr char kMultiplier[] = "MenuSpeedMultiplier";

	// A song timer that has not moved for this long means the song is not playing.
	constexpr ULONGLONG kSongStalledMs = 250;
}

SettingDefs MenuSpeedMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Menu Speed")
			.Hint("Speeds up menus, camera moves and fades. Songs and games play at normal speed. Time the game counts in menus may run faster too.")
			.Default("off")
			.Heading(Framework::SettingHeading::GameAndWindow),
		SettingDef::Numeric(kMultiplier, "Menu Speed Multiplier")
			.Hint("How many times faster the game runs outside of songs.")
			.Range(1, 10)
			.Default("3")
			.WithVisibleWhen(kEnabled),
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

	multiplier_ = c.Int(kMultiplier);
}

// The hooks stay installed and pass time through at normal speed.
void MenuSpeedMod::OnDisabled(ModContext&) {
	MenuSpeedClocks::SetSpeed(1);
}

void MenuSpeedMod::OnSettingsChanged(ModContext& c) {
	multiplier_ = c.Int(kMultiplier);
}

void MenuSpeedMod::OnMenuTick(ModContext&) {
	UpdateSpeed(false);
}

// Loading, tuning, pausing and results all count as a song, so only a moving song timer means a song is playing.
void MenuSpeedMod::OnSongTick(ModContext&) {
	const float songTime = SongSession::GetSongTime();
	const ULONGLONG now = GetTickCount64();

	if (songTime != lastSongTime_) {
		lastSongTime_ = songTime;
		lastSongMove_ = now;
	}

	UpdateSpeed(songTime > 0.f && now - lastSongMove_ < kSongStalledMs);
}

// MainThread keeps currentMenu up to date, so reading it here copies nothing.
void MenuSpeedMod::UpdateSpeed(bool songPlaying) const {
	MenuSpeedClocks::SetSpeed(MenuSpeedPolicy::Speed(GameState::currentMenu, songPlaying, multiplier_));
}

static Framework::ModRegistrar<MenuSpeedMod> _menuSpeedModReg;
