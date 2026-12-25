// A small plugin to start from: it shows how far into the song you are, and a key hides that.
#include "RSModsSdkMain.hpp"

#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace {
	using RSModsSdk::Context;
	using RSModsSdk::SettingDef;

	// RSMods.ini keeps a mod's settings in [Plugin.<mod id>]. The keys start with the plugin's name, since no two mods may
	// share one.
	constexpr std::string_view kSection = "Plugin.StarterPlugin";
	constexpr std::string_view kEnabled = "StarterPluginEnabled";
	constexpr std::string_view kKey = "StarterPluginKey";

	std::string AsMinutes(float seconds) {
		const int whole = static_cast<int>(seconds);
		return std::format("{}:{:02}", whole / 60, whole % 60);
	}

	// Every hook runs on RSMods' own thread, never on two at once, and must not wait or sleep.
	class StarterPluginMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "StarterPlugin"; }

		// An RSMods without these leaves the plugin out, and the Plugins page says why.
		std::vector<std::string_view> Needs() const override { return { RS_PLAYBACK_INTERFACE, RS_HUD_INTERFACE }; }

		// The configurator and the in-game settings window show these.
		RSModsSdk::SettingDefs Settings() const override {
			return {
				SettingDef::Toggle(kEnabled, "Starter Plugin").Default("on").Ini(kSection, "Enabled")
					.Hint("Shows how far into the song you are."),
				SettingDef::KeyBind(kKey, "Show or hide the song time", "VK_F7").Ini(kSection, "Key"),
			};
		}

		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn(kEnabled); }

		void OnInitialize(Context& ctx) override {
			ctx.BindKey(kKey, [this](Context&) { shown_ = !shown_; });
		}

		void OnSongTick(Context& ctx) override {
			const auto seconds = ctx.SongTime();
			ctx.SetHud("time", { .anchor = RSHudTopRight, .text = AsMinutes(seconds.value_or(0.0f)),
				.visible = shown_ && seconds.has_value() });
		}

		// Otherwise the last time stays up in the menus.
		void OnSongExit(Context& ctx) override {
			ctx.SetHud("time", { .visible = false });
		}

	private:
		bool shown_ = true;
	};
}

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	static StarterPluginMod mod;
	return { &mod };
}
