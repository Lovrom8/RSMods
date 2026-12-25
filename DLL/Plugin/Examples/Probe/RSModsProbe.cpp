// A plugin that uses every interface once and says what worked, so one session in the game checks a release's whole
// plugin ABI. It is also the SDK's example. README.md beside it says how to build and run it.
#include "../../include/RSModsSdkMain.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "ProbeReport.hpp"
#include "ProbeSong.hpp"
#include "ProbeWindow.hpp"

namespace {
	using Probe::Check;
	using Probe::State;
	using RSModsSdk::Context;
	using RSModsSdk::MemoryReader;
	using RSModsSdk::SettingDef;

	constexpr std::string_view kSection = "Plugin.RSModsProbe";
	constexpr std::string_view kEnabled = "RSModsProbeEnabled";
	constexpr std::string_view kKey = "RSModsProbeKey";
	constexpr std::string_view kRuns = "RSModsProbeRuns";
	constexpr std::string_view kSongTests = "RSModsProbeSongTests";
	// One of RSMods' own that shows nothing in the moment it is held.
	constexpr std::string_view kHeldFeature = "FpsCounterUptime";

	// Shared with DetectionMod, which is a mod of its own because of the claim it needs. MainThread only.
	Probe::Report g_report;
	int g_wantedCents = 0;
	// Read on the audio thread.
	std::atomic<bool> g_quietGuitar{ false };
	// Between ProbeMod, which counts on, and CrashMod.
	std::atomic<bool> g_crashNow{ false };
	std::atomic<std::uint32_t> g_crashes{ 0 };
	bool g_crashModWentOff = false;

	// --- The game's code ---

	// The jump in the check for two Real Tone Cables, which only runs when the game looks at its inputs. The test before
	// it is kept, so for the one tick the patch is in, the game skips a warning at most.
	constexpr std::uint32_t kPatchSeptember2022 = 0x007C0C64;
	constexpr std::uint32_t kPatchLearnAndPlay = 0x003C1A34;
	constexpr std::array<std::uint8_t, 4> kPatchOriginal{ 0x84, 0xC0, 0x74, 0x6B };
	constexpr std::array<std::uint8_t, 4> kPatchReplacement{ 0x84, 0xC0, 0x90, 0x90 };

	// Tells the position in one of the interface's files: mov ecx,[ecx+8]; mov eax,[ecx]. The game calls it whenever it
	// loads a menu.
	constexpr std::uint32_t kHookSeptember2022 = 0x00C30500;
	constexpr std::uint32_t kHookLearnAndPlay = 0x0082F990;
	constexpr std::string_view kHookBytes = "8B 49 08 8B 01";

	bool PatchSiteHolds(const MemoryReader& memory, const std::array<std::uint8_t, 4>& bytes) {
		const auto address = memory.Locate(kPatchSeptember2022, kPatchLearnAndPlay);
		return address && memory.Read<std::array<std::uint8_t, 4>>(*address) == bytes;
	}

	// The global that points at the game's session service.
	constexpr std::uint32_t kSessionSeptember2022 = 0x0135F54C;
	constexpr std::uint32_t kSessionLearnAndPlay = 0x00F6054C;

	// From the service to the session, the song that is playing in it, and its clock. Nullopt outside a song.
	std::optional<float> SongClock(const MemoryReader& memory) {
		const auto service = memory.Locate(kSessionSeptember2022, kSessionLearnAndPlay);
		const auto clock = service ? memory.Follow(*service, { 0x10, 0x50, 0x3B4 }) : std::nullopt;
		return clock ? memory.Read<float>(*clock) : std::nullopt;
	}

	// --- Sound ---

	// Counts what it hears. It only changes the guitar, while that has to be quiet.
	class Listener final : public RSModsSdk::PlaybackProcessor, public RSModsSdk::InputProcessor {
	public:
		std::atomic<std::uint32_t> musicBlocks{ 0 };
		std::atomic<std::uint32_t> mixBlocks{ 0 };
		std::atomic<std::uint32_t> inputBlocks{ 0 };

		bool ProcessMusic(const RSPlaybackBlock&, float* const*) override {
			++musicBlocks;
			return false;
		}

