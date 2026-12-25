// Loads each committed conformance plugin through the real loader and checks, from the host's side, that it still
// works: ConformancePlugin is built against the frozen v1 headers, ConformanceFuture against invented newer ones,
// and ConformanceSdk with the C++ SDK. Each is in Tests\PluginConformance\Binaries as built by MSVC and by clang-cl.
// ConformanceGame uses the interfaces that reach into the game; its patch and hook go into a page that stands in for the
// game's code, through the production writers.
//
// Both builds of one plugin register the same mod id, and the loader pins what it loads into the framework's
// process-wide singletons, so every binary has a suite of its own ("Isolated") and runs in a fresh process.
#if defined(_WIN32)

#include "stdafx.h"
#include "PluginHookWriter.hpp"
#include "PluginLoader.hpp"
#include "PluginPatchWriter.hpp"
#include "Framework/Framework.hpp"
#include "Framework/DetectionReference.hpp"
#include "Framework/InputCapture.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/ObjectChanges.hpp"
#include "Framework/PlaybackChain.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Framework/Tests/UnitTests/TestPaths.h"
#include "Plugin/include/RSModsHud.h"
#include "Plugin/include/RSModsImGui.h"
#include "Plugin/include/RSModsMods.h"
#include "Plugin/include/RSModsSettings.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace fs = std::filesystem;
using namespace Framework;
using TestHelpers::MakeKeyEvent;

