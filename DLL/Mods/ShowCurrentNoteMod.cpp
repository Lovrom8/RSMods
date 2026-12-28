#include "../stdafx.h"
#include "ShowCurrentNoteMod.hpp"
#include "GuitarSpeak.hpp"

using Framework::ModContext;
using Framework::SettingDefs;
using Framework::SettingDef;
namespace Setting = Settings::Setting;

SettingDefs ShowCurrentNoteMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::ShowCurrentNoteOnScreen, "ShowCurrentNoteOnScreen", "Show Current Note")
			.Hint("Shows the note you are currently playing on screen.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		// The overlay draws every mod's HUD text with these, so they aren't gated on this toggle.
		SettingDef::String(Setting::OnScreenFont, "On-Screen Font")
			.Hint("If RSMods needs to show text in game, what font should we use?")
			.Default("Arial")
			.ChoicesSource("SystemFonts")
			.Category("Mod Settings")
			.Heading(Framework::SettingHeading::OnScreenInfo)
			.EntryTitle("On-Screen Text"),
		SettingDef::Numeric(Setting::OnScreenFontSize, "On-Screen Font Size")
			.Hint("Size of the on-screen text RSMods draws in game.")
			.Ini("Mod Settings", "OnScreenFontSize")
			.Default("24")
			.Range(8, 80)
			.ListedUnder(Setting::OnScreenFont)
	};
}

bool ShowCurrentNoteMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::ShowCurrentNoteOnScreen);
}

void ShowCurrentNoteMod::OnSongTick(ModContext& c) {
	Publish(c, true);
}

void ShowCurrentNoteMod::OnMenuTick(ModContext& c) {
	Publish(c, false);
}

namespace {
	constexpr Framework::HudSlot kSongSlot{ "current-note-song", { Framework::HudAnchor::HighwayLeft, 0 } };
	constexpr Framework::HudSlot kMenuSlot{ "current-note-menu", { Framework::HudAnchor::MenuBanner, 0 } };
}

void ShowCurrentNoteMod::Publish(ModContext& c, bool inSong) const {
	const bool enabled = c.IsOn(Setting::ShowCurrentNoteOnScreen);
	std::string noteName;
	if (enabled)
		noteName = GuitarSpeak::GetCurrentNoteName();

	const bool showNote = enabled && !noteName.empty();
	kSongSlot.Update(c, showNote && inSong, showNote && inSong ? noteName : std::string{});
	kMenuSlot.Update(c, showNote && !inSong, showNote && !inSong ? "Current Note: " + noteName : std::string{});
}

static Framework::ModRegistrar<ShowCurrentNoteMod> _showCurrentNoteReg;