		bool ProcessMix(const RSPlaybackBlock&, float* const*) override {
			++mixBlocks;
			return false;
		}

		bool Process(std::uint32_t, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
			bool active) override {
			++inputBlocks;
			if (!active || !g_quietGuitar)
				return false;

			for (std::uint32_t channel = 0; channel < channelCount; ++channel)
				std::fill_n(channels[channel], frames, 0.0f);
			return true;
		}
	};

	// --- What it does to a song ---

	constexpr std::string_view kFretNumbers = "MeshGuitarNumber*";
	constexpr float kSeekBack = 5.0f;

	// Runs once, in the first Learn a Song song, at these seconds of play.
	class SongTests {
	public:
		void Restart() {
			playing_ = 0.0;
			next_ = 0;
			lastTick_ = std::chrono::steady_clock::now();
		}

		void Tick(Context& ctx, bool pausedByPlayer) {
			const auto now = std::chrono::steady_clock::now();
			const std::chrono::duration<double> passed = now - std::exchange(lastTick_, now);
			if (!pausedByPlayer)
				playing_ += passed.count();

			if (next_ < kSteps.size() && playing_ >= kSteps[next_].at) {
				(this->*kSteps[next_].run)(ctx);
				++next_;
			}
		}

	private:
		struct Step {
			double at;
			void (SongTests::*run)(Context& ctx);
		};

		std::chrono::steady_clock::time_point lastTick_;
		double playing_ = 0.0;
		std::size_t next_ = 0;
		bool objectsChanged_ = false;
		bool pauseAccepted_ = false;
		float pausedAt_ = 0.0f;
		float soughtFrom_ = 0.0f;

		static const std::array<Step, 13> kSteps;

		// The first call only asks the game for its objects, and two seconds without one end the answers.
		void AskForObjects(Context& ctx) {
			(void)ctx.Objects(kFretNumbers);
		}

		void GrowObjects(Context& ctx) {
			objectsChanged_ = ctx.ChangeObjects(kFretNumbers, RSObjectSize, { 2 });
		}

		void RestoreObjects(Context& ctx) {
			const auto objects = ctx.Objects(kFretNumbers);
			ctx.RestoreObjects(kFretNumbers);

			const std::size_t listed = objects ? objects->size() : 0;
			g_report.Settle(Check::Objects, objectsChanged_ && listed > 0,
				std::string(objectsChanged_ ? "changed, " : "refused, ") + std::to_string(listed) + " listed");
		}

		void Fade(Context& ctx) {
			g_report.Settle(Check::Fade, ctx.FadeScreen(RSScreenSaturation, { 0 }, 1, 1, 1));
		}

		void Pause(Context& ctx) {
			pauseAccepted_ = ctx.PauseSong(true);
			pausedAt_ = ctx.SongTime().value_or(-1.0f);
		}

		void Resume(Context& ctx) {
			const float now = ctx.SongTime().value_or(-1.0f);
			const bool resumed = ctx.PauseSong(false);

			const bool stoodStill = pausedAt_ >= 0.0f && std::abs(now - pausedAt_) < 0.3f;
			g_report.Settle(Check::Pause, pauseAccepted_ && resumed && stoodStill,
				"from " + std::to_string(pausedAt_) + " to " + std::to_string(now) + " s");
		}

		void Seek(Context& ctx) {
			soughtFrom_ = ctx.SongTime().value_or(0.0f);
			if (!ctx.SeekSong(soughtFrom_ - kSeekBack))
				g_report.Settle(Check::Seek, State::Failed, "refused");
		}

		// A second later, so a jump back of five has to show.
		void CheckSeek(Context& ctx) {
			const float now = ctx.SongTime().value_or(soughtFrom_);
			g_report.Settle(Check::Seek, now < soughtFrom_ - 1.0f,
				"from " + std::to_string(soughtFrom_) + " to " + std::to_string(now) + " s");
		}

		void Shift(Context&) { g_wantedCents = 100; }

		void CheckShift(Context&) {
			// DetectionMod has settled it by now, unless it never got to run or the host had no reference for it.
			g_report.Settle(Check::Detection, State::Skipped,
				"no reference read; no guitar is connected, or another mod controls the tuning");
			g_wantedCents = 0;
		}

