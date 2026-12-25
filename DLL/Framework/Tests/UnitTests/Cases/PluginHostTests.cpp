// A plugin built with the SDK, run through the host side of the ABI as the loader will run one: registered from its
// RSModsPluginMain, then driven by the registry like an in-tree mod. HeadlessHostTests does the same for an IMod.
//
// The host is the framework's process-wide singletons, so the suite runs in a process of its own ("Isolated"). Its
// steps share one host and run in order: run the whole suite, not one step.

#include "Framework/Framework.hpp"
#include "Framework/GameModes.hpp"
#include "Framework/InputCapture.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/PlaybackChain.hpp"
#include "Framework/ObjectChanges.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/ScreenFades.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestDrawTypes.h"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Plugin/include/RSModsSdk.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <functional>
#include <limits>
#include <list>
#include <utility>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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
		bool lineShown = false;
		bool badLineShown = true;
		bool bindFromInitialize = false;
		bool boundTwice = true;
		bool bindFromTick = true;
		bool processorFromInitialize = false;
		bool failNextTick = false;
		bool untappedRefused = false;
		bool tapRefusedInInitialize = false;
		bool tapWanted = true;
		bool failTapTick = false;
		std::optional<std::uint32_t> tapLatency;
		RSModsSdk::InputTap tap;
		RSModsSdk::InputTap untapped;
		bool unclaimedShiftAccepted = true;
		bool shiftAccepted = false;
		bool wantShift = true;
		bool failShiftTick = false;
		std::uint32_t shiftPlayer = 0;
		std::int32_t shiftCents = -200;
		bool hookAvailable = false;
		int installs = 0;
		std::optional<RSHeardNote> playerOnePlays;
		bool playbackHooked = false;
		bool playbackRefused = false;
		bool playbackAdded = false;
		bool wantPause = false;
		bool pauseAccepted = false;
		bool restartAccepted = false;
		bool failPlaybackTick = false;
		bool songPaused = false;
		std::optional<bool> pausedAtSongExit;
		int restarts = 0;
		std::optional<float> songTime = 30.0f;
		std::optional<float> songTimeSeen;
		std::optional<float> wantSeek;
		bool seekAccepted = false;
		std::optional<float> soughtTo;
		std::string folder;
		const RSHost* host = nullptr;
		std::string levelAsText;
	} g_observed;

	// Halves every sample, with no delay.
	class Halver final : public RSModsSdk::InputProcessor {
	public:
		void Prepare(std::uint32_t, const RSCaptureFormat&) override { ++g_observed.prepared; }

		bool Process(std::uint32_t, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
			bool active) noexcept override {
			if (!active)
				return false;

			for (std::uint32_t channel = 0; channel < channelCount; ++channel) {
				for (std::uint32_t frame = 0; frame < frames; ++frame)
					channels[channel][frame] *= 0.5f;
			}
			return true;
		}
	} g_halver;

	void CountPress(Context&) {
		++g_observed.presses;
	}

	class PluginHostedMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "PluginHostedMod"; }
		std::vector<std::string_view> Needs() const override { return { RS_HUD_INTERFACE }; }

		SettingDefs Settings() const override {
			return {
				Toggle("PluginHostedEnabled", "Plugin hosted").Ini("Plugin.PluginHostedMod", "Enabled"),
				KeyBind("PluginHostedKey", "Plugin hosted key", "VK_F9").Ini("Plugin.PluginHostedMod", "Key"),
				Numeric("PluginHostedLevel", "Plugin hosted level").Ini("Plugin.PluginHostedMod", "Level").Range(-10, 100),
			};
		}

		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn("PluginHostedEnabled"); }

		void OnInitialize(Context& ctx) override {
			++g_observed.initialized;
			g_observed.folder = ctx.Folder().generic_string();
			g_observed.levelAsText = ctx.Value("PluginHostedLevel");
			g_observed.bindFromInitialize = ctx.BindKey("PluginHostedKey", &CountPress);
			g_observed.boundTwice = ctx.BindKey("PluginHostedKey", &CountPress);
			g_observed.processorFromInitialize = ctx.AddProcessor(g_halver);
		}

		void OnEnabled(Context&) override { ++g_observed.enabled; }
		void OnDisabled(Context&) override { ++g_observed.disabled; }
		void OnSongEnter(Context&) override { ++g_observed.songEntered; }

		void OnTick(Context& ctx) override {
			if (g_observed.failNextTick)
				throw std::runtime_error("tick failed");

			++g_observed.ticks;
			g_observed.lineShown = ctx.SetHud("line", { .anchor = RSHudTopLeft, .text = "plugin hosted" });
			g_observed.badLineShown = ctx.SetHud("bad", { .anchor = static_cast<RSHudAnchor>(99), .text = "plugin hosted" });
			g_observed.bindFromTick = ctx.BindKey("PluginHostedKey", &CountPress);

			g_observed.untapped = ctx.Tap();
			g_observed.untappedRefused = !ctx.Tap().Prepare(1, { 0, 48000, 1, 64 });
			g_observed.unclaimedShiftAccepted = ctx.ShiftDetection(0, 100);
		}
	};

	// Moves note detection when asked, as Drop Pedal's Speaker Mode does.
	class ShiftMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ShiftMod"; }
		std::vector<std::string_view> ClaimsExclusive() const override { return { "tuning-controller" }; }

		void OnTick(Context& ctx) override {
			if (g_observed.failShiftTick)
				throw std::runtime_error("shift tick failed");
			if (!g_observed.wantShift)
				return;

			g_observed.wantShift = false;
			g_observed.shiftAccepted = ctx.ShiftDetection(g_observed.shiftPlayer, g_observed.shiftCents);
		}
	};

	// Halves the music and leaves the mix alone.
	class MusicHalver final : public RSModsSdk::PlaybackProcessor {
	public:
		bool ProcessMusic(const RSPlaybackBlock& block, float* const* channels) noexcept override {
			last = block;
			for (std::uint32_t frame = 0; frame < block.frames; ++frame) {
				channels[0][frame] *= 0.5f;
				channels[1][frame] *= 0.5f;
			}
			return true;
		}

		RSPlaybackBlock last{};
	} g_musicHalver;

	// Processes the music and pauses the song, as a volume normalizer does.
	class PlaybackMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "PlaybackMod"; }

		void OnInitialize(Context& ctx) override {
			g_observed.playbackHooked = false;
			g_observed.playbackRefused = !ctx.AddProcessor(g_musicHalver);
			g_observed.playbackHooked = true;
			g_observed.playbackAdded = ctx.AddProcessor(g_musicHalver);
		}

		void OnTick(Context& ctx) override {
			if (g_observed.failPlaybackTick)
				throw std::runtime_error("playback tick failed");

			g_observed.songTimeSeen = ctx.SongTime();
			if (g_observed.wantSeek)
				g_observed.seekAccepted = ctx.SeekSong(*g_observed.wantSeek);
			g_observed.wantSeek.reset();
			if (!g_observed.wantPause)
				return;

			g_observed.pauseAccepted = ctx.PauseSong(true);
			g_observed.restartAccepted = ctx.RestartSong();
		}

		void OnSongExit(Context&) override { g_observed.pausedAtSongExit = g_observed.songPaused; }
	};

	// Edits the first sample and then throws, once it is told to.
	class ThrowingAudio final : public RSModsSdk::InputProcessor, public RSModsSdk::PlaybackProcessor {
	public:
		bool Process(std::uint32_t, float* const* channels, std::uint32_t, std::uint32_t, bool) override {
			return Edit(channels);
		}

		bool ProcessMusic(const RSPlaybackBlock&, float* const* channels) override { return Edit(channels); }

		bool fail = false;
		int failures = 0;

	private:
		bool Edit(float* const* channels) {
			if (!fail)
				return false;

			++failures;
			channels[0][0] = 0.25f;
			throw std::runtime_error("thrown on an audio thread");
		}
	};

	ThrowingAudio g_throwingGuitar;
	ThrowingAudio g_throwingMusic;

	class ThrowingGuitarMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ThrowingGuitarMod"; }

		void OnInitialize(Context& ctx) override {
			(void)ctx.AddProcessor(static_cast<RSModsSdk::InputProcessor&>(g_throwingGuitar));
		}
	};

	class ThrowingMusicMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ThrowingMusicMod"; }

		void OnInitialize(Context& ctx) override {
			(void)ctx.AddProcessor(static_cast<RSModsSdk::PlaybackProcessor&>(g_throwingMusic));
		}
	};

	bool FakePlaybackInstall() {
		return g_observed.playbackHooked;
	}

	bool FakePauseSong(bool paused) {
		g_observed.songPaused = paused;
		return true;
	}

	bool FakeRestartSong() {
		++g_observed.restarts;
		return true;
	}

	std::optional<float> FakeSongTime() {
		return g_observed.songTime;
	}

	bool FakeSeekSong(float seconds) {
		g_observed.soughtTo = seconds;
		return true;
	}

	bool FakeInstall() {
		++g_observed.installs;
		return g_observed.hookAvailable;
	}

	std::optional<RSHeardNote> FakeHeard(std::uint32_t player) {
		return player == 0 ? g_observed.playerOnePlays : std::nullopt;
	}

	// Player 1 has just played an E5.
	std::optional<bool> FakeChordPlayed(std::uint32_t player, std::span<const std::int32_t> notes) {
		constexpr std::array<std::int32_t, 2> kE5{ 40, 47 };
		return player == 0 ? std::optional(std::ranges::equal(notes, kE5)) : std::nullopt;
	}

	// The game rsmods.patch and rsmods.hooks write to and rsmods.memory reads: every byte is an int3 until a patch lands.
	constexpr std::uint32_t kImageBase = 0x00400000;
	constexpr std::uint8_t kFiller = 0xCC;
	std::array<std::uint8_t, 0x100> g_image;

	bool ReadImage(std::uintptr_t address, void* destination, std::size_t size) {
		const bool inside = address >= kImageBase && size <= g_image.size() && address - kImageBase <= g_image.size() - size;
		if (!inside)
			return false;

		std::memcpy(destination, g_image.data() + (address - kImageBase), size);
		return true;
	}

	class ImageTransaction final : public PatchTransaction {
	public:
		explicit ImageTransaction(std::vector<InstructionPatch::CapturedSite> sites) : sites_(std::move(sites)) {}

		PatchState Commit() override {
			for (const auto& site : sites_)
				std::memcpy(g_image.data() + (site.address - kImageBase), site.replacement.data(), site.replacement.size());
			return PatchState::Replaced;
		}

		PatchState Restore() override {
			if (stuck)
				return PatchState::Unresolved;

			for (const auto& site : sites_)
				std::memcpy(g_image.data() + (site.address - kImageBase), site.original.data(), site.original.size());
			return PatchState::Original;
		}

		static inline bool stuck = false;

	private:
		std::vector<InstructionPatch::CapturedSite> sites_;
	};

	std::unique_ptr<PatchTransaction> OpenImage(std::string, std::vector<InstructionPatch::CapturedSite> sites) {
		return std::make_unique<ImageTransaction>(std::move(sites));
	}

	std::vector<HookPoint*> g_points;

	// Marks each site with the first byte of a jump.
	HookWrite HookImage(const std::string&, std::span<const NewHook> hooks) {
		for (const NewHook& hook : hooks) {
			g_image[hook.site.address - kImageBase] = 0xE9;
			g_points.push_back(hook.point);
		}
		return HookWrite::Placed;
	}

	void ProvideImage(GameVersion::Build build) {
		const auto size = static_cast<std::uint32_t>(g_image.size());
		PluginHost::ProvidePatching({ { build, kImageBase, size }, &ReadImage, &OpenImage, &HookImage });
	}

	// One byte at `offset` in the image, which should hold `expected`.
	RSModsSdk::PatchGroup BytePatch(std::string_view name, std::uint32_t offset, std::string_view expected = "CC") {
		return { .name = name, .september2022 = { { .address = kImageBase + offset, .expected = expected, .replacement = { 0x90 } } } };
	}

	struct Patching {
		bool enabled = false;
		bool failOnEnabled = false;
		bool failTick = false;
		bool fromInitialize = true;
		bool fromEnabled = false;
		bool fromDisabled = true;
		std::uint8_t entryAtDisabled = 0;
		std::optional<RSModsSdk::PatchGroup> wanted;
		std::string unwanted;
		bool accepted = false;
	} g_patching;

	// Patches the game's code when it is enabled, and whatever a step asks for from its tick.
	class PatchMod final : public RSModsSdk::Mod {
	public:
		static constexpr std::uint32_t kEntry = 0x10;

		std::string_view Id() const override { return "PatchMod"; }
		bool IsEnabled(const Context&) const override { return g_patching.enabled; }

		void OnInitialize(Context& ctx) override {
			g_patching.fromInitialize = ctx.ApplyPatch(BytePatch("initialize", 0x80));
		}

		void OnEnabled(Context& ctx) override {
			g_patching.fromEnabled = ctx.ApplyPatch(BytePatch("entry", kEntry));
			if (g_patching.failOnEnabled)
				throw std::runtime_error("enabling failed");
		}

		void OnTick(Context& ctx) override {
			if (g_patching.failTick)
				throw std::runtime_error("patch tick failed");

			if (g_patching.wanted)
				g_patching.accepted = ctx.ApplyPatch(*g_patching.wanted);
			if (!g_patching.unwanted.empty())
				g_patching.accepted = ctx.RevertPatch(g_patching.unwanted);
			g_patching.wanted.reset();
			g_patching.unwanted.clear();
		}

		void OnDisabled(Context& ctx) override {
			g_patching.entryAtDisabled = g_image[kEntry];
			g_patching.fromDisabled = ctx.ApplyPatch(BytePatch("disabled", 0x80));
		}
	};

	struct Hooking {
		bool enabled = false;
		bool failOnEnabled = false;
		bool fromInitialize = true;
		bool fromEnabled = false;
		bool fromDisabled = true;
		bool heldAtDisabled = true;
		int reached = 0;
		RSHookNext answer = RSHookSkip;
		bool removeOnTick = false;
		bool removed = false;
	} g_hooking;

	// Hooks one place in the game when it is enabled.
	class HookMod final : public RSModsSdk::Mod {
	public:
		static constexpr std::uint32_t kEntry = 0xA0;

		std::string_view Id() const override { return "HookMod"; }
		bool IsEnabled(const Context&) const override { return g_hooking.enabled; }

		void OnInitialize(Context& ctx) override { g_hooking.fromInitialize = PlaceEntry(ctx); }

		void OnEnabled(Context& ctx) override {
			g_hooking.fromEnabled = PlaceEntry(ctx);
			if (g_hooking.failOnEnabled)
				throw std::runtime_error("enabling failed");
		}

		void OnTick(Context& ctx) override {
			if (g_hooking.removeOnTick)
				g_hooking.removed = ctx.RemoveHooks("entry");
			g_hooking.removeOnTick = false;
		}

		void OnDisabled(Context& ctx) override {
			g_hooking.heldAtDisabled = g_points.at(0)->binding.load() != nullptr;
			g_hooking.fromDisabled = PlaceEntry(ctx);
		}

	private:
		bool PlaceEntry(const Context& ctx) {
			return ctx.PlaceHooks({ .name = "entry", .september2022 = {
				{ .address = kImageBase + kEntry, .expected = "CC CC CC CC CC", .run = RSModsSdk::Hook<&HookMod::Reached>(this) },
			} });
		}

		RSHookNext Reached(RSHookRegisters&) {
			++g_hooking.reached;
			return g_hooking.answer;
		}
	};

	// Feeds input 0 as a capture hook would, preparing from its tick.
	class TapMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "TapMod"; }
		std::vector<std::string_view> ClaimsExclusive() const override { return { "audio-input-tap" }; }

		void OnInitialize(Context& ctx) override {
			g_observed.tap = ctx.Tap();
			g_observed.tapRefusedInInitialize = !g_observed.tap.Prepare(0, { 0, 48000, 1, 64 });
		}

		void OnTick(Context&) override {
			if (g_observed.failTapTick)
				throw std::runtime_error("tap tick failed");
			if (!g_observed.tapWanted)
				return;

			g_observed.tapWanted = false;
			g_observed.tapLatency = g_observed.tap.Prepare(0, { 0, 48000, 1, 64 });
		}
	};

	// Processors as a C plugin writes them: functions and globals, so neither passes a `self`.
	std::array<int, 2> g_guitarRuns{};
	std::array<int, 2> g_musicRuns{};
	// What the first guitar processor does with a packet besides.
	std::function<void()> g_onGuitarPacket;
	// Whether the host said its mod was Active.
	bool g_guitarActive = false;

	RSResult RSCALL PrepareNothing(void*, uint32_t, const RSCaptureFormat*) {
		return RSOk;
	}

	uint32_t RSCALL NoLatency(void*, uint32_t) {
		return 0;
	}

	template <std::size_t Which>
	int32_t RSCALL CountGuitar(void*, uint32_t, float* const*, uint32_t, uint32_t, int32_t active) {
		++g_guitarRuns[Which];
		g_guitarActive = active != 0;
		if constexpr (Which == 0) {
			if (g_onGuitarPacket)
				g_onGuitarPacket();
		}
		return RSAudioUnchanged;
	}

	template <std::size_t Which>
	int32_t RSCALL CountMusic(void*, const RSPlaybackBlock*, float* const*) {
		++g_musicRuns[Which];
		return RSAudioUnchanged;
	}

	template <std::size_t Which>
	constexpr RSInputProcessor kGuitarCounter{ sizeof(RSInputProcessor), &PrepareNothing, &CountGuitar<Which>, &NoLatency };
	template <std::size_t Which>
	constexpr RSPlaybackProcessor kMusicCounter{ sizeof(RSPlaybackProcessor), &CountMusic<Which>, nullptr };

	// Does what a test tells it to in its hooks. Off until one switches it on.
	struct Script {
		using Step = std::function<void(Context&)>;

		bool enabled = false;
		// Besides adding its processors. Only a retry gets here with a script.
		Step onInitialize;
		Step onEnabled;
		Step onDisabled;
		Step onTick;
	} g_script;

	class ScriptedMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ScriptedMod"; }
		std::vector<std::string_view> ClaimsExclusive() const override { return { "tuning-controller", "audio-input-tap" }; }
		bool IsEnabled(const Context&) const override { return g_script.enabled; }

		void OnInitialize(Context& ctx) override {
			const RSModsSdk::Interfaces& host = ctx.Host();
			host.audio->addProcessor(ctx.Raw(), &kGuitarCounter<0>, nullptr, 0);
			host.audio->addProcessor(ctx.Raw(), &kGuitarCounter<1>, nullptr, 1);
			host.playback->addProcessor(ctx.Raw(), &kMusicCounter<0>, nullptr);
			host.playback->addProcessor(ctx.Raw(), &kMusicCounter<1>, nullptr);
			Run(g_script.onInitialize, ctx);
		}

		void OnEnabled(Context& ctx) override { Run(g_script.onEnabled, ctx); }
		void OnDisabled(Context& ctx) override { Run(g_script.onDisabled, ctx); }
		void OnTick(Context& ctx) override { Run(g_script.onTick, ctx); }

	private:
		static void Run(const Script::Step& step, Context& ctx) {
			if (step)
				step(ctx);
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

	// Its author forgot .Ini() on two settings, which leaves them in RSMods' own sections.
	class StrayMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "StrayMod"; }

		SettingDefs Settings() const override {
			return {
				Toggle("StrayOwn", "Own").Ini("Plugin.StrayMod", "Own"),
				Toggle("StrayToggle", "Toggle"),
				KeyBind("StrayKey", "Key", "VK_F7"),
			};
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

	// As from an SDK whose framework has a heading this host doesn't.
	void RegisterModWithNewHeading(const RSHost* host) {
		const auto* mods = reinterpret_cast<const RSModsV1*>(host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION));
		RSModDesc desc{};
		desc.structSize = sizeof(desc);
		desc.id = RS_STR("NewHeadingMod");
		desc.settingsJson = RS_STR(R"([{ "key": "NewHeadingEnabled", "ini": { "section": "Plugin.NewHeadingMod", "name": "Enabled" },
			"type": "Bool", "default": "off", "label": "New heading", "heading": "Stage Lights" }])");
		mods->registerMod(&desc, nullptr);
	}

	int g_shortDescCalls = 0;

	RSResult RSCALL CountShortDescCall(void*, RSCtx) {
		++g_shortDescCalls;
		return RSOk;
	}

	// As from a plugin built before onMainMenu: the host mustn't look past the size it gives.
	void RegisterModsWithShortDescs(const RSHost* host) {
		const auto* mods = reinterpret_cast<const RSModsV1*>(host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION));
		RSModDesc desc{};
		desc.structSize = offsetof(RSModDesc, onMainMenu);
		desc.id = RS_STR("FirstHeadersMod");
		desc.onMainMenu = &CountShortDescCall;
		mods->registerMod(&desc, nullptr);

		desc.structSize = offsetof(RSModDesc, onSongExit);
		desc.id = RS_STR("TruncatedMod");
		mods->registerMod(&desc, nullptr);
	}

	// Says it has a claim and doesn't list any.
	void RegisterModWithoutItsClaims(const RSHost* host) {
		const auto* mods = reinterpret_cast<const RSModsV1*>(host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION));
		RSModDesc desc{};
		desc.structSize = sizeof(desc);
		desc.id = RS_STR("MissingClaimsMod");
		desc.claimCount = 1;
		mods->registerMod(&desc, nullptr);
	}

	// The first can't be in the manifest, which is JSON.
	void RegisterModsWithRefusedIds(const RSHost* host) {
		const auto* mods = reinterpret_cast<const RSModsV1*>(host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION));
		RSModDesc desc{};
		desc.structSize = sizeof(desc);
		desc.id = RS_STR("Unreadable\xFFMod");
		desc.settingsJson = RS_STR(R"([{ "key": "UnreadableEnabled", "ini": { "section": "Plugin.Unreadable", "name": "Enabled" },
			"type": "Bool", "default": "off", "label": "Unreadable" }])");
		EXPECT_EQ(mods->registerMod(&desc, nullptr), nullptr);

		desc.id = RS_STR("Spaced Mod");
		desc.settingsJson = {};
		TestHelpers::CerrCapture log;
		EXPECT_EQ(mods->registerMod(&desc, nullptr), nullptr);
		EXPECT_NE(log.Take().find("the mod id 'Spaced Mod' isn't up to 64 letters, digits, _ and -"), std::string::npos);
	}

	class FailingEnabledMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "FailingEnabledMod"; }
		bool IsEnabled(const Context&) const override { throw std::runtime_error("no idea"); }
	};

	// Saves its own settings, one of each kind.
	struct Saving {
		RSModsSdk::SettingSaver saver;
		int settingsChanged = 0;
		std::string tuning;
		int level = 0;
		// What the DLL's side was asked to write, as section|name=value.
		std::vector<std::string> written;
	} g_saving;

	class SavingMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "SavingMod"; }

		SettingDefs Settings() const override {
			return {
				Toggle("SavingShow", "Show").Default("on").Ini("Plugin.SavingMod", "Show"),
				Numeric("SavingLevel", "Level").Range(-5, 10).Default("3").Ini("Plugin.SavingMod", "Level"),
				SettingDef::Enum("SavingTuning", "Tuning").Ini("Plugin.SavingMod", "Tuning").Choices({ "E", "Eb" }, "E"),
				KeyBind("SavingKey", "Key", "VK_F8").Ini("Plugin.SavingMod", "Key"),
				String("SavingName", "Name").Ini("Plugin.SavingMod", "Name"),
			};
		}

		void OnInitialize(Context& ctx) override { g_saving.saver = ctx.Saver(); }

		void OnSettingsChanged(Context& ctx) override {
			++g_saving.settingsChanged;
			g_saving.tuning = ctx.Value("SavingTuning");
			g_saving.level = ctx.Int("SavingLevel");
		}
	};

	// The DLL's side: the value applies on MainThread, and the file is written.
	void SaveAsTheDllDoes(const SettingDef& setting, std::string value) {
		g_saving.written.push_back(setting.ini.section + "|" + setting.ini.name + "=" + value);
		Registry().EnqueueSettingsUpdate([key = setting.key, type = setting.type, value = std::move(value)] {
			if (type == SettingType::Int)
				SettingValues().SetInt(key, std::stoi(value));
			else
				SettingValues().SetValue(key, value);
		});
	}

	struct Notes {
		bool scoringHooked = false;
		bool refusedUnhooked = false;
		bool added = false;
		bool fromTick = true;
		bool enabled = true;
		bool failNext = false;
		// What the mod saw, in order: a chord's or note's number, "tick" and "exit".
		std::vector<std::string> seen;
		RSNoteJudged last{};
	} g_notes;

	// Follows the notes the game judges.
	class NotesMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "NotesMod"; }
		bool IsEnabled(const Context&) const override { return g_notes.enabled; }

		void OnInitialize(Context& ctx) override {
			g_notes.scoringHooked = false;
			g_notes.refusedUnhooked = !Listen(ctx);
			g_notes.scoringHooked = true;
			g_notes.added = Listen(ctx);
		}

		void OnTick(Context& ctx) override {
			g_notes.seen.push_back("tick");
			g_notes.fromTick = Listen(ctx);
		}

		void OnSongExit(Context&) override { g_notes.seen.push_back("exit"); }

	private:
		bool Listen(const Context& ctx) {
			return ctx.OnNoteJudged([](Context&, const RSNoteJudged& note) {
				g_notes.seen.push_back(std::to_string(note.chord));
				g_notes.last = note;
				if (g_notes.failNext)
					throw std::runtime_error("note listener failed");
			});
		}
	};

	struct ObjectCalls {
		bool enabled = false;
		bool available = false;
		// Run once, from the next tick.
		std::function<void(Context&)> onTick;
		std::function<RSDrawOutcome(const RSModsSdk::GameDraw&)> onDraw;
		bool intercepts = false;
		bool interceptsUnknownPath = false;
		int settingsChanges = 0;
		int mainMenus = 0;
		int ticks = 0;
		int ticksBeforeMainMenu = 0;
		bool failOnEnabled = false;
		bool heldBeforeFailing = false;
	} g_objects;

	// Changes the game's objects.
	class ObjectsMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ObjectsMod"; }
		bool IsEnabled(const Context&) const override { return g_objects.enabled; }
		void OnSettingsChanged(Context&) override { ++g_objects.settingsChanges; }

		void OnInitialize(Context& ctx) override {
			const auto decide = [](const RSModsSdk::GameDraw& draw) { return g_objects.onDraw ? g_objects.onDraw(draw) : RSDrawPass; };
			g_objects.intercepts = ctx.InterceptDraws(RSDrawIndexed | RSDrawPrimitive | RSDrawPrimitiveUP, 100, decide);
			g_objects.interceptsUnknownPath = ctx.InterceptDraws(0, 100, decide) || ctx.InterceptDraws(16, 100, decide);
		}

		void OnMainMenu(Context&) override {
			++g_objects.mainMenus;
			g_objects.ticksBeforeMainMenu = g_objects.ticks;
		}

		void OnEnabled(Context& ctx) override {
			if (g_objects.failOnEnabled) {
				g_objects.heldBeforeFailing = ctx.HoldFeature("HostLyrics", true);
				throw std::runtime_error("enabling failed");
			}
		}

		void OnTick(Context& ctx) override {
			++g_objects.ticks;
			if (const auto step = std::exchange(g_objects.onTick, nullptr))
				step(ctx);
		}
	};

	bool FakeObjectsAvailable() {
		return g_objects.available;
	}

	// One object, whose size and place can change.
	class OneObject final : public GameObjects {
	public:
		ObjectValue size{ 2 };
		ObjectValue position{ 1, 2, 3 };

		bool List(std::vector<GameObject>& objects) override {
			GameObject object{ 7, 0, {} };
			std::string_view("Number1").copy(object.kind.data(), object.kind.size() - 1);
			objects.push_back(object);
			return true;
		}

		bool Exists(const GameObject&) override { return true; }
		int Parts(const GameObject&, ObjectSetting) override {
			return 1;
		}

		std::optional<ObjectValue> Read(const GameObject&, ObjectSetting setting, int) override {
			ObjectValue* const value = ValueOf(setting);
			return value ? std::optional(*value) : std::nullopt;
		}

		bool Write(const GameObject&, ObjectSetting setting, int, const ObjectValue& value) override {
			*ValueOf(setting) = value;
			return true;
		}

		void Frame() {
			now_ += std::chrono::seconds(1);
			Objects().Apply(*this, now_);
		}

	private:
		ObjectValue* ValueOf(ObjectSetting setting) {
			switch (setting) {
			case ObjectSetting::Size: return &size;
			case ObjectSetting::Position: return &position;
			default: return nullptr;
			}
		}

		ObjectChanges::Clock::time_point now_{ std::chrono::hours(1) };
	};

	class RecordingScreen final : public GameScreen {
	public:
		std::vector<ScreenFade> started;
		void Start(const ScreenFade& fade) override { started.push_back(fade); }
	};

	bool FakeNotesInstall() {
		return g_notes.scoringHooked;
	}

	RSNoteJudged JudgedChord(int number) {
		RSNoteJudged note{};
		note.structSize = sizeof(note);
		note.player = 1;
		note.hit = 1;
		note.counted = 1;
		note.noteTime = 12.5f;
		note.hitTime = 12.25f;
		note.string = -1;
		note.fret = -1;
		note.chord = number;
		return note;
	}

	// One tick of the host's loop in which the game had judged `notes`.
	void PassWithNotes(GamePhase phase, const std::vector<RSNoteJudged>& notes) {
		g_notes.seen.clear();
		PluginHost::PublishNotes(notes);
		Registry().Tick(phase);
	}

	int32_t RSCALL TestPluginMain(const RSHost* host) {
		static PluginHostedMod hosted;
		static DuplicateMod duplicate;
		static EditorMod editor;
		static SetupProgramMod setupProgram;
		static FailingEnabledMod failingEnabled;
		static TapMod tap;
		static ShiftMod shift;
		static PatchMod patch;
		static PlaybackMod playback;
		static ThrowingGuitarMod throwingGuitar;
		static ThrowingMusicMod throwingMusic;
		static HookMod hook;
		static SavingMod saving;
		static NotesMod notes;
		static ObjectsMod objects;
		static ScriptedMod scripted;

		g_observed.host = host;
		const std::vector<RSModsSdk::Mod*> mods = { &hosted, &duplicate, &editor, &setupProgram, &failingEnabled, &tap,
			&shift, &patch, &playback, &throwingGuitar, &throwingMusic, &hook, &saving, &notes, &objects, &scripted };
		const bool started = RSModsSdk::Start(host, mods);
		RegisterModWithNewHeading(host);
		RegisterModsWithShortDescs(host);
		RegisterModWithoutItsClaims(host);
		RegisterModsWithRefusedIds(host);
		return started ? 1 : 0;
	}

	int32_t RSCALL RefusingPluginMain(const RSHost*) {
		return 0;
	}

	// Asks for rsmods.mods itself and for rsmods.hud from a thread of its own, which isn't recorded.
	int32_t RSCALL ThreadedPluginMain(const RSHost* host) {
		host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION);
		std::thread other([host] {
			host->getInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION);
		});
		other.join();
		return 1;
	}

	// Needs rsmods.mods, and only queries rsmods.hud, as a plugin falling back from a newer major would.
	int32_t RSCALL QueryingPluginMain(const RSHost* host) {
		host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION);
		return host->queryInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION) != nullptr ? 1 : 0;
	}

	// Asks for more of rsmods.hud than the host has, and for less and then all of rsmods.mods.
	int32_t RSCALL SizedPluginMain(const RSHost* host) {
		const bool larger = host->getInterfaceSized(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION, sizeof(RSHudV1) + 4) != nullptr;
		host->getInterfaceSized(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION, RS_SIZE_THROUGH(RSModsV1, folder));
		host->getInterfaceSized(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION, RS_SIZE_THROUGH(RSModsV1, log));
		return larger ? 0 : 1;
	}

	bool Granted(std::string_view name, std::uint32_t version, std::uint32_t minSize = 0) {
		const std::vector<PluginHost::InterfaceVersion>& granted = PluginHost::LastGranted();
		return std::ranges::find(granted, PluginHost::InterfaceVersion{ std::string(name), version, minSize }) != granted.end();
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

	void* FakeDevice() {
		static int device = 0;
		return &device;
	}

	// Calls a function of the host from a thread that isn't MainThread, with a null context it would crash on if it went
	// ahead. Returns whether it answered RSErr, 0 or null.
	template <typename Result, typename... Args>
	bool RefusesOtherThreads(Result (RSCALL* function)(Args...)) {
		bool refused = false;
		std::thread other([&] {
			if constexpr (std::is_void_v<Result>) {
				function(Args{}...);
				refused = true;
			}
			else {
				const Result answer = function(Args{}...);
				refused = answer == (std::is_same_v<Result, RSResult> ? Result(RSErr) : Result());
			}
		});
		other.join();
		return refused;
	}

	template <typename Table>
	const Table* TableOf(const char* name) {
		return reinterpret_cast<const Table*>(Interface(name, 1));
	}

	std::string NoModule(const void*) {
		return {};
	}

	std::string TestModule(const void*) {
		return "Test.dll";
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
	const bool accepted = PluginHost::RunPluginMain(&TestPluginMain, "TestPlugin", "RSMods test host", "/game/Plugins/TestPlugin");
	EXPECT_TRUE(accepted) << "RSModsPluginMain accepts the host";
	constexpr std::array<std::string_view, 19> kOffered{
		RS_MODS_INTERFACE, RS_SETTINGS_INTERFACE, RS_COMMANDS_INTERFACE, RS_HUD_INTERFACE, RS_AUDIO_INTERFACE,
		RS_GAME_INTERFACE, RS_DETECTION_INTERFACE, RS_PATCH_INTERFACE, RS_PLAYBACK_INTERFACE, RS_HOOKS_INTERFACE,
		RS_NOTES_INTERFACE, RS_OBJECTS_INTERFACE, RS_SCREEN_INTERFACE, RS_MEMORY_INTERFACE, RS_FEATURES_INTERFACE,
		RS_CHART_INTERFACE, RS_SHARED_INTERFACE, RS_DRAW_INTERFACE, RS_DEVICES_INTERFACE };
	EXPECT_TRUE(std::ranges::all_of(kOffered, [](std::string_view name) { return PluginHost::Offers(name, 1); }));
	EXPECT_TRUE(Granted(RS_MODS_INTERFACE, 1) && Granted(RS_HUD_INTERFACE, 1) && Granted(RS_SETTINGS_INTERFACE, 1)
		&& PluginHost::LastGranted().size() == 3) << "only what its mods need is recorded, which their settings are part of";
	EXPECT_FALSE(Granted(RS_IMGUI_INTERFACE, 1)) << "an interface that was NULL isn't";
	EXPECT_TRUE(g_observed.host
		&& std::string_view(g_observed.host->hostVersion.ptr, g_observed.host->hostVersion.len) == "RSMods test host")
		<< "the host version reaches the plugin";
	EXPECT_FALSE(StatusListed("EditorMod")) << "a setting with a core editor is refused";
	EXPECT_TRUE(SettingsSchema().Has("SetupProgramModSetup")) << "a setting with its own setup program is kept";
	EXPECT_TRUE(SettingsSchema().Has("PluginHostedEnabled") && SettingsSchema().Has("PluginHostedKey"))
		<< "its settings reach the schema";

	EXPECT_FALSE(SettingsSchema().Has("UnreadableEnabled")) << "a mod whose id isn't plain is refused";
	EXPECT_NO_THROW(SettingsSchema().DumpManifestJson());

	const Framework::SettingDef* newHeading = SettingsSchema().Find("NewHeadingEnabled");
	EXPECT_TRUE(newHeading && !newHeading->heading) << "a setting under a heading this host doesn't know is kept, without one";

	const Framework::SettingDef* enabled = SettingsSchema().Find("PluginHostedEnabled");
	EXPECT_TRUE(enabled && enabled->ini.section == "Plugin.PluginHostedMod") << "in the plugin's own INI section";
}

TEST(PluginHost, PlainIds) {
	const std::string longest(64, 'a');
	for (const std::string_view id : { "DropPedal", "lua-song_seek2", "7", longest.c_str() })
		EXPECT_TRUE(PluginHost::IsPlainId(id)) << id;
	for (const std::string& id : { std::string(), longest + "a", std::string("a b"), std::string("a.b"), std::string("a]"),
		std::string("a\nb"), std::string("\xC3\xA9"), std::string("a\0b", 3) })
		EXPECT_FALSE(PluginHost::IsPlainId(id)) << id;
}

// Such a mod could change RSMods' settings or another mod's. The log says how to move each one.
TEST_F(PluginHostIsolated, SettingsOutsideTheModsSection) {
	static StrayMod stray;
	const RSPluginMainFn main = [](const RSHost* host) -> int32_t { return RSModsSdk::Start(host, { &stray }) ? 1 : 0; };
	{
		TestHelpers::CerrCapture log;
		PluginHost::RunPluginMain(main, "StrayPlugin", "RSMods test host");
		const std::string lines = log.Take();
		EXPECT_NE(lines.find("StrayToggle is in [Toggle Switches]"), std::string::npos) << lines;
		EXPECT_NE(lines.find(".Ini(\"Plugin.StrayMod\", \"StrayToggle\")"), std::string::npos) << lines;
		EXPECT_NE(lines.find(".Ini(\"Plugin.StrayMod\", \"StrayKey\")"), std::string::npos) << "each is named at once";
		EXPECT_EQ(lines.find("StrayOwn"), std::string::npos);
	}
	EXPECT_FALSE(SettingsSchema().Has("StrayOwn") || SettingsSchema().Has("StrayToggle")) << "the mod is left out";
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
	EXPECT_EQ(Interface("rsmods.nothing", 1), nullptr) << "an unknown interface is NULL";
	EXPECT_EQ(Interface(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION), nullptr) << "rsmods.imgui is NULL until the DLL provides ImGui";

	PluginHost::ProvideImGui({ 19200, &FakeImGuiContext, nullptr, &FakeDevice, 5000, 20, 2 });
	const auto* imgui = reinterpret_cast<const RSImGuiV1*>(Interface(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION));
	EXPECT_TRUE(imgui && imgui->imguiVersionNum == 19200 && imgui->context() == FakeImGuiContext())
		<< "rsmods.imgui once provided";
	EXPECT_TRUE(imgui && imgui->device() == FakeDevice());
	EXPECT_TRUE(imgui && imgui->contextSize == 5000 && imgui->drawVertSize == 20 && imgui->drawIdxSize == 2)
		<< "with the sizes a plugin compares with its own";

	EXPECT_FALSE(PluginHost::RunPluginMain(&RefusingPluginMain, "RefusingPlugin", "RSMods test host"))
		<< "a plugin that refuses is reported";
	EXPECT_TRUE(PluginHost::LastGranted().empty()) << "each plugin starts a new record";

	PluginHost::RunPluginMain(&ThreadedPluginMain, "ThreadedPlugin", "RSMods test host");
	EXPECT_TRUE(Granted(RS_MODS_INTERFACE, 1) && PluginHost::LastGranted().size() == 1)
		<< "a call from another thread isn't recorded";
	EXPECT_TRUE(Interface(RS_HUD_INTERFACE, RS_HUD_VERSION) && PluginHost::LastGranted().size() == 1)
		<< "a call after RSModsPluginMain isn't recorded";

	const bool queried = PluginHost::RunPluginMain(&QueryingPluginMain, "QueryingPlugin", "RSMods test host");
	EXPECT_TRUE(queried && Granted(RS_MODS_INTERFACE, 1) && PluginHost::LastGranted().size() == 1)
		<< "a queried interface is returned but not recorded";

	EXPECT_TRUE(PluginHost::RunPluginMain(&SizedPluginMain, "SizedPlugin", "RSMods test host"))
		<< "an interface larger than the host's is NULL";
	EXPECT_TRUE(Granted(RS_MODS_INTERFACE, 1, RS_SIZE_THROUGH(RSModsV1, folder)) && PluginHost::LastGranted().size() == 1)
		<< "the largest size asked for is recorded, once";
	EXPECT_TRUE(PluginHost::Offers(RS_HUD_INTERFACE, 1, sizeof(RSHudV1)));
	EXPECT_FALSE(PluginHost::Offers(RS_HUD_INTERFACE, 1, sizeof(RSHudV1) + 4));

	EXPECT_TRUE(PluginHost::Offers(RS_MODS_INTERFACE, 1) && PluginHost::Offers(RS_AUDIO_INTERFACE, 1))
		<< "Offers knows its interfaces";
	EXPECT_TRUE(!PluginHost::Offers(RS_HUD_INTERFACE, 2) && !PluginHost::Offers("rsmods.nothing", 1))
		<< "Offers refuses an unknown major or name";
	EXPECT_TRUE(PluginHost::Offers(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION)) << "Offers counts rsmods.imgui once provided";
}

// 3. Startup: the DLL provides its side, the settings load, then every mod initializes.
TEST_F(PluginHostIsolated, Startup) {
	PluginHost::ProvideDetection({ &FakeInstall, &FakeHeard, &FakeChordPlayed });
	g_image.fill(kFiller);
	ProvideImage(GameVersion::Build::September2022);
	PluginHost::ProvidePlayback({ &FakePlaybackInstall, &FakePauseSong, &FakeRestartSong, &FakeSongTime, &FakeSeekSong });
	PluginHost::ProvideNotes({ &FakeNotesInstall });
	PluginHost::ProvideObjects({ &FakeObjectsAvailable });
	PluginHost::ProvideScreen({ &FakeObjectsAvailable });
	SettingValues().LoadDefaults();
	Commands().SetKeyResolver([](std::string_view setting) {
		return VirtualKeyFromName(SettingValues().Value(setting));
	});

	FakeIni ini;
	ini.entries["Plugin.PluginHostedMod|Enabled"] = "on";
	ini.entries["Plugin.PluginHostedMod|Level"] = "12";
	SettingValues().Load(ini);
	Registry().DispatchInitialize();

	// The status snapshot is published for the render thread once mods have initialized.
	EXPECT_TRUE(StatusListed("PluginHostedMod")) << "the mod is registered";
	EXPECT_TRUE(StatusListed("SetupProgramMod")) << "the mod with a setup program is registered";
	EXPECT_EQ(Registry().StatusSnapshot().size(), 16u)
		<< "a duplicate Id, a core editor, a truncated description and missing claims are refused";
	EXPECT_EQ(g_observed.initialized, 1) << "onInitialize runs";
	EXPECT_TRUE(g_observed.bindFromInitialize) << "a key binds from onInitialize";
	EXPECT_FALSE(g_observed.boundTwice) << "a second binding of the same key and edge is refused, and says so";
	EXPECT_TRUE(g_observed.processorFromInitialize) << "a processor is added from onInitialize";
	EXPECT_EQ(g_observed.levelAsText, "12") << "a number reads as text too";
	EXPECT_EQ(g_observed.folder, "/game/Plugins/TestPlugin") << "a mod knows its plugin's folder";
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
	EXPECT_TRUE(g_observed.lineShown && !g_observed.badLineShown) << "and the plugin hears of it";
	EXPECT_EQ(g_observed.presses, 1) << "its key fires";
	EXPECT_FALSE(g_observed.bindFromTick) << "a key can't bind outside onInitialize";
}

// 5. Audio: TapMod feeds input 0 through the chain, where PluginHostedMod's processor edits it.
TEST_F(PluginHostIsolated, Audio) {
	const RSModsSdk::InputTap& tap = g_observed.tap;
	std::array<float, 64> samples{};
	samples.fill(1.0f);
	float* channels[] = { samples.data() };
	const auto frames = static_cast<std::uint32_t>(samples.size());
	EXPECT_TRUE(g_observed.tapRefusedInInitialize) << "a tap can't prepare from onInitialize";
	EXPECT_TRUE(g_observed.untappedRefused && !AudioInput().TapLive(1)) << "a mod without the audio-input-tap claim can't tap";
	EXPECT_TRUE(g_observed.tapLatency == 0u && AudioInput().TapLive(0)) << "the tap prepares from its tick";
	EXPECT_EQ(g_observed.prepared, 1) << "the processor is prepared";
	EXPECT_TRUE(!g_observed.untapped.Process(0, channels, 1, frames) && samples[0] == 1.0f)
		<< "another mod's handle doesn't feed the input";
	EXPECT_TRUE(!tap.Process(0, channels, 2, frames) && samples[0] == 1.0f) << "another channel count leaves the buffer alone";
	EXPECT_TRUE(tap.Process(0, channels, 1, frames) && samples[0] == 0.5f) << "the processor runs on the tapped input";

	g_observed.untapped.Release(0);
	EXPECT_TRUE(AudioInput().TapLive(0)) << "another mod can't release it";
	tap.Release(0);
	EXPECT_TRUE(!AudioInput().TapLive(0) && !tap.Process(0, channels, 1, frames)) << "released, the input is off";

	g_observed.tapWanted = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.tapLatency == 0u && AudioInput().TapLive(0)) << "it prepares again";
	g_observed.failTapTick = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(StatusOf("TapMod") == ModStatusKind::Faulted && !AudioInput().TapLive(0))
		<< "a tap that stops being Active is released";
}

