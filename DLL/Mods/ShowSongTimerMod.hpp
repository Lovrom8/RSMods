#pragma once

#include <format>
#include <string>
#include <string_view>

#include "../Plugin/include/RSModsSdk.hpp"

// Written against the plugin SDK, as a plugin would be, so that RSMods uses what it offers.
class ShowSongTimerMod final : public RSModsSdk::Mod {
public:
	std::string_view Id() const override { return "ShowSongTimerMod"; }

	RSModsSdk::SettingDefs Settings() const override {
		using RSModsSdk::SettingDef;

		return {
			SettingDef::Toggle(kEnabled, "ShowSongTimer", "Show Song Timer")
				.Hint("Experimental.\nIntent is to show a box with your timestamp position through the song.")
				.Heading(Framework::SettingHeading::OnScreenInfo),
			SettingDef::Enum(kWhen, "Show Song Timer Mode")
				.Hint("When to show the song timer: always, only in a song, or toggled by a hotkey.")
				.Choices({ "manual", "automatic" }, "manual")
				.WithVisibleWhen(kEnabled),
			SettingDef::KeyBind(kKey, "Show Song Timer", "I"),
		};
	}

	// Active in manual mode too, since the key works and the line stays up only while it is.
	bool IsEnabled(const RSModsSdk::Context& ctx) const override { return ctx.IsOn(kEnabled); }

	void OnInitialize(RSModsSdk::Context& ctx) override {
		automatic_ = IsAutomatic(ctx);

		const auto toggle = [this](RSModsSdk::Context& pressed) {
			shown_ = !shown_;
			pressed.Log(shown_ ? "The key shows the song timer" : "The key hides the song timer");
		};
		ctx.BindKey(kKey, toggle, { .edge = RSEdgeUp });
	}

	// Switching to automatic during a song shows the timer. Switching to manual hides it until the key is pressed.
	void OnSettingsChanged(RSModsSdk::Context& ctx) override {
		const bool nowAutomatic = IsAutomatic(ctx);
		if (nowAutomatic == automatic_)
			return;

		automatic_ = nowAutomatic;
		shown_ = automatic_ && ctx.Phase() == RSPhaseSong;
	}

	void OnSongEnter(RSModsSdk::Context&) override {
		if (automatic_)
			shown_ = true;
	}

	void OnSongExit(RSModsSdk::Context&) override {
		if (automatic_)
			shown_ = false;
	}

	void OnTick(RSModsSdk::Context& ctx) override {
		const float seconds = shown_ ? ctx.SongTime().value_or(0.0f) : 0.0f;
		const bool started = seconds != 0.0f;
		const std::string time = started ? TextOf(seconds) : std::string();
		ctx.SetHud("song-timer", { .anchor = RSHudTopRight, .text = time, .visible = started });
	}

	// 01m:05s, with the hours in front once there are any.
	static std::string TextOf(float seconds) {
		const int whole = static_cast<int>(seconds);
		const int hours = whole / 3600;
		const std::string rest = std::format("{:02}m:{:02}s", whole / 60 % 60, whole % 60);
		return hours > 0 ? std::format("{:02}h:{}", hours, rest) : rest;
	}

private:
	static constexpr std::string_view kEnabled = "ShowSongTimerEnabled";
	static constexpr std::string_view kWhen = "ShowSongTimerWhen";
	static constexpr std::string_view kKey = "ShowSongTimerKey";

	static bool IsAutomatic(const RSModsSdk::Context& ctx) { return ctx.Value(kWhen) == "automatic"; }

	// Flipped by the key, and by a song's start and end in automatic mode.
	bool shown_ = false;
	bool automatic_ = false;
};
