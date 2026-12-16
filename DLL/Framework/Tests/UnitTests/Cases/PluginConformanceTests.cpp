// Loads each committed conformance plugin through the real loader and checks, from the host's side, that it still
// works: ConformancePlugin is built against the frozen v1 headers, ConformanceFuture against invented newer ones,
// and ConformanceSdk with the C++ SDK. Each is in Tests\PluginConformance\Binaries as built by MSVC and by clang-cl.
//
// Both builds of one plugin register the same mod id, and the loader pins what it loads into the framework's
// process-wide singletons, so every binary has a suite of its own ("Isolated") and runs in a fresh process.
#if defined(_WIN32)

#include "PluginLoader.hpp"
#include "Framework/Framework.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Framework/Tests/UnitTests/TestPaths.h"
#include "Plugin/include/RSModsMods.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>

namespace fs = std::filesystem;
using namespace Framework;
using TestHelpers::MakeKeyEvent;

// ConformanceFuture expects rsmods.mods v1 to have no fifth function. If the host appends one, its expected HUD line
// below changes too.
static_assert(sizeof(RSModsV1) == sizeof(RSInterfaceHeader) + 4 * sizeof(void*));

namespace {
	fs::path Binary(std::string_view compiler, std::string_view plugin) {
		return TestPaths::DllDir() / "Framework" / "Tests" / "PluginConformance" / "Binaries" / compiler
			/ (std::string(plugin) + ".dll");
	}

	// One pass of the host's loop: commands, then the maintenance tick.
	void Pass(GamePhase phase) {
		Inbox().WaitUntil(std::chrono::steady_clock::now());
		Registry().DispatchCommands(phase, true);
		Registry().Tick(phase);
	}

	void Press(unsigned int virtualKey) {
		Inbox().PostKeyEvent(MakeKeyEvent(virtualKey, KeyEdge::Down));
	}