// 6. Detection: ShiftMod claims tuning-controller, and the builder is hooked on the first shift other than 0.
TEST_F(PluginHostIsolated, Detection) {
	const auto* detection = reinterpret_cast<const RSDetectionV1*>(Interface(RS_DETECTION_INTERFACE, RS_DETECTION_VERSION));
	ASSERT_NE(detection, nullptr) << "rsmods.detection is offered";
	EXPECT_FALSE(g_observed.unclaimedShiftAccepted) << "a mod without the tuning-controller claim can't shift";
	EXPECT_TRUE(!g_observed.shiftAccepted && Detection().Shift(0) == 0) << "no shift while the builder can't be hooked";

	g_observed.hookAvailable = true;
	g_observed.wantShift = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_observed.shiftAccepted && Detection().Shift(0) == -200) << "a shift once the builder is hooked";

	g_observed.shiftPlayer = 1;
	g_observed.shiftCents = 100;
	g_observed.wantShift = true;
	Pass(GamePhase::Menu);
	const int installsAfterHook = g_observed.installs;
	EXPECT_TRUE(g_observed.shiftAccepted && Detection().Shift(1) == 100 && Detection().Shift(0) == -200)
		<< "player 2 shifts on its own";

	g_observed.shiftPlayer = 2;
	g_observed.wantShift = true;
	Pass(GamePhase::Menu);
	EXPECT_FALSE(g_observed.shiftAccepted) << "an unknown player is refused";

	g_observed.shiftPlayer = 0;
	for (const std::int32_t cents : { RS_DETECTION_MAX_SHIFT + 1, -RS_DETECTION_MAX_SHIFT - 1, INT32_MIN }) {
		g_observed.shiftCents = cents;
		g_observed.wantShift = true;
		Pass(GamePhase::Menu);
		EXPECT_TRUE(!g_observed.shiftAccepted && Detection().Shift(0) == -200) << cents << " cents is too far";
	}
	EXPECT_EQ(g_observed.installs, installsAfterHook) << "the hook isn't installed again";

	float authored = 0.0f;
	EXPECT_EQ(detection->authoredHz(nullptr, 0, &authored), RSErr) << "no authored reference before one is read";
	Detection().AdoptStamp(0, 432.0f);
	EXPECT_TRUE(detection->authoredHz(nullptr, 0, &authored) == RSOk && authored == 432.0f)
		<< "the authored reference once read";

	g_observed.failShiftTick = true;
	Pass(GamePhase::Menu);
	const bool shiftsCleared = Detection().Shift(0) == 0 && Detection().Shift(1) == 0;
	EXPECT_TRUE(StatusOf("ShiftMod") == ModStatusKind::Faulted && shiftsCleared)
		<< "a shift goes back to 0 when its mod stops being Active";
}