// ConformanceFuture's invented function comes after 36 others. The host's table must stay shorter than that.
static_assert(sizeof(RSModsV1) <= sizeof(RSInterfaceHeader) + 36 * sizeof(void*));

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
		const bool changed = AudioInput().ProcessTap(0, channels, 1, static_cast<std::uint32_t>(samples.size()));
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
		const std::vector<PluginHost::InterfaceVersion> needed{ { RS_MODS_INTERFACE, 1 }, { RS_SETTINGS_INTERFACE, 1 },
			{ RS_HUD_INTERFACE, 1 } };
		EXPECT_EQ(PluginHost::LastGranted(), needed) << "it requires only what it names, and its settings";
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

	// --- The game that ConformanceGame reaches into ---

	constexpr std::uint32_t kGameSize = 0x1000;
	constexpr std::uint32_t kPatchedJump = 0x100;
	constexpr std::uint32_t kHookedFunction = 0x200;
	constexpr std::uint32_t kPointer = 0x300;
	constexpr std::uint32_t kPointedAt = 0x310;
	constexpr std::array<unsigned char, 2> kJump{ 0x74, 0x10 };
	// Returns its one argument: push ebp; mov ebp,esp; mov eax,[ebp+8]; pop ebp; ret 4.
	constexpr std::array<unsigned char, 10> kReturnArgument{ 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08, 0x5D, 0xC2, 0x04, 0x00 };

	// Never freed, since the hook stays reachable.
	unsigned char* GameCode() {
		static unsigned char* const code = [] {
			auto* const page = static_cast<unsigned char*>(
				VirtualAlloc(nullptr, kGameSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
			std::memset(page, 0xCC, kGameSize);
			std::ranges::copy(kJump, page + kPatchedJump);
			std::ranges::copy(kReturnArgument, page + kHookedFunction);

			const auto pointer = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(page)) + kPointedAt;
			const std::int32_t value = 1234;
			std::memcpy(page + kPointer, &pointer, sizeof(pointer));
			std::memcpy(page + kPointedAt + 4, &value, sizeof(value));
			return page;
		}();
		return code;
	}

	bool ReadCode(std::uintptr_t address, void* destination, std::size_t size) {
		const auto start = reinterpret_cast<std::uintptr_t>(GameCode());
		if (address < start || address + size > start + kGameSize)
			return false;

		std::memcpy(destination, reinterpret_cast<const void*>(address), size);
		return true;
	}

	bool Available() {
		return true;
	}

	bool AcceptPause(bool) {
		return true;
	}

	std::optional<float> SongTime() {
		return 12.5f;
	}

	float g_soughtTo = 0.0f;

	bool SeekSong(float seconds) {
		g_soughtTo = seconds;
		return true;
	}

	void SaveSetting(const SettingDef& setting, std::string value) {
		Registry().EnqueueSettingsUpdate([key = setting.key, value = std::move(value)] {
			SettingValues().SetInt(key, std::stoi(value));
		});
	}

	int g_context = 0;
	int g_device = 0;

	void* ImGuiContextOfHost() {
		return &g_context;
	}

	void NoAllocators(void**, void**, void**) {}

	void* DeviceOfHost() {
		return &g_device;
	}

	// One object, whose size can change.
	class OneNumber final : public GameObjects {
	public:
		ObjectValue size{ 1.5f };

		bool List(std::vector<GameObject>& objects) override {
			GameObject object{ 7, 0, {} };
			std::string_view("Number1").copy(object.kind.data(), object.kind.size() - 1);
			objects.push_back(object);
			return true;
		}

		bool Exists(const GameObject&) override {
			return true;
		}

		int Parts(const GameObject&, ObjectSetting setting) override {
			return setting == ObjectSetting::Size ? 1 : 0;
		}

		std::optional<ObjectValue> Read(const GameObject&, ObjectSetting setting, int) override {
			return setting == ObjectSetting::Size ? std::optional(size) : std::nullopt;
		}

		bool Write(const GameObject&, ObjectSetting, int, const ObjectValue& value) override {
			size = value;
			return true;
		}
	};

	std::optional<RSHeardNote> HeardNote(std::uint32_t) {
		return RSHeardNote{ sizeof(RSHeardNote), 45, 3, 0.25f };
	}

	std::optional<bool> ChordPlayed(std::uint32_t, std::span<const std::int32_t> notes) {
		constexpr std::array<std::int32_t, 2> kE5{ 40, 47 };
		return std::ranges::equal(notes, kE5);
	}

	// Two of everything, and two levels.
	std::shared_ptr<const SongChart> TestChart() {
		constexpr auto kNoteSize = static_cast<std::uint32_t>(sizeof(RSChartNote));
		const RSChartNote easy{ .structSize = kNoteSize, .time = 1.0f, .string = 0, .fret = 3, .chord = -1, .phrase = 0 };
		const RSChartNote hard{ .structSize = kNoteSize, .time = 1.5f, .string = 2, .fret = 5, .chord = -1, .phrase = 0 };

		SongChart chart{ .length = 90.0f };
		chart.beats = { { sizeof(RSChartBeat), 1.0f, 1, 0 }, { sizeof(RSChartBeat), 1.5f, 1, 1 } };
		chart.sections = { { sizeof(RSChartSection), "intro", 1, 0.0f, 1.0f }, { sizeof(RSChartSection), "verse", 2, 1.0f, 9.0f } };
		chart.phrases = { { sizeof(RSChartPhrase), "riff", 0, 1.0f, 5.0f, 1 }, { sizeof(RSChartPhrase), "hook", 1, 5.0f, 9.0f, 0 } };
		chart.chords = { { sizeof(RSChartChord), "D", { -1, -1, 0, 2, 3, 2 } }, { sizeof(RSChartChord), "Em", { 0, 2, 2, 0, 0, 0 } } };
		chart.levels = { { easy }, { easy, hard } };
		chart.notes = { easy, hard };
		return std::make_shared<const SongChart>(std::move(chart));
	}

	// Has the setting ConformanceGame holds off.
	class HostShineMod final : public IMod {
	public:
		std::string_view Id() const override { return "HostShineMod"; }

		SettingDefs Settings() const override {
			return { SettingDef::Toggle("HostShine", "Shine").Default("on").Ini("Toggle Switches", "Shine") };
		}
	};

	void ProvideGame() {
		const auto base = reinterpret_cast<std::uintptr_t>(GameCode());
		constexpr auto kBuild = Framework::GameVersion::Build::LearnAndPlayDec2024;

		PluginHost::ProvideImGui({ 1, &ImGuiContextOfHost, &NoAllocators, &DeviceOfHost, 11, 12, 13 });
		PluginHost::ProvideSettings({ &SaveSetting });
		PluginHost::ProvideDetection({ &Available, &HeardNote, &ChordPlayed });
		PluginHost::ProvideGameBuild(kBuild);
		PluginHost::ProvidePatching({ { kBuild, base, kGameSize }, &ReadCode, &PluginPatchWriter::Open, &PluginHookWriter::Write });
		PluginHost::ProvidePlayback({ &Available, &AcceptPause, &Available, &SongTime, &SeekSong });
		PluginHost::ProvideNotes({ &Available });
		PluginHost::ProvideObjects({ &Available });
		PluginHost::ProvideScreen({ &Available });
		PluginHost::ProvideDevices({ &Available });
	}

	// The render thread's part of a frame.
	void DrawOverlays() {
		Input().BeginOverlays();
		for (const MenuEntry& entry : Menus().GetEntries()) {
			if (entry.overlay)
				entry.drawFn();
		}
		Input().EndOverlays();
	}

	void SongPass() {
		PluginHost::GameReading game;
		game.mode = RSModeLearnASong;
		PluginHost::SongReading song{ "TestSong", RSPathBass, { -2, 0, 0, 0, 0, 1 }, 220.0f };
		PluginHost::PublishGame(game, song);

		static const auto chart = TestChart();
		constexpr std::array<std::int32_t, 2> kLevels{ 0, 0 };
		PluginHost::PublishChart(0, chart, kLevels);
		Pass(GamePhase::Song);
	}

	void CheckGameCode() {
		EXPECT_EQ(GameCode()[kPatchedJump], 0xEB) << "its patch is in the game";
		const auto hooked = reinterpret_cast<int(__stdcall*)(int)>(GameCode() + kHookedFunction);
		EXPECT_EQ(hooked(41), 42) << "its hook answers for the game's function";
	}

	// The plugin draws a part of the game's draw, and gives the game other sound devices.
	void CheckDrawAndDevices() {
		static DrawCall drawn;
		DrawContext::SetOriginalDraw([](IDirect3DDevice9*, DrawPath, const DrawCall& call) -> long {
			drawn = call;
			return 0;
		});

		const Mesh mesh(32, 10, 20);
		const ThiccMesh thicc(32, 10, 20, 6, 0, 0, 0, 0, 0);
		DrawContext draw(reinterpret_cast<IDirect3DDevice9*>(0x1000), mesh, thicc, DrawPath::Indexed, true);
		draw.call.startIndex = 6;
		draw.call.primitiveCount = 10;
		draw.call.returnAddress = GameCode() + kHookedFunction;
		const auto active = Draw().ActiveSnapshot(DrawPath::Indexed);
		ASSERT_EQ(active->size(), 1u);
		EXPECT_EQ(Draw().Intercept(active->front(), draw).outcome, DrawOutcome::Hide);
		EXPECT_TRUE(drawn.startIndex == 6 && drawn.primitiveCount == 4) << "it draws a part itself";
		DrawContext::SetOriginalDraw(nullptr);

		char devices[2]{};
		EXPECT_EQ(PluginHost::DevicesInPlaceOf(&devices[0]), &devices[1]) << "the game gets its devices";
	}

	void CheckPlayback() {
		std::array<float, 4> music{ 1, 1, 1, 1 };
		std::array<float, 4> mix{ 1, 1, 1, 1 };
		const PlaybackBlock block{ 48000, 2, 2, 1, 0, 100, 0x3 };
		Playback().ProcessMusic(music.data(), SampleFormat::Float32, block);
		Playback().ProcessMix(mix.data(), SampleFormat::Float32, block);
		EXPECT_EQ(music[0], 0.5f) << "its processor edits the music";
		EXPECT_EQ(mix[0], 2.0f) << "its processor edits the mix";
	}

	void CheckFadeOut() {
		Playback().PublishActive([](const IMod*) { return false; });
		std::array<float, 4> music{ 1, 1, 1, 1 };
		Playback().ProcessMusic(music.data(), SampleFormat::Float32, { 48000, 2, 2, 1, 0, 100, 0x3 });
		EXPECT_EQ(music[0], 0.75f) << "its processor fades out";
	}

	void CheckSong() {
		// An arrangement built at concert pitch.
		Detection().OnBuilt(1, 0);
		Detection().Identify(1);

		OneNumber number;
		SongPass();
		EXPECT_EQ(HudLine("song", HudAnchor::TopRight), "mode=1 paused=0 key=TestSong path=3 tuning=-2,1 a=220.0 time=12.5")
			<< "it reads the screen and the song";
		EXPECT_EQ(HudLine("chart", HudAnchor::TopRight),
			"length=90.0 number=1 beat=1.5:1 section=verse:2 phrase=hook:0 note=1.5:2:5 chord=Em:0") << "it reads the chart";
		EXPECT_EQ(HudLine("player", HudAnchor::TopRight),
			"number=1 levels=2:0,0 shown=1:1.0 heard=45:3:0.25 chord=1:1,0") << "and what the player is shown and plays";
		EXPECT_EQ(HudLine("changes", HudAnchor::TopRight), "shift=1 authored=1:440.0 changed=1 listed=0:0:- fade=1 seek=1")
			<< "its changes to the song are taken";
		EXPECT_EQ(Detection().Shift(0), -100) << "detection moves by its cents";
		EXPECT_EQ(g_soughtTo, 3.0f) << "the song goes back to its place";

		Objects().Apply(number, std::chrono::steady_clock::now());
		EXPECT_EQ(number.size[0], 3.0f) << "the object doubles in size";
		SongPass();
		EXPECT_EQ(HudLine("changes", HudAnchor::TopRight), "shift=1 authored=1:440.0 changed=1 listed=1:1:Number1 fade=0 seek=1")
			<< "the objects are listed, and a second fade waits for the first";
	}

	void CheckGame(const fs::path& dll) {
		ProvideGame();
		Registry().Register(std::make_unique<HostShineMod>());
		ASSERT_TRUE(LoadAndStart(dll)) << "it loads and accepts the host";
		const auto isImGui = [](const PluginHost::InterfaceVersion& granted) { return granted.name == RS_IMGUI_INTERFACE; };
		EXPECT_TRUE(std::ranges::none_of(PluginHost::LastGranted(), isImGui)) << "ImGui is only queried, so not recorded";

		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("host", HudAnchor::TopRight), "saved=1 build=2 patched=1 hooked=1 hits=0 early=0.00 device=0")
			<< "its patch and hook go in on the build it knows";
		EXPECT_EQ(HudLine("reads", HudAnchor::TopRight), "followed=1 value=1234 refused=1 menus=0 held=1 on=0")
			<< "it reads the game's memory and holds a feature off";
		EXPECT_EQ(HudLine("others", HudAnchor::TopRight), "shared=1:42.5 refused=1 draws=0 replaces=1")
			<< "it publishes a value and reads it back";
		CheckGameCode();
		CheckPlayback();
		CheckDrawAndDevices();

		DrawOverlays();
		EXPECT_TRUE(Input().OverlayWantsInput()) << "its overlay claims the input";
		const RSNoteJudged hit{ sizeof(RSNoteJudged), 0, 1, 1, 12.5f, 12.25f, 0, 3, -1 };
		const RSNoteJudged miss{ sizeof(RSNoteJudged), 0, 0, 1, 13.0f, 0.0f, 0, 3, -1 };
		PluginHost::PublishNotes(std::array{ hit, miss });
		PluginHost::NoteMainMenu();
		Pass(GamePhase::Menu);
		EXPECT_EQ(HudLine("host", HudAnchor::TopRight), "saved=42 build=2 patched=1 hooked=1 hits=1 early=0.25 device=1")
			<< "it saves its setting, hears the notes and sees the device";
		EXPECT_EQ(HudLine("reads", HudAnchor::TopRight), "followed=1 value=1234 refused=1 menus=1 held=1 on=0")
			<< "it hears of the main menu once";

		CheckSong();
		EXPECT_EQ(StatusOf("ConformanceGameMod"), ModStatusKind::Active) << "nothing it did faulted it";
		CheckFadeOut();
	}

	class ConformanceHost : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};

	class PluginConformanceMsvcCurrentIsolated : public ConformanceHost {};
	class PluginConformanceMsvcFutureIsolated : public ConformanceHost {};
	class PluginConformanceMsvcGameIsolated : public ConformanceHost {};
	class PluginConformanceMsvcSdkIsolated : public ConformanceHost {};
	class PluginConformanceClangCurrentIsolated : public ConformanceHost {};
	class PluginConformanceClangFutureIsolated : public ConformanceHost {};
	class PluginConformanceClangGameIsolated : public ConformanceHost {};
	class PluginConformanceClangSdkIsolated : public ConformanceHost {};
}

TEST_F(PluginConformanceMsvcCurrentIsolated, FrozenV1Plugin) {
	CheckCurrent(Binary("msvc", "ConformancePlugin"));
}

TEST_F(PluginConformanceMsvcFutureIsolated, NewerHeadersPlugin) {
	CheckFuture(Binary("msvc", "ConformanceFuture"));
}

TEST_F(PluginConformanceMsvcGameIsolated, PluginThatReachesIntoTheGame) {
	CheckGame(Binary("msvc", "ConformanceGame"));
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

TEST_F(PluginConformanceClangGameIsolated, PluginThatReachesIntoTheGame) {
	CheckGame(Binary("clang", "ConformanceGame"));
}

TEST_F(PluginConformanceClangSdkIsolated, SdkPlugin) {
	CheckSdk(Binary("clang", "ConformanceSdk"));
}

#endif
