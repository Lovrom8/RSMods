// A plugin built with the SDK, run through the host side of the ABI as the loader will run one: registered from its
// RSModsPluginMain, then driven by the registry like an in-tree mod. HeadlessHostTests does the same for an IMod.
//
// The host is the framework's process-wide singletons, so the suite runs in a process of its own ("Isolated"). Its
// steps share one host and run in order: run the whole suite, not one step.

#include "Framework/Framework.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Plugin/include/RSModsSdk.hpp"

#include <array>
#include <chrono>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace Framework;
using RSModsSdk::Context;
using TestHelpers::FakeIni;
using TestHelpers::MakeKeyEvent;

namespace {
	// The registry owns the mods, so the test reads what they did from here.
	struct Observed {
		int initialized = 0;
		int enabled = 0;
		int disabled = 0;
		int ticks = 0;
		int songEntered = 0;
		int presses = 0;
		int prepared = 0;
		RSResult bindFromInitialize = RSErr;
		RSResult bindFromTick = RSOk;
		RSResult processorFromInitialize = RSErr;
		bool failNextTick = false;
		const RSHost* host = nullptr;
	} g_observed;

	RSResult RSCALL CountPress(void*, RSCtx, const RSKeyEvent*) {
		++g_observed.presses;
		return RSOk;
	}

	RSKeyBinding KeyBinding() {
		RSKeyBinding binding{};
		binding.structSize = sizeof(binding);
		binding.keySetting = RS_STR("PluginHostedKey");
		binding.action = &CountPress;
		return binding;
	}

	// Halves every sample, with no delay.
	RSResult RSCALL PrepareProcessor(void*, uint32_t, const RSCaptureFormat*) {
		++g_observed.prepared;
		return RSOk;
	}

	int32_t RSCALL ProcessHalf(void*, uint32_t, float* const* channels, uint32_t channelCount, uint32_t frames, int32_t active) {
		if (!active)
			return 0;

		for (uint32_t channel = 0; channel < channelCount; ++channel) {
			for (uint32_t frame = 0; frame < frames; ++frame)
				channels[channel][frame] *= 0.5f;
		}
		return 1;
	}

	uint32_t RSCALL NoLatency(void*, uint32_t) {
		return 0;
	}

	const RSInputProcessor kHalver{ sizeof(RSInputProcessor), &PrepareProcessor, &ProcessHalf, &NoLatency };

	RSHudText HudLine(RSHudAnchor anchor) {
		RSHudText text{};
		text.structSize = sizeof(text);
		text.anchor = anchor;
		text.visible = 1;
		text.text = RS_STR("plugin hosted");
		text.colorArgb = 0xFFFFFFFF;
		return text;
	}

