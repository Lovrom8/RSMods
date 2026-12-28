#include "../stdafx.h"
#include "ShowSongTimerMod.hpp"
#include "../SongSession.hpp"
#include "../SongTimer.hpp"

using Framework::ModContext;
using Framework::GamePhase;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::SettingDefs;
using Framework::SettingDef;
using Settings::When;
namespace Setting = Settings::Setting;

SettingDefs ShowSongTimerMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::ShowSongTimerEnabled, "ShowSongTimer", "Show Song Timer")
			.Hint("Experimental.\nIntent is to show a box with your timestamp position through the song.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Enum(Setting::ShowSongTimerWhen, "Show Song Timer Mode")
			.Hint("When to show the song timer: always, only in a song, or toggled by a hotkey.")
			.Choices({ "manual", "automatic" }, "manual")
			.WithVisibleWhen(Setting::ShowSongTimerEnabled),
		Framework::KeyBind(Setting::Key::ShowSongTimer, "Show Song Timer", "I"),
	};
}

// It has to stay Active (and tick) in manual mode too, because the timer is published through 
// ctx.Hud() every tick and HUD elements cleared whenever a mod deactivates.
bool ShowSongTimerMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::ShowSongTimerEnabled);
}

bool ShowSongTimerMod::IsAutomatic(const ModContext& c) {
	return c.When(Setting::ShowSongTimerWhen) == When::Automatic;
}

void ShowSongTimerMod::OnInitialize(ModContext& c) {
	automatic = IsAutomatic(c);

	c.Commands().BindSetting(
		Setting::Key::ShowSongTimer,
		KeyEdge::Up,
		Availability::Active,
		[this](ModContext&, const KeyEvent&) { shown = !shown; },
		{},
		"Show Song Timer");
}

// A mode flip mid-session behaves like the old activate/deactivate did: switching to automatic while in a
// song shows the timer, switching to manual hides it until the key raises it again.
void ShowSongTimerMod::OnSettingsChanged(ModContext& c) {
	const bool nowAutomatic = IsAutomatic(c);
	if (nowAutomatic == automatic) return;

	automatic = nowAutomatic;
	shown = automatic && c.phase == GamePhase::Song;
}

void ShowSongTimerMod::OnSongEnter(ModContext&) {
	if (automatic) shown = true;
}

void ShowSongTimerMod::OnSongExit(ModContext&) {
	if (automatic) shown = false;
}

void ShowSongTimerMod::OnMenuTick(ModContext& c) {
	Publish(c);
}

void ShowSongTimerMod::OnSongTick(ModContext& c) {
	Publish(c);
}

namespace {
	constexpr Framework::HudSlot kTimerSlot{ "song-timer", { Framework::HudAnchor::TopRight } };
}

// Publish the current snapshot to the shared HUD.
void ShowSongTimerMod::Publish(ModContext& c) const {
	const float seconds = shown ? SongSession::GetSongTime() : 0.f;
	const bool visible = shown && seconds != 0.f;
	kTimerSlot.Update(c, visible, visible ? SongTimer::FormatTime(seconds) : std::string{});
}

static Framework::ModRegistrar<ShowSongTimerMod> _showSongTimerReg;
