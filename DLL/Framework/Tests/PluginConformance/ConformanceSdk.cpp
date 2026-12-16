// A plugin built with the C++ SDK, whose binaries are committed in Binaries/. The SDK is header-only and compiled
// into each plugin, so this freezes the SDK as it was at the last rebuild: every later host must still run it.
// Unlike the C plugins it builds against the current SDK, so rebuilding it with Build.ps1 re-freezes the SDK too.
#include "../../../Plugin/include/RSModsSdk.hpp"

#include <stdexcept>
#include <string>

namespace {
	int g_presses = 0;

	RSResult RSCALL CountPress(void*, RSCtx, const RSKeyEvent*) {
		++g_presses;
		return RSOk;
	}

	class ConformanceSdkMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ConformanceSdkMod"; }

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
			RSKeyBinding binding{};
			binding.structSize = sizeof(binding);
			binding.keySetting = RS_STR("ConformanceSdkKey");
			binding.action = &CountPress;
			if (ctx.Host().commands->bindSetting(ctx.Raw(), &binding) != RSOk)
				throw std::runtime_error("the key didn't bind");
		}

		void OnMenuTick(RSModsSdk::Context& ctx) override { Publish(ctx); }

		void OnSongEnter(RSModsSdk::Context&) override { ++songsEntered_; }

		void OnSongTick(RSModsSdk::Context& ctx) override { Publish(ctx); }

	private:
		int songsEntered_ = 0;

		// One HUD line that shows every value the mod read through the SDK.
		void Publish(RSModsSdk::Context& ctx) const {
			const std::string line = ctx.Value("ConformanceSdkLabel") + " count=" + std::to_string(ctx.Int("ConformanceSdkCount"))
				+ " presses=" + std::to_string(g_presses) + " phase=" + std::to_string(static_cast<int>(ctx.Phase()))
				+ " songs=" + std::to_string(songsEntered_);

			RSHudText text{};
			text.structSize = sizeof(text);
			text.anchor = RSHudTopRight;
			text.visible = 1;
			text.text = RSModsSdk::Str(line);
			text.colorArgb = 0xFFFFFFFF;
			ctx.Host().hud->set(ctx.Raw(), RS_STR("state"), &text);
		}
	};
}

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	static ConformanceSdkMod mod;
	return RSModsSdk::Start(host, { &mod }) ? 1 : 0;
}