		void QuietGuitar(Context&) { g_quietGuitar = true; }
		void GuitarBack(Context&) { g_quietGuitar = false; }

		void Finish(Context& ctx) {
			ctx.Log("The song tests are over; press the probe's key to answer its questions");
		}
	};

	const std::array<SongTests::Step, 13> SongTests::kSteps{ {
		{ 9, &SongTests::GrowObjects },
		{ 11, &SongTests::AskForObjects },
		{ 12, &SongTests::RestoreObjects },
		{ 13, &SongTests::Fade },
		{ 18, &SongTests::Pause },
		{ 19, &SongTests::Resume },
		{ 22, &SongTests::Seek },
		{ 23, &SongTests::CheckSeek },
		{ 25, &SongTests::Shift },
		{ 27, &SongTests::CheckShift },
		{ 28, &SongTests::QuietGuitar },
		{ 31, &SongTests::GuitarBack },
		{ 32, &SongTests::Finish },
	} };

	// --- The mods ---

	class ProbeMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "RSModsProbe"; }

		RSModsSdk::SettingDefs Settings() const override {
			return {
				SettingDef::Toggle(kEnabled, "Plugin Probe").Default("on").Ini(kSection, "Enabled")
					.Hint("Uses every plugin interface once and reports what worked."),
				SettingDef::KeyBind(kKey, "Show or hide the probe", "VK_F8").Ini(kSection, "Key"),
				SettingDef::Toggle(kSongTests, "Test in a song").Default("on").Ini(kSection, "SongTests")
					.Hint("In the first Learn a Song song it resizes things, fades the picture, pauses, jumps back and mutes the guitar."),
				SettingDef::Numeric(kRuns, "Times it has run").Range(0, 1000000).Default("0").Ini(kSection, "Runs"),
			};
		}

		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn(kEnabled); }

		void OnInitialize(Context& ctx) override {
			ctx.Log("The probe is initialized");
			ctx.Log("This line tests a warning; nothing is wrong", RSLogWarning);

			CheckSettings(ctx);
			CheckFolder(ctx);

			window_.Register(ctx);
			if (!ctx.BindKey(kKey, [this](Context&) { OnKey(); }))
				g_report.Settle(Check::Key, State::Failed, "the binding was refused");
			if (!ctx.OnNoteJudged([this](Context&, const RSNoteJudged& note) { OnNote(note); }))
				g_report.Settle(Check::Notes, State::Failed, "the listener was refused");

			const auto onDraw = [this](const RSModsSdk::GameDraw& draw) { return OnDraw(draw); };
			if (!ctx.InterceptDraws(RSDrawIndexed | RSDrawPrimitive, 100, onDraw))
				g_report.Settle(Check::Draw, State::Failed, "the interceptor was refused");

			if (!ctx.AddProcessor(static_cast<RSModsSdk::PlaybackProcessor&>(listener_))) {
				g_report.Settle(Check::Music, State::Failed, "the processor was refused");
				g_report.Settle(Check::Mix, State::Failed, "the processor was refused");
			}
			if (!ctx.AddProcessor(static_cast<RSModsSdk::InputProcessor&>(listener_)))
				g_report.Settle(Check::GuitarInput, State::Failed, "the processor was refused");
		}

		void OnSettingsChanged(Context& ctx) override {
			if (savedRuns_ > 0 && ctx.Int(kRuns) == savedRuns_)
				g_report.Settle(Check::SettingSave, State::Passed, "run " + std::to_string(savedRuns_));
		}

		void OnMainMenu(Context&) override {
			g_report.Settle(Check::MainMenu, true);
			if (devicesAsked_ == 0)
				g_report.Settle(Check::Devices, State::Failed, "not asked, or before the probe was switched on");
		}

		void OnEnabled(Context& ctx) override {
			CheckFeatures(ctx);
			CheckShared(ctx);
			WatchDevices(ctx);
			if (ctx.Build() == RSBuildUnknown) {
				g_report.Settle(Check::Patch, State::Skipped, "an unknown game build");
				g_report.Settle(Check::Hook, State::Skipped, "an unknown game build");
				g_report.Settle(Check::Memory, State::Skipped, "an unknown game build");
				return;
			}

			CheckMemory(ctx);
			ApplyPatch(ctx);
			PlaceHook(ctx);
		}

		void OnTick(Context& ctx) override {
			if (!saveAsked_)
				SaveRuns(ctx);
			if (patched_)
				RevertPatch(ctx);

			CheckCounters();
			CheckAudioCrash(ctx);
			CheckGame(ctx);
			CheckThreads(ctx);
			CheckHeardNote(ctx);
			ShowProgress(ctx);
			if (g_report.Settled() != written_)
				WriteReport(ctx);
		}

		void OnSongEnter(Context&) override {
			window_.SetOpen(false);
			songTests_.Restart();
			shownCheck_.Restart();
			chordCheck_.Restart();
		}

		void OnSongTick(Context& ctx) override {
			ctx.RequestFastTick();
			CheckSong(ctx);

			const auto state = ctx.State();
			const bool testable = state && state->mode == RSModeLearnASong && !state->multiplayer;
			if (testable) {
				CheckPointerChain(ctx);
				CheckChart(ctx);
				shownCheck_.Tick(ctx);
				chordCheck_.Tick(ctx, shownCheck_.Notes(), g_report);
			}
			if (testable && ctx.IsOn(kSongTests))
				songTests_.Tick(ctx, state->paused);
		}

		void OnSongExit(Context&) override {
			g_wantedCents = 0;
			g_quietGuitar = false;
			window_.SetOpen(true);
		}

	private:
		Probe::Window window_{ g_report };
		Listener listener_;
		SongTests songTests_;
		Probe::ShownCheck shownCheck_;
		Probe::ChordCheck chordCheck_;
		std::uint32_t mixBlocksAtCrash_ = 0;
		std::atomic<std::uint32_t> hookCalls_{ 0 };
		std::chrono::steady_clock::time_point enabledAt_;
		// Each of these pairs is written on a thread of the game's, the one that says it is there last.
		std::atomic<float> devicesAskedAfter_{ 0.0f };
		std::atomic<std::uint32_t> devicesAsked_{ 0 };
		std::atomic<bool> repeatWorked_{ false };
		std::atomic<bool> repeated_{ false };
		std::filesystem::path reportFile_;
		std::size_t written_ = 0;
		Probe::Results logged_;
		int savedRuns_ = 0;
		bool saveAsked_ = false;
		bool patched_ = false;

		void OnKey() {
			g_report.Settle(Check::Key, State::Passed);
			window_.Toggle();
		}

		void OnNote(const RSNoteJudged& note) {
			const std::string judged = note.hit ? "a hit at " : "a miss at ";
			g_report.Settle(Check::Notes, State::Passed, judged + std::to_string(note.noteTime) + " s");
			if (note.player == 0) {
				shownCheck_.OnNote(note, g_report);
				chordCheck_.OnNote(note);
			}
		}

		// Any game thread.
		RSHookNext CountCall(RSHookRegisters&) noexcept {
			++hookCalls_;
			return RSHookRun;
		}

		void CheckSettings(Context& ctx) {
			const bool number = ctx.Value(kRuns) == std::to_string(ctx.Int(kRuns));
			const bool key = !ctx.Value(kKey).empty();
			g_report.Settle(Check::Settings, number && key, "runs " + ctx.Value(kRuns) + ", key " + ctx.Value(kKey));
		}

		void CheckFolder(Context& ctx) {
			const std::filesystem::path folder = ctx.Folder();
			if (!folder.empty())
				reportFile_ = folder / "report.txt";

			const bool writable = !reportFile_.empty() && std::ofstream(reportFile_).good();
			g_report.Settle(Check::Folder, writable, writable ? "" : "can't write there");
		}

		void SaveRuns(Context& ctx) {
			saveAsked_ = true;
			savedRuns_ = ctx.Int(kRuns) + 1;
			if (!ctx.Saver().Save(kRuns, std::to_string(savedRuns_)))
				g_report.Settle(Check::SettingSave, State::Failed, "refused");
		}

		void CheckFeatures(Context& ctx) {
			const bool before = ctx.IsOn(kHeldFeature);
			const bool held = ctx.HoldFeature(kHeldFeature, !before) && ctx.IsOn(kHeldFeature) != before;
			const bool released = ctx.ReleaseFeature(kHeldFeature) && ctx.IsOn(kHeldFeature) == before;
			g_report.Settle(Check::Features, held && released, std::string(held ? "" : "not held, ")
				+ (released ? "released" : "not released"));
		}

		void CheckShared(Context& ctx) {
			const bool published = ctx.Publish("answer", 42.5);
			const bool readBack = ctx.Published(Id(), "answer") == 42.5;
			g_report.Settle(Check::Shared, published && readBack, published ? "" : "refused");
		}

		// Leaves the game its own devices. When it asks shows whether a plugin that replaces them would be in time.
		void WatchDevices(Context& ctx) {
			enabledAt_ = std::chrono::steady_clock::now();
			const bool watching = ctx.ReplaceSoundDevices([this](IMMDeviceEnumerator*) -> IMMDeviceEnumerator* {
				if (devicesAsked_ == 0)
					devicesAskedAfter_ = std::chrono::duration<float>(std::chrono::steady_clock::now() - enabledAt_).count();
				++devicesAsked_;
				return nullptr;
			});
			if (!watching)
				g_report.Settle(Check::Devices, State::Failed, "refused");
		}

		// Render thread. Repeats one draw that comes from the game's code; everything else is drawn as it was.
		RSDrawOutcome OnDraw(const RSModsSdk::GameDraw& draw) {
			if (repeated_ || draw.Context().caller == 0)
				return RSDrawPass;

			const bool worked = draw.Draw();
			repeatWorked_ = worked;
			repeated_ = true;
			return worked ? RSDrawHide : RSDrawPass;
		}

		void CheckMemory(Context& ctx) {
			// Windows never puts anything in the first 64 KB.
			constexpr std::uint32_t kNothingThere = 0x1000;
			const auto hooked = ctx.Memory().Locate(kHookSeptember2022, kHookLearnAndPlay);
			const bool readable = hooked && ctx.Memory().Read<std::uint32_t>(*hooked);
			const bool refused = !ctx.Memory().Read<std::uint32_t>(kNothingThere);
			g_report.Settle(Check::Memory, readable && refused, std::string(readable ? "" : "the game can't be read, ")
				+ (refused ? "a bad address fails" : "a bad address was read"));
		}

		// rsmods.playback reads the same clock.
		void CheckPointerChain(Context& ctx) {
			const auto expected = ctx.SongTime();
			if (!expected || *expected <= 0.0f)
				return;

			const auto seconds = SongClock(ctx.Memory());
			g_report.Settle(Check::PointerChain, seconds && std::abs(*seconds - *expected) < 1.0f,
				seconds ? std::to_string(*seconds) + " s" : "it led nowhere");
		}

		// The detail names what the player can compare with the song on screen.
		void CheckChart(Context& ctx) {
			constexpr float kLoadedBy = 3.0f;
			const bool late = ctx.SongTime().value_or(0.0f) > kLoadedBy;
			if (!g_report.IsWaiting(Check::Chart) || (!ctx.ChartNumber() && !late))
				return;

			const auto chart = ctx.ReadChart();
			if (!chart || chart->notes.empty() || chart->sections.empty()) {
				g_report.Settle(Check::Chart, State::Failed, chart ? "it has no notes or no sections" : "none was read");
				return;
			}

			const bool inSong = chart->notes.front().time >= 0.0f && chart->notes.back().time <= chart->length;
			g_report.Settle(Check::Chart, inSong && !chart->beats.empty(), std::to_string(chart->beats.size()) + " beats, "
				+ std::to_string(chart->notes.size()) + " notes and " + std::to_string(chart->chords.size())
				+ " chords in " + std::to_string(chart->length) + " s; the first section is " + chart->sections.front().name);
		}

		void ApplyPatch(Context& ctx) {
			if (!g_report.IsWaiting(Check::Patch))
				return;
			if (!PatchSiteHolds(ctx.Memory(), kPatchOriginal)) {
				g_report.Settle(Check::Patch, State::Skipped, "RSMods' own two-cable bypass is on");
				return;
			}

			const std::vector<std::uint8_t> replacement(kPatchReplacement.begin(), kPatchReplacement.end());
			patched_ = ctx.ApplyPatch({
				.name = "probe",
				.september2022 = { { .address = kPatchSeptember2022, .expected = "84 C0 74 6B", .replacement = replacement } },
				.learnAndPlayDec2024 = { { .address = kPatchLearnAndPlay, .expected = "84 C0 74 6B", .replacement = replacement } },
			});
			if (!patched_)
				g_report.Settle(Check::Patch, State::Failed, "refused");
		}

		void RevertPatch(Context& ctx) {
			patched_ = false;
			const bool applied = PatchSiteHolds(ctx.Memory(), kPatchReplacement);
			const bool reverted = ctx.RevertPatch("probe") && PatchSiteHolds(ctx.Memory(), kPatchOriginal);
			g_report.Settle(Check::Patch, applied && reverted, std::string(applied ? "" : "not applied, ")
				+ (reverted ? "reverted" : "not reverted"));
		}

		void PlaceHook(Context& ctx) {
			const auto count = RSModsSdk::Hook<&ProbeMod::CountCall>(this);
			const bool placed = ctx.PlaceHooks({
				.name = "probe",
				.september2022 = { { .address = kHookSeptember2022, .expected = kHookBytes, .run = count } },
				.learnAndPlayDec2024 = { { .address = kHookLearnAndPlay, .expected = kHookBytes, .run = count } },
			});
			if (!placed)
				g_report.Settle(Check::Hook, State::Failed, "refused");
		}

		void CheckCounters() {
			if (hookCalls_ > 0)
				g_report.Settle(Check::Hook, State::Passed);
			if (listener_.musicBlocks > 0)
				g_report.Settle(Check::Music, State::Passed);
			if (listener_.mixBlocks > 0)
				g_report.Settle(Check::Mix, State::Passed);
			if (listener_.inputBlocks > 0)
				g_report.Settle(Check::GuitarInput, State::Passed);
			if (repeated_)
				g_report.Settle(Check::Draw, repeatWorked_, repeatWorked_ ? "" : "Direct3D refused the repeated draw");
			if (devicesAsked_ > 0)
				g_report.Settle(Check::Devices, State::Passed, std::to_string(devicesAskedAfter_) + " s after the probe was switched on");
		}

		// CrashMod crashes once on the audio device's thread. The probe's own processor has to go on hearing the mix.
		void CheckAudioCrash(Context& ctx) {
			constexpr std::uint32_t kGoesOn = 100;
			const std::uint32_t mixBlocks = listener_.mixBlocks;
			if (!g_report.IsWaiting(Check::AudioCrash) || mixBlocks < kGoesOn)
				return;

			if (!g_crashNow) {
				ctx.Log("The next errors, about RSModsProbeCrash, are a test; nothing is wrong", RSLogWarning);
				mixBlocksAtCrash_ = mixBlocks;
				g_crashNow = true;
				return;
			}
			if (mixBlocks - mixBlocksAtCrash_ < kGoesOn)
				return;

			const std::uint32_t crashes = g_crashes;
			g_report.Settle(Check::AudioCrash, crashes == 1 && g_crashModWentOff, "it crashed " + std::to_string(crashes)
				+ " time(s) and was " + (g_crashModWentOff ? "" : "not ") + "switched off");
		}

		void CheckGame(Context& ctx) {
			const bool known = ctx.Build() != RSBuildUnknown;
			if (ctx.State())
				g_report.Settle(Check::Game, known, "build " + std::to_string(ctx.Build()));
		}

		// The host logs an error that names the probe, which is what this tests.
		void CheckThreads(Context& ctx) {
			if (!g_report.IsWaiting(Check::Threads) || !ctx.State())
				return;

			ctx.Log("The next error, about game.state from the wrong thread, is a test; nothing is wrong", RSLogWarning);
			bool refused = false;
			std::thread([&] { refused = !ctx.State(); }).join();
			g_report.Settle(Check::Threads, refused, refused ? "" : "a call from another thread went through");
		}

		void CheckHeardNote(Context& ctx) {
			const auto heard = ctx.Heard();
			const bool justPlayed = heard && heard->note >= 0 && heard->pick > 0 && heard->pickedAgo < 1.0f;
			if (justPlayed)
				g_report.Settle(Check::HeardNote, State::Passed, "MIDI note " + std::to_string(heard->note) + ", pick "
					+ std::to_string(heard->pick) + ", " + std::to_string(heard->pickedAgo) + " s ago");
		}

		void CheckSong(Context& ctx) {
			if (const auto song = ctx.Song()) {
				std::string tuning;
				for (const int offset : song->tuning)
					tuning += " " + std::to_string(offset);
				g_report.Settle(Check::Song, !song->songKey.empty(), song->songKey + ", tuning" + tuning
					+ ", A = " + std::to_string(song->referenceHz));
			}

			if (const auto time = ctx.SongTime(); time && *time > 0.0f)
				g_report.Settle(Check::SongTime, State::Passed, std::to_string(*time) + " s");
		}

		void ShowProgress(Context& ctx) const {
			const std::string line = "Probe: " + std::to_string(g_report.Settled()) + " of " + std::to_string(Probe::kCheckCount);
			ctx.SetHud("progress", { .anchor = RSHudBottomRight, .text = line });
		}

		// Everything to the plugin's folder, and what is new to RSMods_debug.txt.
		void WriteReport(Context& ctx) {
			const Probe::Results results = g_report.Snapshot();
			written_ = g_report.Settled();

			std::ofstream file(reportFile_);
			for (std::size_t i = 0; i < results.size(); ++i) {
				const std::string line = Probe::Line(i, results[i]);
				file << line << "\n";

				if (results[i].state != logged_[i].state)
					ctx.Log(line, results[i].state == State::Failed ? RSLogError : RSLogInfo);
			}
			logged_ = results;
		}
	};

	// Crashes on an audio thread when told to, once a run, and is switched off for it.
	class CrashMod final : public RSModsSdk::Mod, public RSModsSdk::PlaybackProcessor {
	public:
		std::string_view Id() const override { return "RSModsProbeCrash"; }
		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn(kEnabled); }
		void OnInitialize(Context& ctx) override { (void)ctx.AddProcessor(static_cast<RSModsSdk::PlaybackProcessor&>(*this)); }
		void OnDisabled(Context&) override { g_crashModWentOff = g_crashes > 0; }

		bool ProcessMusic(const RSPlaybackBlock&, float* const*) override { return false; }

		bool ProcessMix(const RSPlaybackBlock&, float* const*) override {
			if (!g_crashNow)
				return false;

			++g_crashes;
			volatile int* const nothingThere = nullptr;
			*nothingThere = 1;
			return true;
		}
	};

	// Only this mod is switched off when another one, such as MIDI auto-tuning, controls the tuning.
	class DetectionMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "RSModsProbeDetection"; }
		std::vector<std::string_view> ClaimsExclusive() const override { return { "tuning-controller" }; }
		bool IsEnabled(const Context& ctx) const override { return ctx.IsOn(kEnabled); }

		void OnSongTick(Context& ctx) override {
			if (g_wantedCents == 0 && shiftedCents_ == 0)
				return;

			if (shiftedCents_ != g_wantedCents) {
				shiftedCents_ = g_wantedCents;
				if (!ctx.ShiftDetection(0, shiftedCents_))
					g_report.Settle(Check::Detection, State::Failed, "refused");
			}
			else if (const auto hz = ctx.AuthoredReferenceHz(0)) {
				g_report.Settle(Check::Detection, *hz > 100.0f && *hz < 1000.0f, "A = " + std::to_string(*hz));
			}
		}

		// The host has put the shift back by then.
		void OnDisabled(Context&) override { shiftedCents_ = 0; }

		void OnSongExit(Context& ctx) override {
			if (std::exchange(shiftedCents_, 0) != 0)
				(void)ctx.ShiftDetection(0, 0);
		}

	private:
		int shiftedCents_ = 0;
	};
}

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	static ProbeMod probe;
	static DetectionMod detection;
	static CrashMod crash;
	return { &probe, &detection, &crash };
}