TEST_F(PluginHostIsolated, HeardNote) {
	const auto* detection = reinterpret_cast<const RSDetectionV1*>(Interface(RS_DETECTION_INTERFACE, RS_DETECTION_VERSION));
	ASSERT_NE(detection, nullptr);

	RSHeardNote heard{};
	heard.structSize = sizeof(heard);
	EXPECT_EQ(detection->heard(nullptr, 0, &heard), RSErr) << "the game isn't listening yet";

	g_observed.playerOnePlays = RSHeardNote{ sizeof(RSHeardNote), 45, 3, 0.1f };
	EXPECT_EQ(detection->heard(nullptr, 0, &heard), RSOk);
	EXPECT_TRUE(heard.note == 45 && heard.pick == 3 && heard.pickedAgo == 0.1f);
	EXPECT_EQ(detection->heard(nullptr, 1, &heard), RSErr) << "nobody plays as player 2";
	EXPECT_EQ(detection->heard(nullptr, RS_DETECTION_PLAYERS, &heard), RSErr) << "an unknown player";
	EXPECT_EQ(detection->heard(nullptr, 0, nullptr), RSErr);

	RSHeardNote older{};
	older.structSize = offsetof(RSHeardNote, pickedAgo);
	older.pickedAgo = 9.0f;
	EXPECT_EQ(detection->heard(nullptr, 0, &older), RSOk);
	EXPECT_TRUE(older.pick == 3 && older.pickedAgo == 9.0f) << "a shorter struct is filled only as far as it goes";
}

TEST_F(PluginHostIsolated, ChordPlayed) {
	const auto* detection = TableOf<RSDetectionV1>(RS_DETECTION_INTERFACE);
	const auto ask = [&](std::uint32_t player, const std::vector<std::int32_t>& notes) -> std::optional<bool> {
		std::int32_t played = 9;
		const auto count = static_cast<std::uint32_t>(notes.size());
		if (detection->chordPlayed(nullptr, player, notes.data(), count, &played) != RSOk)
			return std::nullopt;

		return played == 1;
	};

	EXPECT_EQ(ask(0, { 40, 47 }), true);
	EXPECT_EQ(ask(0, { 40, 48 }), false);
	EXPECT_FALSE(ask(1, { 40, 47 })) << "nobody plays as player 2";
	EXPECT_FALSE(ask(RS_DETECTION_PLAYERS, { 40, 47 }));
	EXPECT_FALSE(ask(0, { 40 })) << "a single note is no chord";
	EXPECT_FALSE(ask(0, { 40, 41, 42, 43, 44, 45, 46 }));
	EXPECT_FALSE(ask(0, { 40, 40 }));
	EXPECT_FALSE(ask(0, { 40, 128 }));

	const std::array<std::int32_t, 2> notes{ 40, 47 };
	EXPECT_EQ(detection->chordPlayed(nullptr, 0, notes.data(), 2, nullptr), RSErr);
	std::int32_t played = 0;
	EXPECT_EQ(detection->chordPlayed(nullptr, 0, nullptr, 2, &played), RSErr);
}

TEST(PluginSdkChords, NotesFollowTheTuning) {
	const RSChartChord dMajor{ .structSize = sizeof(RSChartChord), .frets = { -1, -1, 0, 2, 3, 2 } };
	RSModsSdk::SongInfo song;
	EXPECT_EQ(RSModsSdk::ChordNotes(dMajor, song), (std::vector<std::int32_t>{ 50, 57, 62, 66 }));

	song.tuning = { -2, 0, 0, 0, 0, 0 };
	const RSChartChord power{ .structSize = sizeof(RSChartChord), .frets = { 0, 0, 0, -1, -1, -1 } };
	EXPECT_EQ(RSModsSdk::ChordNotes(power, song), (std::vector<std::int32_t>{ 38, 45, 50 }));
	song.path = RSPathBass;
	EXPECT_EQ(RSModsSdk::ChordNotes(power, song), (std::vector<std::int32_t>{ 26, 33, 38 }));

	const RSChartChord unison{ .structSize = sizeof(RSChartChord), .frets = { -1, 5, 0, -1, -1, -1 } };
	song = {};
	EXPECT_EQ(RSModsSdk::ChordNotes(unison, song), (std::vector<std::int32_t>{ 50 })) << "the same note on two strings is one";
}