	bool StatusListed(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return true;
		}
		return false;
	}

	ModStatusKind StatusOf(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return status.kind;
		}
		return ModStatusKind::Registered;
	}

	std::string HudLine(std::string_view id, HudAnchor anchor) {
		for (const HudElement& element : Hud().SnapshotVisible()) {
			if (element.id == id && element.anchor == anchor)
				return element.snapshot.text;
		}
		return "(no line)";
	}

	// Loads the plugin as dllmain.cpp does, then starts the host up.
	testing::AssertionResult LoadAndStart(const fs::path& dll) {
		if (!fs::exists(dll))
			return testing::AssertionFailure() << dll.string() << " is missing";

		Registry().InstantiatePending();
		if (!PluginLoader::LoadPluginFile(dll, dll.stem().string(), "RSMods test host"))
			return testing::AssertionFailure() << dll.string() << " didn't load and accept the host";

		SettingValues().LoadDefaults();
		Commands().SetKeyResolver([](std::string_view setting) {
			return VirtualKeyFromName(SettingValues().Value(setting));
		});
		Registry().DispatchInitialize();
		return testing::AssertionSuccess();
	}

	void CheckCurrent(const fs::path& dll) {
		ASSERT_TRUE(LoadAndStart(dll)) << "it loads and accepts the host";
		EXPECT_TRUE(SettingsSchema().Has("ConformanceEnabled") && SettingsSchema().Has("ConformanceCount")
			&& SettingsSchema().Has("ConformanceLabel") && SettingsSchema().Has("ConformanceKey"))
			<< "its settings reach the schema";
		const SettingDef* count = SettingsSchema().Find("ConformanceCount");
		EXPECT_TRUE(count && count->ini.section == "Plugin.ConformanceMod") << "in the plugin's own INI section";
		EXPECT_TRUE(StatusListed("ConformanceMod")) << "its mod is registered";

		// Menu: the settings it reads, its key and its phase all show on its HUD line.
		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "frozen count=7 length=6 presses=0 phase=1 songs=0 imgui=0")
			<< "it reads its settings and shows them on the HUD";
		Press(VirtualKeyFromName("VK_F9"));
		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "frozen count=7 length=6 presses=1 phase=1 songs=0 imgui=0")
			<< "its key fires";

		// Audio: once the tap prepares, its processor edits the input.
		AudioInput().PrepareTap(0, CaptureFormat{ 48000, 1, 64 });
		Pass(GamePhase::Menu);
		std::array<float, 64> samples{};
		samples.fill(1.0f);
		float* channels[] = { samples.data() };
		const bool changed = AudioInput().ProcessTap(0, channels, static_cast<std::uint32_t>(samples.size()));
		EXPECT_TRUE(changed && samples[0] == 0.5f) << "its processor runs on the input";
		AudioInput().ReleaseTap(0);

		Pass(GamePhase::Song);
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "frozen count=7 length=6 presses=1 phase=2 songs=1 imgui=0")
			<< "it enters the song and ticks there";
		EXPECT_EQ(HudLine("order", HudAnchor::TopLeft), "order=IEmSs threads=one") << "its hooks run in order, on one thread";

		// Its song exit returns RSErr, which faults it and clears its HUD lines.
		Pass(GamePhase::Menu);
		EXPECT_EQ(StatusOf("ConformanceMod"), ModStatusKind::Faulted) << "RSErr from a hook faults the mod";
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "(no line)") << "its HUD lines are gone";
	}

	void CheckSdk(const fs::path& dll) {
		ASSERT_TRUE(LoadAndStart(dll)) << "it loads and accepts the host";
		const SettingDef* count = SettingsSchema().Find("ConformanceSdkCount");
		EXPECT_TRUE(SettingsSchema().Has("ConformanceSdkEnabled") && count
			&& count->ini.section == "Plugin.ConformanceSdkMod" && SettingsSchema().Has("ConformanceSdkKey"))
			<< "its settings reach the schema";
		EXPECT_TRUE(StatusListed("ConformanceSdkMod")) << "its mod is registered";

		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "sdk count=7 presses=0 phase=1 songs=0")
			<< "it reads its settings through the SDK";
		Press(VirtualKeyFromName("VK_F9"));
		Pass(GamePhase::Menu);
		Pass(GamePhase::Song);
		EXPECT_EQ(HudLine("state", HudAnchor::TopRight), "sdk count=7 presses=1 phase=2 songs=1")
			<< "its key fires and it ticks in the song";
	}

	void CheckFuture(const fs::path& dll) {
		ASSERT_TRUE(LoadAndStart(dll)) << "it loads and accepts the host";
		EXPECT_TRUE(StatusListed("ConformanceFutureMod")) << "a description larger than the host's is accepted";

		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("future", HudAnchor::TopLeft), "hud v2 missing, logWarning skipped")
			<< "no unknown major, no unknown field, and a larger HUD snapshot is accepted";
	}

	class ConformanceHost : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};

	class PluginConformanceMsvcCurrentIsolated : public ConformanceHost {};
	class PluginConformanceMsvcFutureIsolated : public ConformanceHost {};
	class PluginConformanceMsvcSdkIsolated : public ConformanceHost {};
	class PluginConformanceClangCurrentIsolated : public ConformanceHost {};
	class PluginConformanceClangFutureIsolated : public ConformanceHost {};
	class PluginConformanceClangSdkIsolated : public ConformanceHost {};
}

TEST_F(PluginConformanceMsvcCurrentIsolated, FrozenV1Plugin) {
	CheckCurrent(Binary("msvc", "ConformancePlugin"));
}

TEST_F(PluginConformanceMsvcFutureIsolated, NewerHeadersPlugin) {
	CheckFuture(Binary("msvc", "ConformanceFuture"));
}

TEST_F(PluginConformanceMsvcSdkIsolated, SdkPlugin) {
	CheckSdk(Binary("msvc", "ConformanceSdk"));
}

TEST_F(PluginConformanceClangCurrentIsolated, FrozenV1Plugin) {
	CheckCurrent(Binary("clang", "ConformancePlugin"));
}

TEST_F(PluginConformanceClangFutureIsolated, NewerHeadersPlugin) {
	CheckFuture(Binary("clang", "ConformanceFuture"));
}

TEST_F(PluginConformanceClangSdkIsolated, SdkPlugin) {
	CheckSdk(Binary("clang", "ConformanceSdk"));
}

#endif
