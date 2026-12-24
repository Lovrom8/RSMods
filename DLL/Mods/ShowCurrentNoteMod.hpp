#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "../Plugin/include/RSModsSdk.hpp"

// Written against the plugin SDK, as a plugin would be, so that RSMods uses what it offers.
class ShowCurrentNoteMod final : public RSModsSdk::Mod {
public:
	std::string_view Id() const override { return "ShowCurrentNoteMod"; }

	RSModsSdk::SettingDefs Settings() const override {
		using RSModsSdk::SettingDef;

		return {
			SettingDef::Toggle(kShown, kShown, "Show Current Note")
				.Hint("Shows the note you are currently playing on screen.")
				.Heading(Framework::SettingHeading::OnScreenInfo),
			// The overlay draws every mod's HUD text with these, so they aren't gated on this toggle.
			SettingDef::String(kFont, "On-Screen Font")
				.Hint("If RSMods needs to show text in game, what font should we use?")
				.Default("Arial")
				.ChoicesSource("SystemFonts")
				.Category("Mod Settings")
				.Heading(Framework::SettingHeading::OnScreenInfo)
				.EntryTitle("On-Screen Text"),
			SettingDef::Numeric("OnScreenFontSize", "On-Screen Font Size")
				.Hint("Size of the on-screen text RSMods draws in game.")
				.Ini("Mod Settings", "OnScreenFontSize")
				.Default("24")
				.Range(8, 80)
				.ListedUnder(kFont)
		};
	}

	bool IsEnabled(const RSModsSdk::Context& ctx) const override { return ctx.IsOn(kShown); }

	void OnSongTick(RSModsSdk::Context& ctx) override { Show(ctx, true); }
	void OnMenuTick(RSModsSdk::Context& ctx) override { Show(ctx, false); }

	// E2 for 40, the lowest string of a guitar; empty for -1, which is no note.
	static std::string NameOf(int note) {
		constexpr std::array<std::string_view, 12> kLetters = {
			"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
		};
		if (note < 0)
			return {};

		const int octave = note / 12 - 1;
		return std::string(kLetters[note % 12]) + std::to_string(octave);
	}

private:
	static constexpr std::string_view kShown = "ShowCurrentNoteOnScreen";
	static constexpr std::string_view kFont = "OnScreenFont";

	static void Show(RSModsSdk::Context& ctx, bool inSong) {
		const auto heard = ctx.Heard();
		const std::string note = heard ? NameOf(heard->note) : std::string();
		const std::string menuLine = "Current Note: " + note;

		ctx.SetHud("current-note-song", { .anchor = RSHudHighwayLeft, .text = note, .visible = inSong && !note.empty() });
		ctx.SetHud("current-note-menu", { .anchor = RSHudMenuBanner, .text = menuLine, .visible = !inSong && !note.empty() });
	}
};