TEST_F(PluginHostIsolated, OtherThreadsAreRefused) {
	const auto* mods = TableOf<RSModsV1>(RS_MODS_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(mods->registerMod) && RefusesOtherThreads(mods->phase)
		&& RefusesOtherThreads(mods->requestFastTick));
	const auto* settings = TableOf<RSSettingsV1>(RS_SETTINGS_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(settings->isOn) && RefusesOtherThreads(settings->getInt)
		&& RefusesOtherThreads(settings->getString));
	const auto* commands = TableOf<RSCommandsV1>(RS_COMMANDS_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(commands->bindSetting) && RefusesOtherThreads(commands->bindKey));
	EXPECT_TRUE(RefusesOtherThreads(TableOf<RSHudV1>(RS_HUD_INTERFACE)->set));
	const auto* audio = TableOf<RSAudioV1>(RS_AUDIO_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(audio->addProcessor) && RefusesOtherThreads(audio->prepareTap));
	const auto* imgui = TableOf<RSImGuiV1>(RS_IMGUI_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(imgui->registerMenu) && RefusesOtherThreads(imgui->registerOverlay)
		&& RefusesOtherThreads(imgui->registerFonts));
	const auto* game = TableOf<RSGameV1>(RS_GAME_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(game->state) && RefusesOtherThreads(game->song));
	const auto* detection = TableOf<RSDetectionV1>(RS_DETECTION_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(detection->setShift) && RefusesOtherThreads(detection->authoredHz)
		&& RefusesOtherThreads(detection->heard) && RefusesOtherThreads(detection->chordPlayed));
	const auto* patch = TableOf<RSPatchV1>(RS_PATCH_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(patch->apply) && RefusesOtherThreads(patch->revert));
	const auto* hooks = TableOf<RSHooksV1>(RS_HOOKS_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(hooks->place) && RefusesOtherThreads(hooks->remove));
	const auto* playback = TableOf<RSPlaybackV1>(RS_PLAYBACK_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(playback->addProcessor) && RefusesOtherThreads(playback->pauseSong)
		&& RefusesOtherThreads(playback->restartSong) && RefusesOtherThreads(playback->songTime)
		&& RefusesOtherThreads(playback->seekSong));
	EXPECT_TRUE(RefusesOtherThreads(TableOf<RSNotesV1>(RS_NOTES_INTERFACE)->addListener));
	const auto* objects = TableOf<RSObjectsV1>(RS_OBJECTS_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(objects->change) && RefusesOtherThreads(objects->restore)
		&& RefusesOtherThreads(objects->list));
	EXPECT_TRUE(RefusesOtherThreads(TableOf<RSScreenV1>(RS_SCREEN_INTERFACE)->fade));
	const auto* chart = TableOf<RSChartV1>(RS_CHART_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(chart->info) && RefusesOtherThreads(chart->beats) && RefusesOtherThreads(chart->sections)
		&& RefusesOtherThreads(chart->phrases) && RefusesOtherThreads(chart->notes) && RefusesOtherThreads(chart->chords)
		&& RefusesOtherThreads(chart->levels) && RefusesOtherThreads(chart->shownNotes));
	const auto* features = TableOf<RSFeaturesV1>(RS_FEATURES_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(features->hold) && RefusesOtherThreads(features->release));
	const auto* shared = TableOf<RSSharedV1>(RS_SHARED_INTERFACE);
	EXPECT_TRUE(RefusesOtherThreads(shared->publish) && RefusesOtherThreads(shared->read));
	EXPECT_TRUE(RefusesOtherThreads(TableOf<RSDrawV1>(RS_DRAW_INTERFACE)->intercept));
	EXPECT_TRUE(RefusesOtherThreads(TableOf<RSDevicesV1>(RS_DEVICES_INTERFACE)->replace));

	// Some of them answer RSErr to a null context anyway, so each has to be named in the log too.
	TestHelpers::CerrCapture log;
	PluginHost::LogRefusedCalls(&TestModule);
	const std::string lines = log.Take();
	for (const char* function : { "mods.registerMod", "mods.phase", "mods.requestFastTick", "settings.isOn", "settings.getInt",
			"settings.getString", "commands.bindSetting", "commands.bindKey", "hud.set", "audio.addProcessor", "audio.prepareTap",
			"imgui.registerMenu", "imgui.registerOverlay", "imgui.registerFonts", "game.state", "game.song", "detection.setShift",
			"detection.authoredHz", "detection.heard", "detection.chordPlayed", "patch.apply", "patch.revert", "hooks.place", "hooks.remove",
			"playback.addProcessor", "playback.pauseSong", "playback.restartSong", "playback.songTime", "playback.seekSong",
			"notes.addListener", "objects.change", "objects.restore", "objects.list", "screen.fade", "chart.info", "chart.beats",
			"chart.sections", "chart.phrases", "chart.notes", "chart.chords", "chart.levels", "chart.shownNotes", "features.hold", "features.release",
			"shared.publish", "shared.read", "draw.intercept", "devices.replace" })
		EXPECT_NE(lines.find("Test.dll called " + std::string(function) + " "), std::string::npos) << function;
}

TEST_F(PluginHostIsolated, ARefusedCallChangesNothingAndIsLoggedOnce) {
	const auto* detection = TableOf<RSDetectionV1>(RS_DETECTION_INTERFACE);
	g_observed.playerOnePlays = RSHeardNote{ sizeof(RSHeardNote), 45, 3, 0.1f };
	RSHeardNote heard{};
	heard.structSize = sizeof(heard);
	RSResult result = RSOk;
	const auto ask = [&] {
		for (int time = 0; time < 3; ++time)
			result = detection->heard(nullptr, 0, &heard);
	};
	std::thread(ask).join();
	EXPECT_TRUE(result == RSErr && heard.pick == 0);

	TestHelpers::CerrCapture log;
	PluginHost::LogRefusedCalls(&NoModule);
	const std::string line = log.Take();
	EXPECT_NE(line.find("A plugin called detection.heard "), std::string::npos) << "a caller in no module: " << line;
	EXPECT_EQ(line.find("called"), line.rfind("called")) << "one line for the three";

	std::thread(ask).join();
	PluginHost::LogRefusedCalls(&NoModule);
	EXPECT_EQ(log.Take(), "") << "and none for the same place later";

	ask();
	EXPECT_TRUE(result == RSOk && heard.pick == 3) << "the same call from MainThread";
}

TEST_F(PluginHostIsolated, WhatRunsOnAnyThreadStillDoes) {
	const auto* game = TableOf<RSGameV1>(RS_GAME_INTERFACE);
	const auto* mods = TableOf<RSModsV1>(RS_MODS_INTERFACE);
	const RSGameBuild here = game->build();
	RSGameBuild there = RSBuildUnknown;
	TestHelpers::CerrCapture log;
	std::thread([&] {
		there = game->build();
		mods->log(nullptr, RS_STR("from a thread of the plugin's own"));
	}).join();
	EXPECT_EQ(there, here);
	EXPECT_NE(log.Take().find("from a thread of the plugin's own"), std::string::npos);
	PluginHost::LogRefusedCalls(&NoModule);
	EXPECT_EQ(log.Take(), "");
}

// 7. Song
TEST_F(PluginHostIsolated, Song) {
	Pass(GamePhase::Song);
	EXPECT_EQ(g_observed.songEntered, 1) << "song entered";
}

// 8. Faults: RSErr from a hook and a failed isEnabled each fault their mod, as a throw does in-tree.
TEST_F(PluginHostIsolated, Faults) {
	EXPECT_EQ(StatusOf("FailingEnabledMod"), ModStatusKind::Faulted) << "a failed isEnabled faults the mod";

	g_observed.failNextTick = true;
	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("PluginHostedMod"), ModStatusKind::Faulted) << "RSErr from a hook faults the mod";
	EXPECT_EQ(HudElementNamed(Hud().SnapshotVisible(), "line"), nullptr) << "its HUD line is gone";
}

// 9. rsmods.game reports what the DLL published, and fills only what the plugin's struct has room for.
TEST_F(PluginHostIsolated, Game) {
	const auto* game = reinterpret_cast<const RSGameV1*>(Interface(RS_GAME_INTERFACE, RS_GAME_VERSION));
	ASSERT_NE(game, nullptr) << "rsmods.game is offered";
	EXPECT_TRUE(PluginHost::GameWanted()) << "asking for it makes the DLL read the game";

	RSGameState state{};
	state.structSize = sizeof(state);
	RSSongInfo song{};
	song.structSize = sizeof(song);
	EXPECT_EQ(game->state(nullptr, &state), RSErr) << "no state while the game loads";
	EXPECT_EQ(game->song(nullptr, &song), RSErr) << "no song outside one";

	PluginHost::PublishGame(PluginHost::GameReading{ RSModeLearnASong, true, false, "MySong" },
		PluginHost::SongReading{ "MySong", RSPathBass, { -2, 0, 0, 0, 0, 0 }, 220.0f });
	const bool stateRead = game->state(nullptr, &state) == RSOk;
	const std::string_view songKey(state.songKey.ptr, state.songKey.len);
	EXPECT_TRUE(stateRead && state.mode == RSModeLearnASong && state.paused == 1 && state.multiplayer == 0 && songKey == "MySong")
		<< "the state is what was published";
	const bool songRead = game->song(nullptr, &song) == RSOk;
	const bool songMatches = songRead && std::string_view(song.songKey.ptr, song.songKey.len) == "MySong"
		&& song.path == RSPathBass && song.tuning[0] == -2 && song.referenceHz == 220.0f;
	EXPECT_TRUE(songMatches) << "the song is what was published";

	RSGameState older{};
	older.structSize = offsetof(RSGameState, paused);
	older.paused = 7;
	const bool olderRead = game->state(nullptr, &older) == RSOk;
	EXPECT_TRUE(olderRead && older.mode == RSModeLearnASong && older.paused == 7
		&& older.structSize == offsetof(RSGameState, paused)) << "an older struct gets only what fits";

	struct NewerState {
		RSGameState known;
		std::int32_t added;
	};
	NewerState newer{ {}, 99 };
	newer.known.structSize = sizeof(newer);
	const bool newerRead = game->state(nullptr, &newer.known) == RSOk;
	EXPECT_TRUE(newerRead && newer.known.paused == 1 && newer.known.structSize == sizeof(newer));
	EXPECT_EQ(newer.added, 0) << "a field this host doesn't know reads as zero";

	RSGameState unset{};
	unset.structSize = 0xCCCCCCCC;
	EXPECT_EQ(game->state(nullptr, &unset), RSErr) << "a size the plugin never set";

	PluginHost::PublishGame(PluginHost::GameReading{}, std::nullopt);
	EXPECT_EQ(game->song(nullptr, &song), RSErr) << "the song goes with it";
}

// 10. The game build is what the DLL identified, and unknown until it says, as when a plugin's settings are dumped.
TEST_F(PluginHostIsolated, GameBuild) {
	const auto* game = reinterpret_cast<const RSGameV1*>(Interface(RS_GAME_INTERFACE, RS_GAME_VERSION));
	ASSERT_NE(game, nullptr) << "rsmods.game is offered";
	EXPECT_EQ(game->build(), RSBuildUnknown) << "nothing is known before the DLL says";

	PluginHost::ProvideGameBuild(GameVersion::Build::September2022);
	EXPECT_EQ(game->build(), RSBuildSeptember2022);
	PluginHost::ProvideGameBuild(GameVersion::Build::LearnAndPlayDec2024);
	EXPECT_EQ(game->build(), RSBuildLearnAndPlayDec2024);
	PluginHost::ProvideGameBuild(GameVersion::Build::Unknown);
	EXPECT_EQ(game->build(), RSBuildUnknown) << "an executable RSMods doesn't know";
}

// 11. Playback: PlaybackMod edits the music, and pauses and restarts the song during one.
TEST_F(PluginHostIsolated, PlaybackChain) {
	EXPECT_TRUE(g_observed.playbackRefused) << "no processor without the game's playback hooked";
	ASSERT_TRUE(g_observed.playbackAdded) << "one is added once it is";

	std::array<std::int16_t, 4> samples = { 1000, 1000, -1000, -1000 };
	PlaybackBlock block;
	block.sampleRate = 48000;
	block.channelCount = 2;
	block.frames = 2;
	block.stream = 9;
	block.position = 5;
	block.length = 96000;
	block.channelMask = 3;
	Playback().ProcessMusic(samples.data(), SampleFormat::Int16, block);
	const RSPlaybackBlock& seen = g_musicHalver.last;
	EXPECT_EQ(samples, (std::array<std::int16_t, 4>{ 500, 500, -500, -500 })) << "the processor edits the music";
	EXPECT_TRUE(seen.structSize == sizeof(RSPlaybackBlock) && seen.sampleRate == 48000 && seen.channelCount == 2
		&& seen.frames == 2 && seen.stream == 9 && seen.position == 5 && seen.length == 96000 && seen.channelMask == 3
		&& seen.active == 1) << "and knows where it is";

	g_observed.wantPause = true;
	Pass(GamePhase::Menu);
	EXPECT_FALSE(g_observed.pauseAccepted || g_observed.restartAccepted) << "there is no song to pause in a menu";
	Pass(GamePhase::Song);
	EXPECT_TRUE(g_observed.pauseAccepted && g_observed.songPaused) << "a song pauses";
	EXPECT_TRUE(g_observed.restartAccepted && g_observed.restarts == 1) << "and restarts";

	g_observed.wantPause = false;
	const auto seek = [](GamePhase phase, float seconds) {
		g_observed.soughtTo.reset();
		g_observed.wantSeek = seconds;
		Pass(phase);
		return g_observed.seekAccepted;
	};
	EXPECT_TRUE(seek(GamePhase::Song, 20.0f) && g_observed.soughtTo == 20.0f) << "the song jumps back";
	EXPECT_EQ(g_observed.songTimeSeen, 30.0f);
	EXPECT_TRUE(seek(GamePhase::Song, -5.0f) && g_observed.soughtTo == 0.0f) << "no further than its start";
	EXPECT_TRUE(!seek(GamePhase::Song, 30.5f) && !g_observed.soughtTo) << "never ahead";
	EXPECT_TRUE(!seek(GamePhase::Song, std::numeric_limits<float>::quiet_NaN()) && !g_observed.soughtTo);
	g_observed.songTime.reset();
	EXPECT_TRUE(!seek(GamePhase::Song, 20.0f) && !g_observed.soughtTo) << "nor while the time can't be read";
	EXPECT_EQ(g_observed.songTimeSeen, std::nullopt);
	g_observed.songTime = 30.0f;
	ASSERT_TRUE(g_observed.songPaused);
	EXPECT_TRUE(!seek(GamePhase::Menu, 20.0f) && !g_observed.soughtTo) << "nor in a menu";
	EXPECT_EQ(g_observed.songTimeSeen, std::nullopt);
	EXPECT_EQ(g_observed.pausedAtSongExit, false) << "a pause ends with its song, before OnSongExit";
	g_observed.wantPause = true;
	Pass(GamePhase::Song);

	g_observed.failPlaybackTick = true;
	Pass(GamePhase::Song);
	EXPECT_EQ(StatusOf("PlaybackMod"), ModStatusKind::Faulted);
	EXPECT_FALSE(g_observed.songPaused) << "a song goes on when the mod that paused it stops being Active";

	samples.fill(1000);
	Playback().ProcessMusic(samples.data(), SampleFormat::Int16, block);
	EXPECT_EQ(samples[0], 1000) << "a faulted mod's processor no longer runs";
}

// An exception in a plugin's audio code costs its own mod, not the game.
TEST_F(PluginHostIsolated, AnExceptionInAudioCodeFaultsItsMod) {
	ASSERT_EQ(StatusOf("ThrowingGuitarMod"), ModStatusKind::Active);
	ASSERT_EQ(StatusOf("ThrowingMusicMod"), ModStatusKind::Active);
	g_throwingGuitar.fail = true;
	g_throwingMusic.fail = true;

	std::array<float, 4> guitar{ 1.0f, 1.0f, 1.0f, 1.0f };
	float* channels[] = { guitar.data() };
	AudioInput().PrepareTap(0, { 48000, 1, 4 });
	EXPECT_TRUE(AudioInput().ProcessTap(0, channels, 1, 4)) << "the guitar stays as the processor left it";
	guitar.fill(1.0f);
	EXPECT_TRUE(!AudioInput().ProcessTap(0, channels, 1, 4) && guitar[0] == 1.0f) << "the next packet passes untouched";
	EXPECT_EQ(g_throwingGuitar.failures, 1) << "it isn't called again";
	AudioInput().ReleaseTap(0);

	std::array<std::int16_t, 4> music{ 1000, 1000, 1000, 1000 };
	PlaybackBlock block;
	block.sampleRate = 48000;
	block.channelCount = 2;
	block.frames = 2;
	Playback().ProcessMusic(music.data(), SampleFormat::Int16, block);
	EXPECT_EQ(music[0], 1000) << "the game plays its own block, not a half edited one";
	Playback().ProcessMusic(music.data(), SampleFormat::Int16, block);
	EXPECT_EQ(g_throwingMusic.failures, 1);

	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("ThrowingGuitarMod"), ModStatusKind::Faulted);
	EXPECT_EQ(StatusOf("ThrowingMusicMod"), ModStatusKind::Faulted);
}

