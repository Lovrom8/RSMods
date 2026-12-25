// A plugin built with the C++ SDK, whose binaries are committed in Binaries/. The SDK is header-only and compiled
// into each plugin, so this freezes the SDK as it was at the last rebuild: every later host must still run it.
// Unlike the C plugins it builds against the current SDK, so rebuilding it with Build.ps1 re-freezes the SDK too.
#include "../../../Plugin/include/RSModsSdkMain.hpp"

#include <stdexcept>
#include <string>

namespace {
	class ConformanceSdkMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ConformanceSdkMod"; }

		std::vector<std::string_view> Needs() const override { return { RS_HUD_INTERFACE }; }

		RSModsSdk::SettingDefs Settings() const override {
			using RSModsSdk::SettingDef;
			return {
				SettingDef::Toggle("ConformanceSdkEnabled", "Conformance SDK").Default("on").Ini("Plugin.ConformanceSdkMod", "Enabled"),
				SettingDef::Numeric("ConformanceSdkCount", "Count").Range(0, 99).Default("7").Ini("Plugin.ConformanceSdkMod", "Count"),
				SettingDef::String("ConformanceSdkLabel", "Label").Default("sdk").Ini("Plugin.ConformanceSdkMod", "Label"),
				SettingDef::KeyBind("ConformanceSdkKey", "Press", "VK_F9").Ini("Plugin.ConformanceSdkMod", "Key"),
			};
		}

		bool IsEnabled(const RSModsSdk::Context& ctx) const override { return ctx.IsOn("ConformanceSdkEnabled"); }

		void OnInitialize(RSModsSdk::Context& ctx) override {
			const bool bound = ctx.BindKey("ConformanceSdkKey", [this](RSModsSdk::Context&) { ++presses_; });
			if (!bound)
				throw std::runtime_error("the key didn't bind");
		}

		void OnMenuTick(RSModsSdk::Context& ctx) override { Publish(ctx); }

		void OnSongEnter(RSModsSdk::Context&) override { ++songsEntered_; }

		void OnSongTick(RSModsSdk::Context& ctx) override { Publish(ctx); }

	private:
		int presses_ = 0;
		int songsEntered_ = 0;

		// One HUD line that shows every value the mod read through the SDK.
		void Publish(RSModsSdk::Context& ctx) const {
			const std::string line = ctx.Value("ConformanceSdkLabel") + " count=" + std::to_string(ctx.Int("ConformanceSdkCount"))
				+ " presses=" + std::to_string(presses_) + " phase=" + std::to_string(static_cast<int>(ctx.Phase()))
				+ " songs=" + std::to_string(songsEntered_);
			ctx.SetHud("state", { .anchor = RSHudTopRight, .text = line });
		}
	};
}

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	static ConformanceSdkMod mod;
	return { &mod };
}