	class PluginHostedMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "PluginHostedMod"; }

		SettingDefs Settings() const override {
			return {
				Toggle("PluginHostedEnabled", "Plugin hosted").Ini("Plugin.PluginHostedMod", "Enabled"),
				KeyBind("PluginHostedKey", "Plugin hosted key", "VK_F9").Ini("Plugin.PluginHostedMod", "Key"),
			};
		}

		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn("PluginHostedEnabled"); }

		void OnInitialize(Context& ctx) override {
			++g_observed.initialized;
			const RSKeyBinding binding = KeyBinding();
			g_observed.bindFromInitialize = ctx.Host().commands->bindSetting(ctx.Raw(), &binding);
			g_observed.processorFromInitialize = ctx.Host().audio->addProcessor(ctx.Raw(), &kHalver, nullptr, 0);
		}

		void OnEnabled(Context&) override { ++g_observed.enabled; }
		void OnDisabled(Context&) override { ++g_observed.disabled; }
		void OnSongEnter(Context&) override { ++g_observed.songEntered; }

		void OnTick(Context& ctx) override {
			if (g_observed.failNextTick)
				throw std::runtime_error("tick failed");

			++g_observed.ticks;
			const RSHudText line = HudLine(RSHudTopLeft);
			ctx.Host().hud->set(ctx.Raw(), RS_STR("line"), &line);

			const RSHudText unknownAnchor = HudLine(static_cast<RSHudAnchor>(99));
			ctx.Host().hud->set(ctx.Raw(), RS_STR("bad"), &unknownAnchor);

			const RSKeyBinding binding = KeyBinding();
			g_observed.bindFromTick = ctx.Host().commands->bindSetting(ctx.Raw(), &binding);
		}
	};

	// Takes the first mod's Id, so the host refuses it.
	class DuplicateMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "PluginHostedMod"; }
	};

	// Only core ships the GUI controls a named editor opens.
	class EditorMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "EditorMod"; }

		SettingDefs Settings() const override {
			return { String("EditorModColors", "Colors").Ini("Plugin.EditorMod", "Colors").WithEditor("HighwayColors") };
		}
	};

	// A plugin's own setup program is allowed.
	class SetupProgramMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "SetupProgramMod"; }

		SettingDefs Settings() const override {
			return { String("SetupProgramModSetup", "Setup").Ini("Plugin.SetupProgramMod", "Setup").WithEditor("exe:Setup.exe") };
		}
	};

	class FailingEnabledMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "FailingEnabledMod"; }
		bool IsEnabled(const Context&) const override { throw std::runtime_error("no idea"); }
	};

	int32_t RSCALL TestPluginMain(const RSHost* host) {
		static PluginHostedMod hosted;
		static DuplicateMod duplicate;
		static EditorMod editor;
		static SetupProgramMod setupProgram;
		static FailingEnabledMod failingEnabled;

		g_observed.host = host;
		return RSModsSdk::Start(host, { &hosted, &duplicate, &editor, &setupProgram, &failingEnabled }) ? 1 : 0;
	}

	int32_t RSCALL RefusingPluginMain(const RSHost*) {
		return 0;
	}

	void Press(unsigned int virtualKey) {
		Inbox().PostKeyEvent(MakeKeyEvent(virtualKey, KeyEdge::Down));
	}

	// One pass of the host's loop: commands, then the maintenance tick.
	void Pass(GamePhase phase) {
		Inbox().WaitUntil(std::chrono::steady_clock::now());
		Registry().DispatchCommands(phase, true);
		Registry().Tick(phase);
	}

	ModStatusKind StatusOf(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return status.kind;
		}
		return ModStatusKind::Registered;
	}

	bool StatusListed(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return true;
		}
		return false;
	}

	const HudElement* HudElementNamed(const std::vector<HudElement>& elements, std::string_view id) {
		for (const HudElement& element : elements) {
			if (element.id == id)
				return &element;
		}
		return nullptr;
	}

	const RSInterfaceHeader* Interface(const char* name, uint32_t version) {
		return g_observed.host->getInterface(RSStr{ name, static_cast<uint32_t>(std::string_view(name).size()) }, version);
	}

	void* FakeImGuiContext() {
		static int context = 0;
		return &context;
	}

	class PluginHostIsolated : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};
}

// 1. Loading, in dllmain.cpp's order: in-tree mods, then plugins, then the first settings read.
TEST_F(PluginHostIsolated, Loading) {
	Registry().InstantiatePending();
	const bool accepted = PluginHost::RunPluginMain(&TestPluginMain, "TestPlugin", "RSMods test host");
	EXPECT_TRUE(accepted) << "RSModsPluginMain accepts the host";
	EXPECT_TRUE(g_observed.host
		&& std::string_view(g_observed.host->hostVersion.ptr, g_observed.host->hostVersion.len) == "RSMods test host")
		<< "the host version reaches the plugin";
	EXPECT_FALSE(StatusListed("EditorMod")) << "a setting with a core editor is refused";
	EXPECT_TRUE(SettingsSchema().Has("SetupProgramModSetup")) << "a setting with its own setup program is kept";
	EXPECT_TRUE(SettingsSchema().Has("PluginHostedEnabled") && SettingsSchema().Has("PluginHostedKey"))
		<< "its settings reach the schema";

	const Framework::SettingDef* enabled = SettingsSchema().Find("PluginHostedEnabled");
	EXPECT_TRUE(enabled && enabled->ini.section == "Plugin.PluginHostedMod") << "in the plugin's own INI section";
}

// 2. registerMod only works from RSModsPluginMain, and an unknown interface or major is NULL.
TEST_F(PluginHostIsolated, Interfaces) {
	ASSERT_NE(g_observed.host, nullptr) << "the plugin was loaded";
	const auto* mods = reinterpret_cast<const RSModsV1*>(Interface(RS_MODS_INTERFACE, RS_MODS_VERSION));
	RSModDesc late{};
	late.structSize = sizeof(late);
	late.id = RS_STR("LateMod");
	EXPECT_TRUE(mods && mods->registerMod(&late, nullptr) == nullptr) << "registerMod after RSModsPluginMain is refused";
	EXPECT_EQ(Interface(RS_HUD_INTERFACE, 2), nullptr) << "an unknown major is NULL";
	EXPECT_EQ(Interface("rsmods.draw", 1), nullptr) << "an unknown interface is NULL";
	EXPECT_EQ(Interface(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION), nullptr) << "rsmods.imgui is NULL until the DLL provides ImGui";

	PluginHost::ProvideImGui({ 19200, &FakeImGuiContext, nullptr });
	const auto* imgui = reinterpret_cast<const RSImGuiV1*>(Interface(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION));
	EXPECT_TRUE(imgui && imgui->imguiVersionNum == 19200 && imgui->context() == FakeImGuiContext())
		<< "rsmods.imgui once provided";

	EXPECT_FALSE(PluginHost::RunPluginMain(&RefusingPluginMain, "RefusingPlugin", "RSMods test host"))
		<< "a plugin that refuses is reported";
}