// 12. The screen groups, from the game's menu names.
TEST_F(PluginHostIsolated, ScreenGroups) {
	using GameModes::ModeOfMenu;
	EXPECT_EQ(ModeOfMenu("NonStopPlay_Game", RSModeOther), RSModeNonstopPlay) << "a song screen has its mode";
	EXPECT_EQ(ModeOfMenu("RiffRepeater_Pause", RSModeOther), RSModeLearnASong) << "Riff Repeater is Learn a Song";
	EXPECT_EQ(ModeOfMenu("LearnASong_PreSongTuner", RSModeOther), RSModeSongTuner) << "a song's tuner is its own";
	EXPECT_EQ(ModeOfMenu("UIMenu_Tuner", RSModeOther), RSModeTuner) << "the menus' tuner isn't a song's";
	EXPECT_EQ(ModeOfMenu("LearnASong_SongReview", RSModeOther), RSModeScoreScreen) << "a score screen isn't its song's mode";
	EXPECT_EQ(ModeOfMenu("MixerMenu", RSModeScoreAttack), RSModeScoreAttack) << "the mixer keeps the song's mode";
	EXPECT_EQ(ModeOfMenu("MainMenu", RSModeLearnASong), RSModeOther) << "anything else is Other";
	EXPECT_TRUE(GameModes::IsPaused("SessionMode_PauseGame") && !GameModes::IsPaused("LearnASong_Game"))
		<< "a pause menu pauses";
}

namespace {
	bool ApplyFromTick(RSModsSdk::PatchGroup group) {
		g_patching.wanted = std::move(group);
		Pass(GamePhase::Menu);
		return g_patching.accepted;
	}

	bool RevertFromTick(std::string name) {
		g_patching.unwanted = std::move(name);
		Pass(GamePhase::Menu);
		return g_patching.accepted;
	}

	bool ImageUntouched() {
		return std::ranges::all_of(g_image, [](std::uint8_t byte) { return byte == kFiller; });
	}
}

// 13. Patches: only while the mod is Active or being enabled, and only where the game holds what the plugin expects.
TEST_F(PluginHostIsolated, Patches) {
	EXPECT_FALSE(g_patching.fromInitialize) << "a mod that isn't Active can't patch";
	EXPECT_TRUE(ImageUntouched());

	g_patching.enabled = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_patching.fromEnabled && g_image[PatchMod::kEntry] == 0x90) << "it patches from onEnabled";

	EXPECT_TRUE(ApplyFromTick(BytePatch("tick", 0x20)) && g_image[0x20] == 0x90) << "and from a tick";
	EXPECT_FALSE(ApplyFromTick(BytePatch("mismatch", 0x30, "55"))) << "different bytes are refused";
	EXPECT_FALSE(ApplyFromTick(BytePatch("overlap", 0x20, "90"))) << "a patched site is refused";
	EXPECT_FALSE(ApplyFromTick({ .name = "other build", .learnAndPlayDec2024 = { { 0x30, "CC", { 0x90 } } } }))
		<< "a build without sites is refused";
	EXPECT_TRUE(RevertFromTick("tick") && g_image[0x20] == kFiller) << "it reverts one group";
	EXPECT_FALSE(RevertFromTick("tick")) << "once";

	ProvideImage(GameVersion::Build::Unknown);
	EXPECT_FALSE(ApplyFromTick(BytePatch("unknown", 0x30))) << "an unknown build is refused";
	ProvideImage(GameVersion::Build::LearnAndPlayDec2024);
	EXPECT_TRUE(ApplyFromTick({ .name = "offset", .learnAndPlayDec2024 = { { 0x30, "CC", { 0x90 } } } }) && g_image[0x30] == 0x90)
		<< "each build has its own sites";
	ProvideImage(GameVersion::Build::September2022);
}

// 14. What a plugin could hand over wrong is refused before the game is looked at.
TEST_F(PluginHostIsolated, IncompletePatches) {
	const auto* patch = reinterpret_cast<const RSPatchV1*>(Interface(RS_PATCH_INTERFACE, RS_PATCH_VERSION));
	ASSERT_NE(patch, nullptr) << "rsmods.patch is offered";

	const std::uint8_t replacement = 0x90;
	const RSPatchSite whole{ kImageBase + 0x40, RS_STR("CC"), &replacement, 1 };
	const auto refused = [&](RSPatchSite site, std::uint32_t count, RSStr name, std::uint32_t structSize) {
		RSPatchGroup group{};
		group.structSize = structSize;
		group.name = name;
		group.september2022 = &site;
		group.september2022Count = count;
		return patch->apply(nullptr, &group) == RSErr;
	};

	const auto fullSize = static_cast<std::uint32_t>(sizeof(RSPatchGroup));
	EXPECT_EQ(patch->apply(nullptr, nullptr), RSErr) << "no group";
	EXPECT_TRUE(refused(whole, 1, RS_STR("short"), 4)) << "a group without its fields";
	EXPECT_TRUE(refused(whole, 1, RSStr{}, fullSize)) << "no name";
	EXPECT_TRUE(refused(whole, RS_PATCH_MAX_SITES + 1, RS_STR("many"), fullSize)) << "more sites than a group may have";

	RSPatchSite incomplete = whole;
	incomplete.expected = RSStr{};
	EXPECT_TRUE(refused(incomplete, 1, RS_STR("unchecked"), fullSize)) << "nothing to check";
	incomplete = whole;
	incomplete.replacement = nullptr;
	EXPECT_TRUE(refused(incomplete, 1, RS_STR("empty"), fullSize)) << "nothing to write";
	EXPECT_EQ(g_image[0x40], kFiller);
}

// 15. Patches leave the game with their mod: when it is switched off, when it faults, and when enabling it fails.
TEST_F(PluginHostIsolated, PatchesLeaveWithTheirMod) {
	g_patching.enabled = false;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(StatusOf("PatchMod") == ModStatusKind::Disabled && ImageUntouched()) << "switched off, every group is out";
	EXPECT_EQ(g_patching.entryAtDisabled, kFiller) << "before its own onDisabled runs";
	EXPECT_FALSE(g_patching.fromDisabled) << "which can't patch again";

	g_patching.enabled = true;
	EXPECT_TRUE(ApplyFromTick(BytePatch("tick", 0x20)) && !ImageUntouched()) << "switched on again, it patches again";
	g_patching.failTick = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(StatusOf("PatchMod") == ModStatusKind::Faulted && ImageUntouched()) << "a fault takes every group out";

	g_patching.failTick = false;
	g_patching.failOnEnabled = true;
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_patching.fromEnabled && StatusOf("PatchMod") == ModStatusKind::Faulted && ImageUntouched())
		<< "a failed onEnabled leaves nothing behind";
}

// 16. After the other patch steps, since the stuck patch stays: a mod whose patch can't be taken out is Faulted rather
// than merely off.
TEST_F(PluginHostIsolated, AStuckPatchFaultsItsMod) {
	g_patching.failOnEnabled = false;
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
	ASSERT_EQ(StatusOf("PatchMod"), ModStatusKind::Active);

	ImageTransaction::stuck = true;
	g_patching.enabled = false;
	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("PatchMod"), ModStatusKind::Faulted);
}

namespace {
	// The game's thread comes to HookMod's site.
	void ReachEntry() {
		HookFrame frame{};
		RunHook(*g_points.at(0), frame, [](HookBinding& binding, RSHookRegisters& registers) {
			return binding.callback(binding.user, &registers);
		});
	}

	bool EntryHeld() {
		return g_points.at(0)->binding.load() != nullptr;
	}

	void SwitchHookMod(bool on) {
		g_hooking.enabled = on;
		Pass(GamePhase::Menu);
	}

	void RetryHookMod() {
		Registry().RequestRetryFaulted();
		Pass(GamePhase::Menu);
	}
}

// 17. Hooks: only while the mod is Active or being enabled. The jump stays in the game, the callback goes with its mod.
TEST_F(PluginHostIsolated, Hooks) {
	EXPECT_FALSE(g_hooking.fromInitialize) << "a mod that isn't Active can't hook";
	EXPECT_TRUE(g_points.empty());

	SwitchHookMod(true);
	ASSERT_TRUE(g_hooking.fromEnabled && g_points.size() == 1) << "it hooks from onEnabled";
	ReachEntry();
	EXPECT_EQ(g_hooking.reached, 1) << "the game's thread reaches the mod's function";

	SwitchHookMod(false);
	EXPECT_FALSE(g_hooking.heldAtDisabled) << "its callback is gone before its own onDisabled runs";
	EXPECT_FALSE(g_hooking.fromDisabled) << "which can't hook again";
	ReachEntry();
	EXPECT_EQ(g_hooking.reached, 1);
	EXPECT_EQ(g_image[HookMod::kEntry], 0xE9) << "the jump stays";

	SwitchHookMod(true);
	EXPECT_TRUE(g_hooking.fromEnabled && EntryHeld() && g_points.size() == 1) << "switched on again, nothing is written";

	g_hooking.removeOnTick = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(g_hooking.removed && !EntryHeld()) << "a mod can take its own hooks out";
	SwitchHookMod(false);
}

// 18. A hook that fails stops at once, and its mod faults on MainThread.
TEST_F(PluginHostIsolated, AFailedHookFaultsItsMod) {
	g_hooking.answer = RSHookFailed;
	SwitchHookMod(true);
	ReachEntry();
	EXPECT_FALSE(EntryHeld());
	EXPECT_EQ(StatusOf("HookMod"), ModStatusKind::Active) << "nothing is touched on the game's thread";
	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("HookMod"), ModStatusKind::Faulted);

	RetryHookMod();
	ASSERT_TRUE(StatusOf("HookMod") == ModStatusKind::Active && EntryHeld()) << "a retry hooks again";
	ReachEntry();
	SwitchHookMod(false);
	EXPECT_EQ(StatusOf("HookMod"), ModStatusKind::Faulted) << "switched off before the next tick, it still counts";

	g_hooking.answer = RSHookSkip;
	g_hooking.enabled = true;
	g_hooking.failOnEnabled = true;
	RetryHookMod();
	EXPECT_TRUE(g_hooking.fromEnabled && StatusOf("HookMod") == ModStatusKind::Faulted && !EntryHeld())
		<< "a failed onEnabled leaves no callback behind";
}

// 19. What a plugin could hand over wrong is refused before the game is looked at.
TEST_F(PluginHostIsolated, IncompleteHooks) {
	const auto* hooks = reinterpret_cast<const RSHooksV1*>(Interface(RS_HOOKS_INTERFACE, RS_HOOKS_VERSION));
	ASSERT_NE(hooks, nullptr) << "rsmods.hooks is offered";

	const std::array<std::uint32_t, RS_HOOKS_MAX_EXITS + 1> exits{};
	const RSHookCallback callback = [](void*, RSHookRegisters*) { return RSHookRun; };
	const RSHookSite whole{ kImageBase + 0xC0, RS_STR("CC CC CC CC CC"), callback, nullptr, 0, nullptr, 0 };
	const auto refused = [&](const RSHookSite* site, std::uint32_t count, RSStr name, std::uint32_t structSize) {
		RSHookGroup group{};
		group.structSize = structSize;
		group.name = name;
		group.september2022 = site;
		group.september2022Count = count;
		return hooks->place(nullptr, &group) == RSErr;
	};

	const auto fullSize = static_cast<std::uint32_t>(sizeof(RSHookGroup));
	EXPECT_EQ(hooks->place(nullptr, nullptr), RSErr) << "no group";
	EXPECT_TRUE(refused(&whole, 1, RS_STR("short"), 4)) << "a group without its fields";
	EXPECT_TRUE(refused(&whole, 1, RSStr{}, fullSize)) << "no name";
	EXPECT_TRUE(refused(&whole, RS_HOOKS_MAX_SITES + 1, RS_STR("many"), fullSize)) << "more sites than a group may have";
	EXPECT_TRUE(refused(nullptr, 1, RS_STR("none"), fullSize)) << "a count without its sites";

	RSHookSite incomplete = whole;
	incomplete.expected = RSStr{};
	EXPECT_TRUE(refused(&incomplete, 1, RS_STR("unchecked"), fullSize)) << "nothing to check";
	incomplete = whole;
	incomplete.callback = nullptr;
	EXPECT_TRUE(refused(&incomplete, 1, RS_STR("empty"), fullSize)) << "nothing to run";
	incomplete = whole;
	incomplete.exitCount = 1;
	EXPECT_TRUE(refused(&incomplete, 1, RS_STR("exits"), fullSize)) << "a count without its exits";
	incomplete.exits = exits.data();
	incomplete.exitCount = RS_HOOKS_MAX_EXITS + 1;
	EXPECT_TRUE(refused(&incomplete, 1, RS_STR("exits"), fullSize)) << "more exits than a site may have";

	EXPECT_EQ(g_image[0xC0], kFiller);
}

// 20. A mod saves its own settings, from any thread. The value reaches it with onSettingsChanged on the next tick.
TEST_F(PluginHostIsolated, SavedSettings) {
	const RSModsSdk::SettingSaver& saver = g_saving.saver;
	EXPECT_FALSE(saver.Save("SavingTuning", "Eb")) << "nothing is saved before the DLL provides its side";

	PluginHost::ProvideSettings({ &SaveAsTheDllDoes });
	bool saved = false;
	std::thread page([&] { saved = saver.Save("SavingTuning", "Eb") && saver.Save("SavingLevel", "-5"); });
	page.join();
	EXPECT_TRUE(saved);
	EXPECT_EQ(g_saving.written, (std::vector<std::string>{ "Plugin.SavingMod|Tuning=Eb", "Plugin.SavingMod|Level=-5" }));

	Pass(GamePhase::Menu);
	EXPECT_EQ(g_saving.settingsChanged, 1) << "both arrive together";
	EXPECT_EQ(g_saving.tuning, "Eb");
	EXPECT_EQ(g_saving.level, -5);

	EXPECT_TRUE(saver.Save("SavingShow", "off") && saver.Save("SavingKey", "VK_F7") && saver.Save("SavingName", "A name; with #"));
	EXPECT_TRUE(saver.Save("SavingName", "")) << "text can be empty";
}

// 21. What RSMods.ini couldn't hold, and what isn't the mod's, is refused before anything is written.
TEST_F(PluginHostIsolated, RefusedSaves) {
	const auto* settings = reinterpret_cast<const RSSettingsV1*>(Interface(RS_SETTINGS_INTERFACE, RS_SETTINGS_VERSION));
	ASSERT_NE(settings, nullptr);
	g_saving.written.clear();

	struct Refusal {
		std::string_view key;
		std::string_view value;
	};
	const Refusal refusals[] = {
		{ "PluginHostedEnabled", "on" }, { "Nothing", "on" }, { "SavingShow", "1" }, { "SavingShow", "yes" },
		{ "SavingLevel", "11" }, { "SavingLevel", "-6" }, { "SavingLevel", "3.5" }, { "SavingLevel", "" },
		{ "SavingLevel", "99999999999" }, { "SavingTuning", "eb" }, { "SavingTuning", "D" }, { "SavingKey", "VK_NOTHING" },
		{ "SavingName", "two\nlines" }, { "SavingName", "one\r" }, { "SavingName", " spaced" }, { "SavingName", "spaced\t" },
	};
	for (const Refusal& refusal : refusals)
		EXPECT_FALSE(g_saving.saver.Save(refusal.key, refusal.value)) << refusal.key << "=" << refusal.value;

	EXPECT_EQ(settings->save(nullptr, RS_STR("SavingShow"), RS_STR("on")), RSErr) << "without a mod";
	EXPECT_TRUE(g_saving.written.empty());
}

// 22. Judged notes reach a listener on MainThread, before the hooks that would look at them.
TEST_F(PluginHostIsolated, JudgedNotes) {
	using Seen = std::vector<std::string>;
	EXPECT_TRUE(g_notes.refusedUnhooked) << "no listener without the game's scoring hooked";
	ASSERT_TRUE(g_notes.added) << "one is added once it is";

	PassWithNotes(GamePhase::Song, { JudgedChord(1), JudgedChord(2) });
	EXPECT_EQ(g_notes.seen, (Seen{ "1", "2", "tick" })) << "in order, before the tick";
	EXPECT_FALSE(g_notes.fromTick) << "a listener can't be added outside onInitialize";
	const RSNoteJudged& note = g_notes.last;
	EXPECT_TRUE(note.structSize == sizeof(note) && note.player == 1 && note.hit == 1 && note.counted == 1
		&& note.noteTime == 12.5f && note.hitTime == 12.25f && note.string == -1 && note.fret == -1)
		<< "with every field";

	PassWithNotes(GamePhase::Song, {});
	EXPECT_EQ(g_notes.seen, Seen{ "tick" }) << "each note once";

	PassWithNotes(GamePhase::Menu, { JudgedChord(3) });
	EXPECT_EQ(g_notes.seen, (Seen{ "3", "exit", "tick" })) << "a song's last notes come before its end";
}

TEST_F(PluginHostIsolated, AFailedNoteListenerFaultsItsMod) {
	g_notes.enabled = false;
	PassWithNotes(GamePhase::Song, {});
	PassWithNotes(GamePhase::Song, { JudgedChord(4) });
	EXPECT_TRUE(g_notes.seen.empty()) << "a mod that isn't Active gets none";

	g_notes.enabled = true;
	PassWithNotes(GamePhase::Song, {});
	EXPECT_EQ(StatusOf("NotesMod"), ModStatusKind::Active);

	g_notes.failNext = true;
	PassWithNotes(GamePhase::Song, { JudgedChord(5), JudgedChord(6) });
	EXPECT_EQ(std::ranges::count(g_notes.seen, "5"), 1) << "the failing note isn't given again as the song closes";
	EXPECT_EQ(std::ranges::count(g_notes.seen, "6"), 0);
	EXPECT_EQ(StatusOf("NotesMod"), ModStatusKind::Faulted);
}

// 23. The game's objects: what is refused, and that a change ends with its mod.
TEST_F(PluginHostIsolated, GameObjects) {
	constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
	g_objects.enabled = true;

	bool changed = true;
	g_objects.onTick = [&](Context& ctx) { changed = ctx.ChangeObjects("Number1", RSObjectSize, { 3 }); };
	Registry().Tick(GamePhase::Song);
	EXPECT_FALSE(changed) << "on a game whose objects can't be changed";

	g_objects.available = true;
	bool refused = false;
	g_objects.onTick = [&](Context& ctx) {
		refused = !ctx.ChangeObjects("", RSObjectSize, { 3 }) && !ctx.ChangeObjects("Number1", RSObjectSize, { -1 })
			&& !ctx.ChangeObjects("Number1", RSObjectPosition, { 0, kNan, 0 })
			&& !ctx.ChangeObjects("Number1", static_cast<RSObjectSetting>(9), { 1 })
			&& !ctx.ChangeObjects("Number1", RSObjectFieldOfView, { 0 });
		changed = ctx.ChangeObjects("Number*", RSObjectSize, { 3 }) && ctx.ChangeObjects("Number1", RSObjectPosition, { 0, 0, 5 });
	};
	Registry().Tick(GamePhase::Song);
	EXPECT_TRUE(refused);
	ASSERT_TRUE(changed);

	OneObject game;
	game.Frame();
	EXPECT_EQ(game.size[0], 6.0f);
	EXPECT_EQ(game.position[2], 8.0f);

	std::optional<std::vector<RSObject>> listed;
	g_objects.onTick = [&](Context& ctx) { listed = ctx.Objects("Number*"); };
	Registry().Tick(GamePhase::Song);
	EXPECT_FALSE(listed) << "nothing before the game has been asked";
	game.Frame();
	g_objects.onTick = [&](Context& ctx) { listed = ctx.Objects("Number*"); };
	Registry().Tick(GamePhase::Song);
	ASSERT_TRUE(listed && listed->size() == 1);
	const RSObject& object = listed->front();
	EXPECT_STREQ(object.kind, "Number1");
	EXPECT_EQ(object.has, 1u << RSObjectSize | 1u << RSObjectPosition);
	EXPECT_TRUE(object.structSize == sizeof(object) && object.size == 6.0f && object.position[2] == 8.0f);

	struct NewerObject {
		RSObject known;
		std::int32_t added;
	};
	NewerObject newer{ {}, 99 };
	newer.known.structSize = sizeof(newer);
	std::uint32_t count = 0;
	g_objects.onTick = [&](Context& ctx) {
		ctx.Host().objects->list(ctx.Raw(), RS_STR("Number*"), &newer.known, 1, &count);
	};
	Registry().Tick(GamePhase::Song);
	EXPECT_TRUE(count == 1 && newer.known.size == 6.0f && newer.known.structSize == sizeof(newer));
	EXPECT_EQ(newer.added, 0) << "a field this host doesn't know reads as zero";

	g_objects.enabled = false;
	Registry().Tick(GamePhase::Song);
	game.Frame();
	EXPECT_EQ(game.size[0], 2.0f) << "a mod that is turned off gives the game back";
	EXPECT_EQ(game.position[2], 3.0f);
}

// 24. Fades of the whole picture: what is refused, and what the game gets.
TEST_F(PluginHostIsolated, ScreenFades) {
	g_objects.enabled = true;
	g_objects.available = false;
	bool faded = true;
	g_objects.onTick = [&](Context& ctx) { faded = ctx.FadeScreen(RSScreenSaturation, { 0 }, 1, 1, 1); };
	Registry().Tick(GamePhase::Song);
	EXPECT_FALSE(faded) << "on a game whose picture can't be faded";

	g_objects.available = true;
	bool refused = false;
	g_objects.onTick = [&](Context& ctx) {
		refused = !ctx.FadeScreen(RSScreenColor, { 1, std::numeric_limits<float>::infinity(), 0 }, 1, 1, 1)
			&& !ctx.FadeScreen(RSScreenColor, { 1, 0, 0 }, -1, 1, 1)
			&& !ctx.FadeScreen(RSScreenColor, { 1, 0, 0 }, 1, std::numeric_limits<float>::quiet_NaN(), 1)
			&& !ctx.FadeScreen(RSScreenColor, { 1, 0, 0 }, 1, 100, 1)
			&& !ctx.FadeScreen(static_cast<RSScreenEffect>(7), { 1, 0, 0 }, 1, 1, 1);
		faded = ctx.FadeScreen(RSScreenColor, { 1, 0.5f, 0 }, 1, 2, 3);
		refused = refused && !ctx.FadeScreen(RSScreenColor, { 0, 0, 0 }, 1, 1, 1);
	};
	Registry().Tick(GamePhase::Song);
	EXPECT_TRUE(refused);
	EXPECT_TRUE(faded);

	RecordingScreen game;
	Screen().Apply(game);
	ASSERT_EQ(game.started.size(), 1u);
	const ScreenFade& fade = game.started.front();
	EXPECT_EQ(fade.effect, ScreenEffect::Color);
	EXPECT_EQ(fade.amount, (std::array<float, 3>{ 1, 0.5f, 0 }));
	EXPECT_TRUE(fade.in == 1 && fade.hold == 2 && fade.out == 3);
}

// 25. An overlay's claim reaches the framework, and only for the frame it was made in.
TEST_F(PluginHostIsolated, OverlayInput) {
	const auto* imgui = reinterpret_cast<const RSImGuiV1*>(Interface(RS_IMGUI_INTERFACE, RS_IMGUI_VERSION));
	ASSERT_NE(imgui, nullptr) << "rsmods.imgui was provided";

	Input().BeginOverlays();
	imgui->claimInput();
	Input().EndOverlays();
	EXPECT_TRUE(Input().OverlayWantsInput());

	Input().BeginOverlays();
	Input().EndOverlays();
	EXPECT_FALSE(Input().OverlayWantsInput());
}

namespace {
	const RSMemoryV1* MemoryTable() {
		return reinterpret_cast<const RSMemoryV1*>(Interface(RS_MEMORY_INTERFACE, RS_MEMORY_VERSION));
	}

	template <typename T>
	void PutInImage(std::uint32_t offset, const T& value) {
		std::memcpy(g_image.data() + offset, &value, sizeof(value));
	}
}

// 26. Memory: a place in the executable is found on the build it is listed for only.
TEST_F(PluginHostIsolated, LocatedMemory) {
	ASSERT_NE(MemoryTable(), nullptr) << "rsmods.memory is offered";
	const RSModsSdk::MemoryReader memory(MemoryTable());

	ProvideImage(GameVersion::Build::September2022);
	EXPECT_EQ(memory.Locate(kImageBase + 0xC0, 0x20), kImageBase + 0xC0) << "a virtual address stays as it is";
	EXPECT_FALSE(memory.Locate(0, 0x20)) << "a place that isn't known on this build";
	EXPECT_TRUE(memory.Locate(kImageBase + 0xFF, 0) && !memory.Locate(kImageBase + 0x100, 0) && !memory.Locate(0xC0, 0))
		<< "only inside the executable";

	ProvideImage(GameVersion::Build::LearnAndPlayDec2024);
	EXPECT_EQ(memory.Locate(kImageBase + 0xC0, 0x20), kImageBase + 0x20) << "an offset counts from the image";
	EXPECT_FALSE(memory.Locate(kImageBase + 0xC0, 0));

	ProvideImage(GameVersion::Build::Unknown);
	EXPECT_FALSE(memory.Locate(kImageBase + 0xC0, 0x20)) << "nothing is known about another executable";
	ProvideImage(GameVersion::Build::September2022);
}

// 27. Memory: reads and pointer chains end in a value or in nothing, wherever they lead.
TEST_F(PluginHostIsolated, ReadMemory) {
	const RSModsSdk::MemoryReader memory(MemoryTable());
	constexpr std::uint32_t kGlobal = kImageBase + 0xC0;
	constexpr std::uint32_t kGlobalWithoutObject = kImageBase + 0xC4;
	PutInImage(0xC0, kImageBase + 0xC8);
	PutInImage(0xC4, std::uint32_t{ 0 });
	PutInImage(0xCC, kImageBase + 0xD0);
	PutInImage(0xD8, 12.5f);

	const auto seconds = memory.Follow(kGlobal, { 0x4, 0x8 });
	EXPECT_EQ(seconds, kImageBase + 0xD8) << "each offset is added to the pointer read before it";
	EXPECT_EQ(memory.Read<float>(seconds.value_or(0)), 12.5f);
	EXPECT_EQ(memory.Follow(kGlobal, {}), kGlobal) << "without offsets there is nothing to follow";
	EXPECT_FALSE(memory.Follow(kGlobalWithoutObject, { 0x4 })) << "a null pointer";
	EXPECT_FALSE(memory.Follow(kGlobal, { 0x1000, 0x8 })) << "a link outside what can be read";
	EXPECT_FALSE(memory.Follow(kGlobal, { 0xFFFFFFFF })) << "an offset past the last address";

	EXPECT_FALSE(memory.Read<int>(0));
	EXPECT_FALSE(memory.Read<std::uint32_t>(kImageBase + 0xFE)) << "a value that is only partly there";

	std::uint32_t out = 0;
	EXPECT_EQ(MemoryTable()->read(kGlobal, nullptr, 4), RSErr);
	EXPECT_EQ(MemoryTable()->follow(kGlobal, nullptr, 1, &out), RSErr);
	EXPECT_TRUE(MemoryTable()->follow(kGlobal, nullptr, 0, nullptr) == RSErr
		&& MemoryTable()->locate(kGlobal, 0, nullptr) == RSErr) << "a call without somewhere to answer is refused";

	PluginHost::ProvidePatching({});
	EXPECT_TRUE(!memory.Read<float>(kImageBase + 0xD8) && !memory.Follow(kGlobal, { 0x4 }) && !memory.Locate(kGlobal, 0xC0))
		<< "outside the game, as when a plugin's settings are dumped";
	ProvideImage(GameVersion::Build::September2022);
}

// Sound devices: one mod at a time stands between the game and Windows, for as long as it runs.
TEST_F(PluginHostIsolated, SoundDevices) {
	static bool callHooked = false;
	PluginHost::ProvideDevices({ [] { return callHooked; } });
	auto* const windows = reinterpret_cast<IMMDeviceEnumerator*>(0x1000);
	auto* const plugins = reinterpret_cast<IMMDeviceEnumerator*>(0x2000);
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), nullptr) << "nobody replaces them yet";

	IMMDeviceEnumerator* given = nullptr;
	IMMDeviceEnumerator* answer = plugins;
	bool replaces = false;
	g_script = { .enabled = true };
	g_script.onTick = [&](Context& ctx) {
		replaces = ctx.ReplaceSoundDevices([&](IMMDeviceEnumerator* enumerator) {
			given = enumerator;
			return answer;
		});
	};
	Pass(GamePhase::Menu);
	EXPECT_FALSE(replaces) << "the game's call isn't hooked";

	callHooked = true;
	Pass(GamePhase::Menu);
	EXPECT_TRUE(replaces);
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), plugins);
	EXPECT_EQ(given, windows);
	answer = nullptr;
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), nullptr) << "the plugin leaves the game its own";

	bool secondReplaces = true;
	g_objects.enabled = true;
	g_objects.onTick = [&](Context& ctx) { secondReplaces = ctx.ReplaceSoundDevices([&](auto*) { return plugins; }); };
	Pass(GamePhase::Menu);
	EXPECT_FALSE(secondReplaces) << "one mod at a time";
	g_objects.enabled = false;

	answer = plugins;
	g_script.enabled = false;
	Pass(GamePhase::Menu);
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), nullptr) << "it isn't asked once its mod is off";
	g_script = {};
}

// A failure on the game's thread costs the mod, and the game keeps its own devices.
TEST_F(PluginHostIsolated, SoundDevicesThatFail) {
	auto* const windows = reinterpret_cast<IMMDeviceEnumerator*>(0x1000);
	int asked = 0;
	g_objects.enabled = true;
	g_objects.onTick = [&](Context& ctx) {
		ctx.ReplaceSoundDevices([&](IMMDeviceEnumerator*) -> IMMDeviceEnumerator* {
			++asked;
			throw std::runtime_error("no device");
		});
	};
	Pass(GamePhase::Menu);
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), nullptr);
	EXPECT_EQ(PluginHost::DevicesInPlaceOf(windows), nullptr);
	EXPECT_EQ(asked, 1) << "it isn't asked again";

	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("ObjectsMod"), ModStatusKind::Faulted);
	g_objects.enabled = false;
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
}

// Shared values: read by the publishing mod's id, for as long as that mod runs.
TEST_F(PluginHostIsolated, SharedValues) {
	std::optional<double> read;
	const auto readShift = [&] {
		g_objects.onTick = [&](Context& ctx) { read = ctx.Published("ScriptedMod", "shift"); };
		Pass(GamePhase::Menu);
	};
	g_objects.enabled = true;
	readShift();
	EXPECT_FALSE(read) << "nothing is published yet";

	bool refusedEmptyName = false;
	g_script = { .enabled = true };
	g_script.onEnabled = [&](Context& ctx) {
		refusedEmptyName = !ctx.Publish("", 1);
		ctx.Publish("shift", -2);
	};
	Pass(GamePhase::Menu);
	readShift();
	EXPECT_TRUE(refusedEmptyName);
	EXPECT_EQ(read, -2.0);

	g_script.onTick = [](Context& ctx) { ctx.Publish("shift", -1.5); };
	Pass(GamePhase::Menu);
	readShift();
	EXPECT_EQ(read, -1.5) << "a later value replaces it";

	std::optional<double> otherName, otherMod;
	g_objects.onTick = [&](Context& ctx) {
		otherName = ctx.Published("ScriptedMod", "Shift");
		otherMod = ctx.Published("ObjectsMod", "shift");
	};
	Pass(GamePhase::Menu);
	EXPECT_FALSE(otherName || otherMod) << "names are exact, and each mod has its own";

	bool refusedWhileStopping = false;
	g_script.onDisabled = [&](Context& ctx) { refusedWhileStopping = !ctx.Publish("shift", 3); };
	g_script.enabled = false;
	Pass(GamePhase::Menu);
	readShift();
	EXPECT_TRUE(refusedWhileStopping);
	EXPECT_FALSE(read) << "it goes with the mod";

	g_script = {};
	g_objects.enabled = false;
	Pass(GamePhase::Menu);
}

// 28. Features: a mod holds RSMods' own switches, and the player's settings are back when it stops.
TEST_F(PluginHostIsolated, HeldFeatures) {
	SettingsSchema().Register(nullptr, {
		Framework::Toggle("HostLooping", "Looping"),
		Framework::Toggle("HostLyrics", "Lyrics"),
		Framework::Toggle("HostMetronome", "Metronome").HoldableAs(Holdable::OffOnly),
		Framework::Toggle("HostFastLoad", "Fast load").HoldableAs(Holdable::Never),
		Framework::Numeric("HostVolume", "Volume"),
	});
	SettingValues().SetValue("HostLooping", "on");
	SettingValues().Hold("HostLyrics", true, "OtherMod");

	bool held = false;
	bool readsOn = true;
	bool refused = false;
	g_objects.enabled = true;
	g_objects.onTick = [&](Context& ctx) {
		held = ctx.HoldFeature("HostLooping", false) && ctx.HoldFeature("HostMetronome", false);
		readsOn = ctx.IsOn("HostLooping");
		refused = !ctx.HoldFeature("HostMetronome", true) && !ctx.HoldFeature("HostFastLoad", false)
			&& !ctx.HoldFeature("HostVolume", true) && !ctx.HoldFeature("HostLyrics", false)
			&& !ctx.HoldFeature("PluginHostedEnabled", false) && !ctx.HoldFeature("NoSuchSetting", false);
	};
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(held && !readsOn) << "it reads as held at once";
	EXPECT_TRUE(refused) << "a restart, the player's, no switch, held the other way, a plugin's and unknown";
	{
		const PlayersValues own;
		EXPECT_TRUE(SettingValues().IsOn("HostLooping")) << "the player's setting hasn't changed";
	}

	g_objects.settingsChanges = 0;
	Registry().Tick(GamePhase::Menu);
	EXPECT_EQ(g_objects.settingsChanges, 1) << "every mod hears of it";
	g_objects.onTick = [&](Context& ctx) { held = ctx.HoldFeature("HostLooping", false); };
	Registry().Tick(GamePhase::Menu);
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(held && g_objects.settingsChanges == 1) << "but not when nothing changes, or a mod could keep itself busy";

	bool released = false;
	g_objects.onTick = [&](Context& ctx) { released = ctx.ReleaseFeature("HostMetronome") && !ctx.ReleaseFeature("HostMetronome"); };
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(released && !SettingValues().HeldAs("HostMetronome"));

	g_objects.enabled = false;
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(SettingValues().IsOn("HostLooping")) << "it goes back when the mod stops";
	SettingValues().ReleaseAll("OtherMod");
}