// 3. Startup: the settings load, then every mod initializes.
TEST_F(PluginHostIsolated, Startup) {
	SettingValues().LoadDefaults();
	Commands().SetKeyResolver([](std::string_view setting) {
		return VirtualKeyFromName(SettingValues().Value(setting));
	});

	FakeIni ini;
	ini.entries["Plugin.PluginHostedMod|Enabled"] = "on";
	SettingValues().Load(ini);
	Registry().DispatchInitialize();

	// The status snapshot is published for the render thread once mods have initialized.
	EXPECT_TRUE(StatusListed("PluginHostedMod")) << "the mod is registered";
	EXPECT_TRUE(StatusListed("SetupProgramMod")) << "the mod with a setup program is registered";
	EXPECT_EQ(Registry().StatusSnapshot().size(), 3u) << "a duplicate Id and a core editor are refused";
	EXPECT_EQ(g_observed.initialized, 1) << "onInitialize runs";
	EXPECT_EQ(g_observed.bindFromInitialize, RSOk) << "a key binds from onInitialize";
	EXPECT_EQ(g_observed.processorFromInitialize, RSOk) << "a processor is added from onInitialize";
}

// 4. Menu: enabled by its own setting, ticking, on the HUD, and its key fires.
TEST_F(PluginHostIsolated, Menu) {
	Pass(GamePhase::Menu);
	Press(VirtualKeyFromName("VK_F9"));
	Pass(GamePhase::Menu);

	const std::vector<HudElement> hud = Hud().SnapshotVisible();
	const HudElement* line = HudElementNamed(hud, "line");
	EXPECT_EQ(g_observed.enabled, 1) << "enabled by its INI setting";
	EXPECT_GT(g_observed.ticks, 0) << "it ticks";
	EXPECT_TRUE(line && line->snapshot.text == "plugin hosted" && line->anchor == HudAnchor::TopLeft)
		<< "its HUD line shows";
	EXPECT_EQ(HudElementNamed(hud, "bad"), nullptr) << "an unknown anchor is refused";
	EXPECT_EQ(g_observed.presses, 1) << "its key fires";
	EXPECT_EQ(g_observed.bindFromTick, RSErr) << "a key can't bind outside onInitialize";
}

// 5. Audio: once the tap prepares, the plugin's processor edits the input.
TEST_F(PluginHostIsolated, Audio) {
	const CaptureFormat format{ 48000, 1, 64 };
	AudioInput().PrepareTap(0, format);
	Pass(GamePhase::Menu);

	std::array<float, 64> samples{};
	samples.fill(1.0f);
	float* channels[] = { samples.data() };
	const bool changed = AudioInput().ProcessTap(0, channels, static_cast<std::uint32_t>(samples.size()));
	EXPECT_EQ(g_observed.prepared, 1) << "the processor is prepared";
	EXPECT_TRUE(changed && samples[0] == 0.5f) << "the processor runs on the input";
	AudioInput().ReleaseTap(0);
}

// 6. Song
TEST_F(PluginHostIsolated, Song) {
	Pass(GamePhase::Song);
	EXPECT_EQ(g_observed.songEntered, 1) << "song entered";
}

// 7. Faults: RSErr from a hook and a failed isEnabled each fault their mod, as a throw does in-tree.
TEST_F(PluginHostIsolated, Faults) {
	EXPECT_EQ(StatusOf("FailingEnabledMod"), ModStatusKind::Faulted) << "a failed isEnabled faults the mod";

	g_observed.failNextTick = true;
	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("PluginHostedMod"), ModStatusKind::Faulted) << "RSErr from a hook faults the mod";
	EXPECT_EQ(HudElementNamed(Hud().SnapshotVisible(), "line"), nullptr) << "its HUD line is gone";
}