// 29. A feature the player took back stays theirs.
TEST_F(PluginHostIsolated, AFeatureTakenBack) {
	bool held = false;
	const auto hold = [&](Context& ctx) { held = ctx.HoldFeature("HostLooping", false); };
	g_objects.enabled = true;
	g_objects.onTick = hold;
	Registry().Tick(GamePhase::Menu);
	ASSERT_TRUE(held);

	SettingValues().TakeBack("HostLooping");
	g_objects.onTick = hold;
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(!held && SettingValues().IsOn("HostLooping"));
	g_objects.enabled = false;
	Registry().Tick(GamePhase::Menu);
}

// 30. Main menu: told once per activation, before the tick, and never to a plugin whose headers lacked it.
TEST_F(PluginHostIsolated, MainMenu) {
	g_objects.enabled = true;
	Registry().Tick(GamePhase::Loading);
	Registry().Tick(GamePhase::Menu);
	EXPECT_EQ(g_objects.mainMenus, 0) << "a dialog before the main menu is a menu too";

	g_objects.ticks = 0;
	PluginHost::NoteMainMenu();
	Registry().Tick(GamePhase::Menu);
	PluginHost::NoteMainMenu();
	Registry().Tick(GamePhase::Song);
	Registry().Tick(GamePhase::Menu);
	EXPECT_EQ(g_objects.mainMenus, 1) << "once, however often the game goes back to a menu";
	EXPECT_EQ(g_objects.ticksBeforeMainMenu, 0) << "before the tick it comes with";

	g_objects.enabled = false;
	Registry().Tick(GamePhase::Song);
	g_objects.enabled = true;
	Registry().Tick(GamePhase::Song);
	EXPECT_EQ(g_objects.mainMenus, 2) << "again after switching it on, since its patches went when it stopped";
	g_objects.enabled = false;
	Registry().Tick(GamePhase::Menu);

	EXPECT_EQ(StatusOf("FirstHeadersMod"), ModStatusKind::Active) << "a plugin with the first v1 headers still runs";
	EXPECT_EQ(g_shortDescCalls, 0) << "what its struct has no room for isn't read";
	EXPECT_FALSE(StatusListed("TruncatedMod")) << "a struct shorter than those is refused";
}

// 31. The chart: a copy of what the DLL published, for each player, with a number that changes with it.
TEST_F(PluginHostIsolated, Chart) {
	auto published = std::make_shared<SongChart>();
	published->length = 90.0f;
	published->beats = { { sizeof(RSChartBeat), 1.0f, 1, 0 }, { sizeof(RSChartBeat), 1.5f, 1, 1 } };
	published->notes.resize(3, RSChartNote{ .structSize = sizeof(RSChartNote), .string = 4, .chord = -1 });
	published->notes[2].time = 2.5f;
	EXPECT_FALSE(PluginHost::ChartWanted()) << "having the interface isn't using it";

	std::optional<RSModsSdk::Chart> chart;
	std::optional<std::uint32_t> number;
	const auto read = [&](std::uint32_t player) {
		g_objects.onTick = [&, player](Context& ctx) {
			number = ctx.ChartNumber(player);
			chart = ctx.ReadChart(player);
		};
		Registry().Tick(GamePhase::Song);
	};
	g_objects.enabled = true;
	read(0);
	EXPECT_TRUE(!chart && !number) << "no song";
	EXPECT_TRUE(PluginHost::ChartWanted());

	PluginHost::PublishChart(0, published, {});
	read(0);
	ASSERT_TRUE(chart && number);
	EXPECT_TRUE(chart->number == *number && *number != 0 && chart->length == 90.0f);
	EXPECT_TRUE(chart->beats.size() == 2 && chart->beats[1].time == 1.5f && chart->beats[1].beat == 1);
	EXPECT_TRUE(chart->notes.size() == 3 && chart->notes[2].time == 2.5f && chart->notes[2].string == 4);
	EXPECT_TRUE(chart->sections.empty() && chart->phrases.empty() && chart->chords.empty());

	const std::uint32_t first = *number;
	PluginHost::PublishChart(0, published, {});
	read(0);
	EXPECT_EQ(number, first) << "the same chart";
	PluginHost::PublishChart(1, std::make_shared<SongChart>(), {});
	read(1);
	EXPECT_TRUE(number && number != first) << "another player's is another chart";
	PluginHost::PublishChart(0, std::make_shared<SongChart>(*published), {});
	read(0);
	EXPECT_TRUE(number && number != first) << "and so is the next song's";
	read(2);
	EXPECT_FALSE(number) << "there is no third player";
	PluginHost::PublishChart(0, nullptr, {});
	PluginHost::PublishChart(1, nullptr, {});
	read(0);
	EXPECT_FALSE(chart) << "the song is over";
	g_objects.enabled = false;
	Registry().Tick(GamePhase::Menu);
}

// 31b. What the player is shown follows their level in each phrase, and has a number of its own.
TEST_F(PluginHostIsolated, ShownChart) {
	const auto note = [](float time, std::int32_t phrase) {
		return RSChartNote{ .structSize = sizeof(RSChartNote), .time = time, .phrase = phrase };
	};
	auto published = std::make_shared<SongChart>();
	published->phrases.resize(2);
	published->levels = { { note(1.0f, 0), note(5.0f, 1) }, { note(1.0f, 0), note(2.0f, 0), note(5.0f, 1), note(6.0f, 1) } };

	std::optional<RSModsSdk::ShownChart> shown;
	std::optional<std::uint32_t> chartNumber;
	std::optional<std::uint32_t> shownNumber;
	const auto publish = [&](const std::vector<std::int32_t>& levels) {
		PluginHost::PublishChart(0, published, levels);
		g_objects.onTick = [&](Context& ctx) {
			chartNumber = ctx.ChartNumber();
			shownNumber = ctx.ShownNumber();
			shown = ctx.ReadShown();
		};
		Registry().Tick(GamePhase::Song);
	};
	g_objects.enabled = true;

	publish({});
	EXPECT_TRUE(chartNumber && !shownNumber && !shown) << "the chart is there before the player's levels are";
	publish({ 0, 1 });
	ASSERT_TRUE(shown && shownNumber);
	EXPECT_EQ(shown->number, *shownNumber);
	EXPECT_EQ(shown->levels, (std::vector<std::int32_t>{ 0, 1 }));
	ASSERT_EQ(shown->notes.size(), 3u);
	EXPECT_TRUE(shown->notes[0].time == 1.0f && shown->notes[1].time == 5.0f && shown->notes[2].time == 6.0f);

	const auto firstChart = chartNumber;
	const auto firstShown = shownNumber;
	publish({ 0, 1 });
	EXPECT_EQ(shownNumber, firstShown) << "the same levels";
	publish({ 1, 1 });
	EXPECT_TRUE(shownNumber && shownNumber != firstShown) << "the game moved a phrase up";
	EXPECT_EQ(shown->notes.size(), 4u);
	EXPECT_EQ(chartNumber, firstChart) << "in the same chart";
	publish({});
	EXPECT_FALSE(shown) << "unknown again";

	PluginHost::PublishChart(0, nullptr, {});
	g_objects.enabled = false;
	Registry().Tick(GamePhase::Menu);
}

// 32. A plugin whose elements are longer or shorter than the host's still gets each one where it looks for it.
TEST_F(PluginHostIsolated, ChartElementSizes) {
	auto published = std::make_shared<SongChart>();
	published->beats = { { sizeof(RSChartBeat), 1.0f, 7, 0 }, { sizeof(RSChartBeat), 1.5f, 7, 1 } };
	PluginHost::PublishChart(0, published, {});
	const auto* table = reinterpret_cast<const RSChartV1*>(
		g_observed.host->getInterface(RS_STR(RS_CHART_INTERFACE), RS_CHART_VERSION));

	struct LongerBeat {
		RSChartBeat beat;
		std::int32_t added;
	};
	std::array<LongerBeat, 3> longer{};
	longer.fill({ {}, 99 });
	longer[0].beat.structSize = sizeof(LongerBeat);
	std::uint32_t count = 0;
	EXPECT_EQ(table->beats(nullptr, 0, &longer[0].beat, 3, &count), RSOk);
	EXPECT_TRUE(count == 2 && longer[1].beat.time == 1.5f && longer[1].beat.structSize == sizeof(LongerBeat));
	EXPECT_EQ(longer[1].added, 0) << "a field this host doesn't know reads as zero";
	EXPECT_EQ(longer[2].added, 99) << "an element that isn't filled stays as it was";

	struct ShorterBeat {
		std::uint32_t structSize;
		float time;
	};
	std::array<ShorterBeat, 2> shorter{ { { sizeof(ShorterBeat), 0.0f }, {} } };
	EXPECT_EQ(table->beats(nullptr, 0, reinterpret_cast<RSChartBeat*>(shorter.data()), 1, &count), RSOk);
	EXPECT_TRUE(count == 2 && shorter[0].time == 1.0f && shorter[1].time == 0.0f) << "one asked for, one filled";

	RSChartBeat unset{ 0xCCCCCCCC };
	EXPECT_EQ(table->beats(nullptr, 0, &unset, 1, &count), RSErr) << "a size the plugin never set";
	EXPECT_EQ(table->beats(nullptr, 0, nullptr, 1, &count), RSErr) << "nowhere to put it";
	EXPECT_EQ(table->beats(nullptr, 0, &longer[0].beat, 1, nullptr), RSErr);
	PluginHost::PublishChart(0, nullptr, {});
}

// Two processors that share a `self`, as every C plugin's without state do, are two processors.
TEST_F(PluginHostIsolated, ProcessorsWithoutASelf) {
	g_throwingGuitar.fail = false;
	g_throwingMusic.fail = false;
	g_script = { .enabled = true };
	Pass(GamePhase::Song);

	g_guitarRuns = {};
	std::array<float, 4> guitar{};
	float* channels[] = { guitar.data() };
	AudioInput().PrepareTap(0, { 48000, 1, 4 });
	(void)AudioInput().ProcessTap(0, channels, 1, 4);
	AudioInput().ReleaseTap(0);
	EXPECT_EQ(g_guitarRuns, (std::array<int, 2>{ 1, 1 }));

	g_musicRuns = {};
	std::array<std::int16_t, 4> music{};
	PlaybackBlock block;
	block.sampleRate = 48000;
	block.channelCount = 2;
	block.frames = 2;
	Playback().ProcessMusic(music.data(), SampleFormat::Int16, block);
	EXPECT_EQ(g_musicRuns, (std::array<int, 2>{ 1, 1 }));

	g_script = {};
	Pass(GamePhase::Menu);
}

// The host has already taken back what a mod holds when its OnDisabled runs, so nothing new may be taken there.
TEST_F(PluginHostIsolated, NothingIsTakenWhileLeaving) {
	bool paused = true;
	bool shifted = true;
	bool tapped = true;
	g_script = { .enabled = true };
	g_script.onDisabled = [&](Context& ctx) {
		paused = ctx.PauseSong(true);
		shifted = ctx.ShiftDetection(0, 50);
		tapped = ctx.Tap().Prepare(0, { 0, 48000, 1, 64 }).has_value();
	};
	Pass(GamePhase::Song);
	ASSERT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Active);

	g_script.enabled = false;
	Pass(GamePhase::Song);
	EXPECT_TRUE(!paused && !g_observed.songPaused) << "a song would stay paused";
	EXPECT_TRUE(!shifted && Detection().Shift(0) == 0) << "detection would stay shifted";
	EXPECT_TRUE(!tapped && !AudioInput().TapLive(0)) << "the input would stay taken";

	g_script = {};
	Pass(GamePhase::Menu);
}

// A release on the plugin's own thread waits for the packet being processed. Whoever taps next must not have the input
// closed by it, so the mod isn't off before the release is through.
TEST_F(PluginHostIsolated, AModIsOffOnceItsReleaseIsThrough) {
	RSModsSdk::InputTap tap;
	g_script = { .enabled = true };
	g_script.onTick = [&](Context& ctx) {
		if (!AudioInput().TapLive(0))
			(void)ctx.Tap().Prepare(0, { 0, 48000, 1, 64 });
		tap = ctx.Tap();
	};
	Pass(GamePhase::Song);
	ASSERT_TRUE(AudioInput().TapLive(0));

	std::atomic<bool> processing = false;
	std::atomic<bool> processed = false;
	g_onGuitarPacket = [&] {
		processing = true;
		std::this_thread::sleep_for(std::chrono::milliseconds(150));
		processed = true;
	};
	std::thread audio([&] {
		std::array<float, 4> guitar{};
		float* channels[] = { guitar.data() };
		(void)tap.Process(0, channels, 1, 4);
	});
	while (!processing)
		std::this_thread::yield();
	std::thread releasing([&] { tap.Release(0); });
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	g_script.enabled = false;
	Registry().Tick(GamePhase::Song);
	EXPECT_TRUE(processed) << "the release is still waiting for the packet";

	audio.join();
	releasing.join();
	EXPECT_FALSE(AudioInput().TapLive(0));
	g_onGuitarPacket = nullptr;
	g_script = {};
	Pass(GamePhase::Menu);
}

// The audio thread may still be on its way in with the old format's channels when its input is prepared for another.
TEST_F(PluginHostIsolated, APacketNeverRunsInAnotherFormat) {
	std::atomic<bool> stop = false;
	std::atomic<int> tapped = 0;
	RSModsSdk::InputTap tap;
	std::thread audio;
	g_script = { .enabled = true };
	g_script.onTick = [&](Context& ctx) {
		tap = ctx.Tap();
		audio = std::thread([&] {
			std::array<float, 4> guitar{};
			while (!stop) {
				const auto channels = std::make_unique<float*>(guitar.data());
				(void)tap.Process(0, channels.get(), 1, 4);
				++tapped;
			}
		});
		for (std::uint32_t i = 0; i < 3000 || tapped < 1000; ++i)
			(void)ctx.Tap().Prepare(0, { 0, 48000, 1 + i % 2, 64 });
	};
	Pass(GamePhase::Song);
	stop = true;
	audio.join();

	g_script = {};
	Pass(GamePhase::Menu);
	EXPECT_FALSE(AudioInput().TapLive(0));
}

// Leaves ScriptedMod faulted: the registry doesn't disable a mod that failed to enable.
TEST_F(PluginHostIsolated, ASongPausedByAModThatFailsToEnable) {
	bool paused = false;
	g_script = { .enabled = true };
	g_script.onEnabled = [&](Context& ctx) {
		paused = ctx.PauseSong(true);
		throw std::runtime_error("enabling failed");
	};
	Pass(GamePhase::Song);
	EXPECT_TRUE(paused);
	EXPECT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Faulted);
	EXPECT_FALSE(g_observed.songPaused) << "the song goes on";

	g_script = {};
	Pass(GamePhase::Menu);
}

// 33. Draw calls: a plugin sees them while it is Active, and can hide them or draw a part.
namespace {
	struct DrawnCalls {
		std::vector<Framework::DrawCall> calls;
		std::vector<Framework::DrawPath> paths;
	} g_drawn;

	long RecordDraw(IDirect3DDevice9*, Framework::DrawPath path, const Framework::DrawCall& call) {
		g_drawn.calls.push_back(call);
		g_drawn.paths.push_back(path);
		return 0;
	}

	// What `owner`'s interceptor answers to one draw, called from `returnAddress`.
	std::optional<Framework::DrawOutcome> AskForDraw(Framework::DrawPath path, std::uintptr_t returnAddress = 0,
		std::string_view owner = "ObjectsMod") {
		const Mesh mesh;
		const ThiccMesh thicc;
		Framework::DrawContext draw(reinterpret_cast<IDirect3DDevice9*>(0x1000), mesh, thicc, path, true);
		draw.call.startIndex = 30;
		draw.call.primitiveCount = 10;
		draw.call.stream0Stride = 32;
		draw.call.returnAddress = reinterpret_cast<const void*>(returnAddress);

		const auto active = Framework::Draw().ActiveSnapshot(path);
		for (const auto& entry : *active) {
			if (entry.ownerId == owner)
				return Framework::Draw().Intercept(entry, draw).outcome;
		}
		return std::nullopt;
	}
}

TEST_F(PluginHostIsolated, DrawCalls) {
	using Framework::DrawOutcome;
	using Framework::DrawPath;
	EXPECT_TRUE(g_objects.intercepts && !g_objects.interceptsUnknownPath);
	EXPECT_FALSE(AskForDraw(DrawPath::Indexed)) << "nothing runs while the mod is off";

	g_objects.enabled = true;
	Pass(GamePhase::Menu);
	EXPECT_EQ(AskForDraw(DrawPath::Indexed), DrawOutcome::Pass);
	EXPECT_FALSE(AskForDraw(DrawPath::IndexedUP)) << "a path it didn't ask for";

	RSDrawCall seen{};
	RSDrawContext from{};
	void* device = nullptr;
	g_objects.onDraw = [&](const RSModsSdk::GameDraw& draw) {
		seen = draw.Call();
		from = draw.Context();
		device = draw.Device();
		return RSDrawShow;
	};
	EXPECT_EQ(AskForDraw(DrawPath::PrimitiveUP, kImageBase + 0x10), DrawOutcome::Show);
	EXPECT_TRUE(from.path == RSDrawPrimitiveUP && from.inSong == 1 && seen.primitiveCount == 10);
	EXPECT_TRUE(seen.vertexStride == 32 && from.stream0Stride == 0) << "the stride is the call's own";
	EXPECT_EQ(from.caller, kImageBase + 0x10) << "an address as a disassembler shows it";
	EXPECT_EQ(device, reinterpret_cast<void*>(0x1000));
	AskForDraw(DrawPath::Indexed, 0x10);
	EXPECT_EQ(from.caller, 0u) << "from outside the game";
	EXPECT_TRUE(seen.startIndex == 30 && seen.startVertex == 0);
	EXPECT_TRUE(seen.vertexStride == 0 && from.stream0Stride == 32) << "the stride is the bound buffer's";
	AskForDraw(DrawPath::Primitive);
	EXPECT_TRUE(from.path == RSDrawPrimitive && seen.startIndex == 0 && seen.startVertex == 30);

	ProvideImage(GameVersion::Build::LearnAndPlayDec2024);
	AskForDraw(DrawPath::Indexed, kImageBase + 0x10);
	EXPECT_EQ(from.caller, 0x10u) << "an RVA on Learn & Play";
	ProvideImage(GameVersion::Build::September2022);

	const auto* table = TableOf<RSDrawV1>(RS_DRAW_INTERFACE);
	Framework::DrawContext::SetOriginalDraw(&RecordDraw);
	EXPECT_EQ(table->draw(nullptr), RSErr) << "outside an interceptor";
	g_objects.onDraw = [](const RSModsSdk::GameDraw& draw) {
		RSDrawCall part = draw.Call();
		part.startIndex += 6;
		part.primitiveCount = 4;
		return draw.Draw() && draw.Draw(part) ? RSDrawHide : RSDrawPass;
	};
	EXPECT_EQ(AskForDraw(DrawPath::Indexed), DrawOutcome::Hide);
	ASSERT_EQ(g_drawn.calls.size(), 2u);
	EXPECT_TRUE(g_drawn.paths[1] == DrawPath::Indexed && g_drawn.calls[0].startIndex == 30 && g_drawn.calls[0].primitiveCount == 10);
	EXPECT_TRUE(g_drawn.calls[1].startIndex == 36 && g_drawn.calls[1].primitiveCount == 4);

	g_objects.onDraw = [](const RSModsSdk::GameDraw& draw) {
		RSDrawCall part = draw.Call();
		part.startVertex += 3;
		return draw.Draw(part) ? RSDrawHide : RSDrawPass;
	};
	AskForDraw(DrawPath::Primitive);
	ASSERT_EQ(g_drawn.calls.size(), 3u);
	EXPECT_TRUE(g_drawn.paths[2] == DrawPath::Primitive && g_drawn.calls[2].startIndex == 33) << "from another vertex";

	// A plugin with older headers, whose struct ends before startIndex.
	g_objects.onDraw = [&](const RSModsSdk::GameDraw& draw) {
		RSDrawCall older = draw.Call();
		older.structSize = offsetof(RSDrawCall, startIndex);
		older.primitiveCount = 4;
		older.startIndex = 99;
		draw.Draw(older);
		return RSDrawHide;
	};
	AskForDraw(DrawPath::Indexed);
	ASSERT_EQ(g_drawn.calls.size(), 4u);
	EXPECT_TRUE(g_drawn.calls[3].primitiveCount == 4 && g_drawn.calls[3].startIndex == 30);
	Framework::DrawContext::SetOriginalDraw(nullptr);

	g_objects.onDraw = nullptr;
	g_objects.enabled = false;
	Pass(GamePhase::Menu);
	EXPECT_FALSE(AskForDraw(DrawPath::Indexed));
}

// 34. A draw interceptor that throws costs its own mod only.
TEST_F(PluginHostIsolated, AFailingDrawInterceptor) {
	g_objects.enabled = true;
	Pass(GamePhase::Menu);
	g_objects.onDraw = [](const RSModsSdk::GameDraw&) -> RSDrawOutcome { throw std::runtime_error("drawing failed"); };
	EXPECT_EQ(AskForDraw(Framework::DrawPath::Indexed), Framework::DrawOutcome::Pass) << "the game's draw goes on";
	EXPECT_FALSE(AskForDraw(Framework::DrawPath::Indexed)) << "and isn't asked about again";

	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("ObjectsMod"), ModStatusKind::Faulted);
	g_objects.onDraw = nullptr;
	g_objects.enabled = false;
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
}

// Makes ScriptedMod initialize again, with `step` besides.
namespace {
	void RetryScriptedMod(Script::Step step) {
		g_script = { .enabled = true };
		g_script.onTick = [](Context&) { throw std::runtime_error("retry me"); };
		Pass(GamePhase::Menu);
		ASSERT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Faulted);

		g_script = { .enabled = true, .onInitialize = std::move(step) };
		Registry().RequestRetryFaulted();
		Pass(GamePhase::Menu);
		ASSERT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Active);
	}

	bool ShowsOverlay(std::string_view id) {
		return std::ranges::any_of(Menus().GetEntries(), [&](const MenuEntry& entry) { return entry.id == id; });
	}
}

// The registry publishes who is Active as a tick ends. Nothing of a mod may start between its OnDisabled and that.
TEST_F(PluginHostIsolated, NoCallbackStartsOnceItsModIsOff) {
	RetryScriptedMod([](Context& ctx) {
		RSMenuDesc overlay{};
		overlay.structSize = sizeof(overlay);
		overlay.id = RS_STR("ScriptedOverlay");
		overlay.draw = [](void*) { return RSOk; };
		TableOf<RSImGuiV1>(RS_IMGUI_INTERFACE)->registerOverlay(ctx.Raw(), &overlay);
	});
	g_objects.enabled = true;
	Pass(GamePhase::Song);
	ASSERT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Active);
	ASSERT_TRUE(AskForDraw(Framework::DrawPath::Indexed));
	ASSERT_TRUE(ShowsOverlay("ScriptedOverlay"));

	const auto playMusic = [] {
		std::array<std::int16_t, 4> music{};
		PlaybackBlock block;
		block.sampleRate = 48000;
		block.channelCount = 2;
		block.frames = 2;
		g_musicRuns = {};
		Playback().ProcessMusic(music.data(), SampleFormat::Int16, block);
	};
	const auto playGuitar = [] {
		std::array<float, 4> guitar{};
		float* channels[] = { guitar.data() };
		g_guitarActive = false;
		(void)AudioInput().ProcessTap(0, channels, 1, 4);
	};
	AudioInput().PrepareTap(0, { 48000, 1, 4 });
	playMusic();
	playGuitar();
	ASSERT_TRUE(g_musicRuns[0] == 1 && g_guitarActive);

	// ObjectsMod is disabled first, so its interceptor is off in here too.
	bool disabled = false;
	g_script.onDisabled = [&](Context&) {
		disabled = true;
		playMusic();
		EXPECT_EQ(g_musicRuns, (std::array<int, 2>{ 0, 0 }));
		playGuitar();
		EXPECT_FALSE(g_guitarActive);
		EXPECT_FALSE(AskForDraw(Framework::DrawPath::Indexed));
		EXPECT_FALSE(ShowsOverlay("ScriptedOverlay"));
	};
	g_script.enabled = false;
	g_objects.enabled = false;
	Pass(GamePhase::Song);
	EXPECT_TRUE(disabled);

	AudioInput().ReleaseTap(0);
	g_script = {};
	Pass(GamePhase::Menu);
}

// Records what it is told about its mod.
namespace {
	class Fader final : public RSModsSdk::PlaybackProcessor {
	public:
		bool ProcessMusic(const RSPlaybackBlock& block, float* const*) noexcept override {
			active = block.active != 0;
			return false;
		}

		std::uint32_t FadeOutMs() const noexcept override { return 5000; }

		std::optional<bool> active;
	} g_fader;

	std::optional<bool> FaderActiveInMusic() {
		std::array<std::int16_t, 4> music{};
		PlaybackBlock block;
		block.sampleRate = 48000;
		block.channelCount = 2;
		block.frames = 2;
		g_fader.active.reset();
		Playback().ProcessMusic(music.data(), SampleFormat::Int16, block);
		return g_fader.active;
	}
}

TEST_F(PluginHostIsolated, AProcessorFadesOutAfterItsMod) {
	RSResult tooLong = RSOk;
	RetryScriptedMod([&](Context& ctx) {
		ASSERT_TRUE(ctx.AddProcessor(g_fader));
		RSPlaybackProcessor slow = kMusicCounter<0>;
		slow.fadeOutMs = 5001;
		tooLong = ctx.Host().playback->addProcessor(ctx.Raw(), &slow, nullptr);
	});
	EXPECT_EQ(tooLong, RSErr);
	EXPECT_EQ(FaderActiveInMusic(), true);

	std::optional<bool> whileDisabled;
	g_script = { .onDisabled = [&](Context&) { whileDisabled = FaderActiveInMusic(); } };
	Pass(GamePhase::Menu);
	EXPECT_EQ(whileDisabled, false);
	EXPECT_EQ(FaderActiveInMusic(), false) << "it goes on after the tick too";

	g_script = { .enabled = true };
	Pass(GamePhase::Menu);
	EXPECT_EQ(FaderActiveInMusic(), true);

	g_script.onTick = [](Context&) { throw std::runtime_error("tick failed"); };
	Pass(GamePhase::Menu);
	ASSERT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Faulted);
	EXPECT_EQ(FaderActiveInMusic(), std::nullopt) << "a faulted mod no longer runs, and a retry initializes it again";

	g_script = {};
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
}

// The input chain is fixed once a tap has prepared, so a processor added after that would never run.
TEST_F(PluginHostIsolated, AProcessorAddedTooLateIsRefused) {
	RSResult again = RSErr;
	RSResult late = RSOk;
	RetryScriptedMod([&](Context& ctx) {
		const RSAudioV1* audio = ctx.Host().audio;
		again = audio->addProcessor(ctx.Raw(), &kGuitarCounter<0>, nullptr, 0);
		late = audio->addProcessor(ctx.Raw(), &kGuitarCounter<0>, &late, 0);
	});
	EXPECT_EQ(again, RSOk) << "one that is already in the chain stays";
	EXPECT_EQ(late, RSErr);

	g_script = {};
	Pass(GamePhase::Menu);
}

// A plugin mustn't let an exception out, but one that does may not leave `draw` with a draw that is over.
TEST_F(PluginHostIsolated, ADrawEndsWithAnException) {
	RetryScriptedMod([](Context& ctx) {
		const RSDrawFn thrower = [](void*, void*, const RSDrawCall*, const RSDrawContext*) -> RSDrawOutcome {
			throw std::runtime_error("out of the plugin");
		};
		ctx.Host().draw->intercept(ctx.Raw(), RSDrawIndexed, 0, thrower, nullptr);
	});
	Framework::DrawContext::SetOriginalDraw(&RecordDraw);
	EXPECT_EQ(AskForDraw(Framework::DrawPath::Indexed, 0, "ScriptedMod"), Framework::DrawOutcome::Pass);
	EXPECT_EQ(TableOf<RSDrawV1>(RS_DRAW_INTERFACE)->draw(nullptr), RSErr);
	Framework::DrawContext::SetOriginalDraw(nullptr);

	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Faulted);
	g_script = {};
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
}

// Runs `step` over and over on a thread of its own until it goes.
namespace {
	class GameThread {
	public:
		explicit GameThread(std::function<void()> step)
			: thread_([this, step = std::move(step)] {
				while (!stop_) {
					step();
					++rounds_;
				}
			}) {}

		~GameThread() {
			stop_ = true;
			thread_.join();
		}

		int Rounds() const { return rounds_; }

	private:
		std::atomic<bool> stop_ = false;
		std::atomic<int> rounds_ = 0;
		std::thread thread_;
	};

	// Calls everything ScriptedMod draws with, as a frame of the game does.
	void RenderFrame(int& frame) {
		constexpr std::array paths{ Framework::DrawPath::Indexed, Framework::DrawPath::Primitive };
		(void)AskForDraw(paths[static_cast<std::size_t>(++frame % 2)], 0, "ScriptedMod");
		for (const MenuEntry& entry : Menus().GetEntries()) {
			if (entry.id == "ScriptedOverlay")
				entry.drawFn();
		}
		(void)Hud().SnapshotVisible();
		(void)Registry().StatusSnapshot();
	}

	// What ScriptedMod's callbacks on the game's threads share with the test. Each fails once `failing` is its own.
	enum class Failing { Nothing, Hook, Draw, Devices };
	constexpr std::array kFailures{ Failing::Hook, Failing::Draw, Failing::Devices };
	std::atomic<Failing> g_failing = Failing::Nothing;

	bool TakesTheFailure(Failing kind) {
		return g_failing.compare_exchange_strong(kind, Failing::Nothing);
	}
}

// Every thread of the game's that reaches plugins keeps going while a mod is switched, fails on each of them and is
// retried. -fsanitize=thread then checks what those threads share with MainThread.
TEST_F(PluginHostIsolated, AModComesAndGoesWhileTheGameRuns) {
	RetryScriptedMod([](Context& ctx) {
		RSMenuDesc overlay{};
		overlay.structSize = sizeof(overlay);
		overlay.id = RS_STR("ScriptedOverlay");
		overlay.draw = [](void*) { return RSOk; };
		TableOf<RSImGuiV1>(RS_IMGUI_INTERFACE)->registerOverlay(ctx.Raw(), &overlay);
		ctx.InterceptDraws(RSDrawIndexed | RSDrawPrimitive, 0, [](const RSModsSdk::GameDraw&) {
			return TakesTheFailure(Failing::Draw) ? RSDrawFailed : RSDrawHide;
		});
	});
	g_script.onEnabled = [](Context& ctx) {
		const RSHookCallback reached = [](void*, RSHookRegisters*) -> RSHookNext {
			return TakesTheFailure(Failing::Hook) ? RSHookFailed : RSHookRun;
		};
		ctx.PlaceHooks({ .name = "threads", .september2022 = {
			{ .address = kImageBase + 0xD0, .expected = "CC CC CC CC CC", .run = { reached, nullptr } },
		} });
		ctx.ReplaceSoundDevices([](IMMDeviceEnumerator* windows) -> IMMDeviceEnumerator* {
			return TakesTheFailure(Failing::Devices) ? throw std::runtime_error("no device") : windows;
		});
	};
	g_script.onTick = [size = 0.0f](Context& ctx) mutable {
		ctx.ChangeObjects("Number1", RSObjectSize, { size += 1.0f });
		(void)ctx.Objects("Number1");
		ctx.FadeScreen(RSScreenSaturation, { 0 }, 0, 0, 0);
	};
	g_objects.available = true;
	g_script.enabled = false;
	Pass(GamePhase::Song);
	g_script.enabled = true;
	Pass(GamePhase::Song);
	HookPoint& point = *g_points.back();
	ASSERT_NE(point.binding.load(), nullptr);
	AudioInput().PrepareTap(0, { 48000, 1, 4 });

	int frame = 0;
	PlaybackBlock block;
	block.sampleRate = 48000;
	block.channelCount = 2;
	block.frames = 2;
	std::array<std::int16_t, 4> music{};
	std::array<std::int16_t, 4> mix{};
	std::array<float, 4> guitar{};
	OneObject object;
	RecordingScreen screen;
	std::list<GameThread> threads;
	threads.emplace_back([&] { Playback().ProcessMusic(music.data(), SampleFormat::Int16, block); });
	threads.emplace_back([&] { Playback().ProcessMix(mix.data(), SampleFormat::Int16, block); });
	threads.emplace_back([&] {
		float* channels[] = { guitar.data() };
		(void)AudioInput().ProcessTap(0, channels, 1, 4);
	});
	threads.emplace_back([&] { RenderFrame(frame); });
	threads.emplace_back([&] {
		object.Frame();
		Screen().Apply(screen);
	});
	threads.emplace_back([&] {
		HookFrame registers{};
		RunHook(point, registers, [](HookBinding& binding, RSHookRegisters& read) { return binding.callback(binding.user, &read); });
	});
	threads.emplace_back([] { (void)PluginHost::DevicesInPlaceOf(reinterpret_cast<IMMDeviceEnumerator*>(0x1000)); });
	const auto everyThreadRan = [&] {
		return std::ranges::all_of(threads, [](const GameThread& thread) { return thread.Rounds() >= 200; });
	};

	int faults = 0;
	for (int pass = 0; pass < 200 || faults < 5 || !everyThreadRan(); ++pass) {
		g_script.enabled = pass % 5 != 0;
		if (pass % 4 == 0)
			g_failing = kFailures[static_cast<std::size_t>(pass / 4) % kFailures.size()];

		Pass(pass % 7 == 0 ? GamePhase::Menu : GamePhase::Song);
		if (StatusOf("ScriptedMod") == ModStatusKind::Faulted) {
			++faults;
			Registry().RequestRetryFaulted();
		}
	}
	g_script.enabled = false;
	Pass(GamePhase::Song);
	threads.clear();

	EXPECT_EQ(point.binding.load(), nullptr);
	object.Frame();
	EXPECT_EQ(object.size, ObjectValue{ 2 }) << "the game's own size again";
	EXPECT_FALSE(screen.started.empty());

	g_failing = Failing::Nothing;
	g_script = {};
	g_objects.available = false;
	Registry().RequestRetryFaulted();
	Pass(GamePhase::Menu);
	EXPECT_EQ(StatusOf("ScriptedMod"), ModStatusKind::Disabled);
}

// 35. Last, since it leaves ObjectsMod faulted: the registry doesn't disable a mod that failed to enable.
TEST_F(PluginHostIsolated, AFeatureHeldByAModThatFailsToEnable) {
	g_objects.failOnEnabled = true;
	g_objects.enabled = true;
	Registry().Tick(GamePhase::Menu);
	EXPECT_TRUE(g_objects.heldBeforeFailing);
	EXPECT_EQ(StatusOf("ObjectsMod"), ModStatusKind::Faulted);
	EXPECT_FALSE(SettingValues().HeldAs("HostLyrics"));
}
