#pragma once

// The C++ SDK for RSMods plugins, header-only. A plugin's mods derive from RSModsSdk::Mod, declare their settings
// with the framework's own builders, and are listed in RSModsSdk::PluginMods, which RSModsSdkMain.hpp declares:
//
//     #include "RSModsSdkMain.hpp"
//
//     std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
//         static DropPedalMod dropPedal;
//         return { &dropPedal };
//     }
//
// Only C types cross into the host. An exception stops at the hook it was thrown from and becomes RSErr, which
// faults that mod, as a throw does for an in-tree mod.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "RSModsPlugin.h"
#include "RSModsMods.h"
#include "RSModsSettings.h"
#include "RSModsCommands.h"
#include "RSModsHud.h"
#include "RSModsAudio.h"
#include "RSModsImGui.h"
#include "RSModsGame.h"
#include "RSModsDetection.h"
#include "RSModsPatch.h"
#include "RSModsHooks.h"
#include "RSModsPlayback.h"
#include "RSModsNotes.h"
#include "RSModsObjects.h"
#include "RSModsScreen.h"
#include "RSModsMemory.h"
#include "RSModsFeatures.h"
#include "RSModsShared.h"
#include "RSModsDraw.h"
#include "RSModsDevices.h"
#include "RSModsChart.h"
#include "../../Framework/SettingJson.hpp"

struct IDirect3DDevice9;
struct IMMDeviceEnumerator;

namespace RSModsSdk {
	using Framework::SettingDef;
	using Framework::SettingDefs;

	// Borrowed for one call, like every string the host receives.
	inline RSStr Str(std::string_view text) {
		return RSStr{ text.data(), static_cast<std::uint32_t>(text.size()) };
	}

	// Whether `table` has `field`, e.g. Has(hud, &RSHudV1::set): a host built with older headers has a shorter table.
	template <typename Table, typename Field>
	bool Has(const Table* table, Field Table::* field) {
		static const Table probe{};
		const auto* start = reinterpret_cast<const char*>(&probe);
		const auto offset = static_cast<std::size_t>(reinterpret_cast<const char*>(&(probe.*field)) - start);
		return table != nullptr && table->hdr.structSize >= offset + sizeof(Field);
	}

	// The host's interfaces. One the host doesn't offer is null.
	struct Interfaces {
		const RSModsV1* mods = nullptr;
		const RSSettingsV1* settings = nullptr;
		const RSCommandsV1* commands = nullptr;
		const RSHudV1* hud = nullptr;
		const RSAudioV1* audio = nullptr;
		const RSImGuiV1* imgui = nullptr;
		const RSGameV1* game = nullptr;
		const RSDetectionV1* detection = nullptr;
		const RSPatchV1* patch = nullptr;
		const RSHooksV1* hooks = nullptr;
		const RSPlaybackV1* playback = nullptr;
		const RSNotesV1* notes = nullptr;
		const RSObjectsV1* objects = nullptr;
		const RSScreenV1* screen = nullptr;
		const RSMemoryV1* memory = nullptr;
		const RSFeaturesV1* features = nullptr;
		const RSSharedV1* shared = nullptr;
		const RSDrawV1* draw = nullptr;
		const RSDevicesV1* devices = nullptr;
		const RSChartV1* chart = nullptr;
	};

	namespace Detail {
		// A host from before levels logs every line as information.
		inline void Log(const Interfaces& host, RSMod mod, RSLogLevel level, std::string_view message) {
			if (Has(host.mods, &RSModsV1::logAt))
				host.mods->logAt(mod, level, Str(message));
			else
				host.mods->log(mod, Str(message));
		}
	}

	// When a key binding fires. The defaults: on key down, while the mod is Active.
	struct KeyOptions {
		RSKeyEdge edge = RSEdgeDown;
		RSAvailability availability = RSAvailActive;
	};

	// One line of on-screen text.
	struct HudText {
		RSHudAnchor anchor = RSHudTopLeft;
		std::string_view text;
		// Lower sits nearer the anchor's edge.
		int order = 0;
		bool visible = true;
		std::uint32_t colorArgb = 0xFFFFFFFF;
		// 0 is the shared default font.
		int fontHeight = 0;
	};

	// The arrangement being played, from rsmods.chart. RSModsChart.h describes each part.
	struct Chart {
		// Another one for every chart. 0 for this empty one.
		std::uint32_t number = 0;
		float length = 0.0f;
		std::vector<RSChartBeat> beats;
		std::vector<RSChartSection> sections;
		std::vector<RSChartPhrase> phrases;
		// Every phrase's at its hardest level, by time.
		std::vector<RSChartNote> notes;
		std::vector<RSChartChord> chords;
	};

	// What a player is shown of the chart, which is less on a lower level. The level moves during a song.
	struct ShownChart {
		// Another one whenever it changes. 0 for this empty one.
		std::uint32_t number = 0;
		// By phrase; -1 for one the game shows nothing of.
		std::vector<std::int32_t> levels;
		// By time. Their phrase and chord point into the Chart.
		std::vector<RSChartNote> notes;
	};

	// Which screen is up, from rsmods.game.
	struct GameState {
		RSGameMode mode = RSModeOther;
		bool paused = false;
		bool multiplayer = false;
		// The song that is playing, or the one whose preview a song list played last. Empty before the first.
		std::string songKey;
	};

	// The song that is loaded, or whose tuner is up, from rsmods.game.
	struct SongInfo {
		std::string songKey;
		RSPath path = RSPathUnknown;
		// Semitones from E Standard, low string first; bass uses the first four.
		std::array<int, 6> tuning{};
		// What note detection takes for A: 440 at concert pitch. 0 while unknown, which it stays in Disconnected mode.
		float referenceHz = 0.0f;
	};

	// The MIDI notes a chord of the chart sounds as in this song, each once, low string first. For Context::ChordPlayed.
	inline std::vector<std::int32_t> ChordNotes(const RSChartChord& chord, const SongInfo& song) {
		constexpr std::array<std::int32_t, 6> kOpenGuitar{ 40, 45, 50, 55, 59, 64 };
		const std::int32_t bassIsLower = song.path == RSPathBass ? 12 : 0;

		std::vector<std::int32_t> notes;
		for (std::size_t string = 0; string < kOpenGuitar.size(); ++string) {
			if (chord.frets[string] < 0)
				continue;

			const std::int32_t note = kOpenGuitar[string] - bassIsLower + song.tuning[string] + chord.frets[string];
			if (std::ranges::find(notes, note) == notes.end())
				notes.push_back(note);
		}
		return notes;
	}

	// What note detection hears from a player. RSModsDetection.h has the details.
	struct HeardNote {
		// The MIDI note that sounds, or -1.
		int note = -1;
		// Another number every time a string is picked; 0 before the first.
		std::uint32_t pick = 0;
		// Seconds since that pick.
		float pickedAgo = 0.0f;
	};

	// One run of the game's bytes to replace.
	struct PatchSite {
		// A virtual address on the September 2022 build, an offset from the start of the image on Learn & Play.
		std::uint32_t address = 0;
		// The game's own bytes in hex, such as "74 10"; nothing is written unless they all match. An address inside the
		// game, which differs from run to run on Learn & Play, is @ and its offset from the start of the image:
		// "68 @E25C50".
		std::string_view expected;
		// As many bytes as `expected` stands for, an address being 4.
		std::vector<std::uint8_t> replacement;
	};

	// Sites written together or not at all, listed per game build. A build without any is one the patch doesn't support.
	struct PatchGroup {
		// Unique within the mod.
		std::string_view name;
		std::vector<PatchSite> september2022 = {};
		std::vector<PatchSite> learnAndPlayDec2024 = {};
	};

	// What a hook runs. Hook makes one from a member function.
	struct HookFunction {
		RSHookCallback callback = nullptr;
		void* user = nullptr;
	};

	// Hook<&AxisGuard::Check>(this), for a `RSHookNext Check(RSHookRegisters&)`. The object must live as long as the game.
	// The function runs on whichever game thread reaches the site, several at once if they do: it must not allocate, lock,
	// log or block. See RSHookNext in RSModsHooks.h for what it may answer.
	template <auto Function, typename Owner>
	HookFunction Hook(Owner* owner);

	// One place in the game's code that runs a function.
	struct HookSite {
		// As in PatchSite. Whole instructions, 5 to 32 bytes in all, that nothing in the game jumps into the middle of.
		std::uint32_t address = 0;
		std::string_view expected;
		HookFunction run;
		// For RSHookReturn: the bytes of arguments the hooked function pops, the N of its `ret N`.
		std::uint32_t argumentBytes = 0;
		// For RSHookExit: other addresses the game can go on at.
		std::vector<std::uint32_t> exits = {};
	};

	// Sites hooked together or not at all, listed per game build. A build without any is one the hooks don't support.
	struct HookGroup {
		// Unique within the mod.
		std::string_view name;
		std::vector<HookSite> september2022 = {};
		std::vector<HookSite> learnAndPlayDec2024 = {};
	};

	// Edits the guitar input before the game's pitch detection sees it. Each capture input has its own format and
	// audio thread, so a processor keeps its state per input. An exception from Process switches the mod off as faulted;
	// one that a noexcept Process doesn't let out ends the game.
	class InputProcessor {
	public:
		virtual ~InputProcessor() = default;

		// Off the audio thread, before the input's first Process and again when its format changes. Allocate here;
		// throw to leave the processor out for this input.
		virtual void Prepare(std::uint32_t /*input*/, const RSCaptureFormat& /*format*/) {}

		// Audio thread: must not allocate, lock or log. Planar float in [-1, 1], edited in place. While the
		// mod isn't Active, `active` is false: pass the audio through with the same delay. Returns whether any
		// sample changed.
		virtual bool Process(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
			std::uint32_t frames, bool active) = 0;

		// Constant for an input, active or not: the game calibrates its input latency once per stream.
		virtual std::uint32_t LatencyFrames(std::uint32_t /*input*/) const noexcept { return 0; }
	};

	// Hears and edits what the game plays. The music and the mix run on two audio threads, neither of which may
	// allocate, lock or log: samples are planar float, edited in place, and each returns whether any changed. An
	// exception counts as in InputProcessor. Called while the mod is Active, and then for FadeOutMs; a last call may
	// overlap OnDisabled.
	class PlaybackProcessor {
	public:
		virtual ~PlaybackProcessor() = default;

		// Every stereo music stream as it is decoded, before the game's mixer: songs, previews and ambience loops.
		virtual bool ProcessMusic(const RSPlaybackBlock& /*block*/, float* const* /*channels*/) { return false; }

		// Everything the player hears, guitar included, on its way to the audio device.
		virtual bool ProcessMix(const RSPlaybackBlock& /*block*/, float* const* /*channels*/) { return false; }

		// Asked once, by AddProcessor. How long both go on being called once the mod has stopped being Active, with the
		// block's `active` at 0, so that the sound can glide back to the game's own instead of jumping there with a click. At
		// most 5000. What they use must then last beyond OnDisabled. A mod that faulted gets no fade-out.
		virtual std::uint32_t FadeOutMs() const noexcept { return 0; }
	};

	// One of the game's draw calls, inside an interceptor and on its thread only.
	class GameDraw {
	public:
		GameDraw(const RSDrawV1* draw, void* device, const RSDrawCall& call, const RSDrawContext& context)
			: draw_(draw), device_(device), call_(call), context_(context) {}

		// The call's arguments.
		[[nodiscard]] const RSDrawCall& Call() const { return call_; }
		// Where the call comes from and what is bound for it.
		[[nodiscard]] const RSDrawContext& Context() const { return context_; }
		// The game's device, not AddRef'd. Include d3d9.h to use it.
		[[nodiscard]] IDirect3DDevice9* Device() const { return static_cast<IDirect3DDevice9*>(device_); }

		// Draws now, past every interceptor, as the game made the call. Return RSDrawHide afterwards, or it is drawn twice.
		bool Draw() const { return draw_->draw(nullptr) == RSOk; }
		// A changed copy of Call(), such as a range of its indices.
		bool Draw(const RSDrawCall& changed) const { return draw_->draw(&changed) == RSOk; }

	private:
		const RSDrawV1* draw_;
		void* device_;
		const RSDrawCall& call_;
		const RSDrawContext& context_;
	};

	// Feeds the guitar input through the chain in place of RSMods' own tap, for a mod that reads the guitar another way and
	// claims "audio-input-tap". Unlike Context it carries no hook context, so copy it out of a hook and use it from the
	// capture threads for as long as the game runs. The mod serialises its own Prepare and Release of one input.
	class InputTap {
	public:
		InputTap() = default;
		InputTap(const RSAudioV1* audio, RSMod mod)
			: audio_(audio), mod_(mod) {}

		// MainThread, while the mod is Active. The chain's latency in frames, or nullopt when the host refuses, in
		// which case the input is closed.
		[[nodiscard]] std::optional<std::uint32_t> Prepare(std::uint32_t input, const RSCaptureFormat& format) const;

		// The input's audio thread. Planar float edited in place, with the channel count it was prepared with.
		// Returns whether any sample changed; false, with the buffer untouched, while the mod doesn't hold the input.
		bool Process(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
			std::uint32_t frames) const noexcept;

		// Any thread but the input's audio thread.
		void Release(std::uint32_t input) const;

	private:
		const RSAudioV1* audio_ = nullptr;
		RSMod mod_ = nullptr;
	};

	// Saves a mod's own settings. Unlike Context it carries no hook context, so copy it out of a hook and use it from any
	// thread, such as a window drawn through rsmods.imgui.
	class SettingSaver {
	public:
		SettingSaver() = default;
		SettingSaver(const RSSettingsV1* settings, RSMod mod)
			: settings_(settings), mod_(mod) {}

		// `key` is a setting the mod declared in its own section, and `value` what RSMods.ini stores: "on" or "off", a number, one of its
		// choices, a key's name or one line of text. Reads return it from the next tick on, and OnSettingsChanged runs
		// then. Every call writes the file: save when the player is done, not on each frame of a drag. False when the
		// host refuses, with the reason in the log, or can't save.
		bool Save(std::string_view key, std::string_view value) const {
			return Has(settings_, &RSSettingsV1::save) && settings_->save(mod_, Str(key), Str(value)) == RSOk;
		}

	private:
		const RSSettingsV1* settings_ = nullptr;
		RSMod mod_ = nullptr;
	};

	// Reads the game's memory. A read fails instead of crashing the game when the memory isn't there, and always on a host
	// without rsmods.memory. Unlike Context it carries no hook context, so copy it out of a hook and use it from any
	// thread, a game hook's function included: nothing here allocates, locks or logs. The game keeps running meanwhile,
	// so an object it frees and reuses still reads: check what you find.
	class MemoryReader {
	public:
		MemoryReader() = default;
		explicit MemoryReader(const RSMemoryV1* memory) : memory_(memory) {}

		// Where a place in the game's executable, such as a global, is in this run: its virtual address on the September
		// 2022 Steam build, and its offset from the start of the image on Learn & Play, as in PatchSite. 0 for a build
		// you don't know it on. Nullopt there, on a game build RSMods doesn't know, and outside the executable.
		[[nodiscard]] std::optional<std::uint32_t> Locate(std::uint32_t september2022, std::uint32_t learnAndPlayDec2024) const noexcept {
			std::uint32_t address = 0;
			if (!memory_ || memory_->locate(september2022, learnAndPlayDec2024, &address) != RSOk)
				return std::nullopt;

			return address;
		}

		// False when any of the bytes can't be read, with some of `out` possibly written.
		bool ReadBytes(std::uint32_t address, void* out, std::uint32_t size) const noexcept {
			return memory_ && memory_->read(address, out, size) == RSOk;
		}

		template <typename T>
			requires std::is_trivially_copyable_v<T>
		[[nodiscard]] std::optional<T> Read(std::uint32_t address) const noexcept {
			T value{};
			if (!ReadBytes(address, &value, sizeof(value)))
				return std::nullopt;

			return value;
		}

		// Follows a pointer chain the way Cheat Engine lists one: reads the pointer at `base` and adds the first offset,
		// reads the pointer there and adds the next, and so on. The address after the last offset, still to be read.
		// Nullopt when a pointer on the way is missing, which is normal while the game has no such object.
		[[nodiscard]] std::optional<std::uint32_t> Follow(std::uint32_t base, std::initializer_list<std::uint32_t> offsets) const noexcept {
			std::uint32_t address = 0;
			const auto count = static_cast<std::uint32_t>(offsets.size());
			if (!memory_ || memory_->follow(base, offsets.begin(), count, &address) != RSOk)
				return std::nullopt;

			return address;
		}

	private:
		const RSMemoryV1* memory_ = nullptr;
	};

	// What a hook gets. Valid only during the hook: the host's context dies when it returns.
	class Context {
	public:
		Context(RSCtx ctx, const Interfaces& host, RSMod mod)
			: ctx_(ctx), host_(host), mod_(mod) {}

		[[nodiscard]] bool IsOn(std::string_view key) const {
			return host_.settings && host_.settings->isOn(ctx_, Str(key)) != 0;
		}

		[[nodiscard]] int Int(std::string_view key) const {
			return host_.settings ? host_.settings->getInt(ctx_, Str(key)) : 0;
		}

		[[nodiscard]] std::string Value(std::string_view key) const {
			if (!host_.settings)
				return {};

			std::string value(64, '\0');
			std::uint32_t length = host_.settings->getString(ctx_, Str(key), value.data(), static_cast<std::uint32_t>(value.size()));
			if (length > value.size()) {
				value.resize(length);
				length = host_.settings->getString(ctx_, Str(key), value.data(), length);
			}

			value.resize(length < value.size() ? length : value.size());
			return value;
		}

		[[nodiscard]] RSGamePhase Phase() const {
			return host_.mods->phase(ctx_);
		}

		void RequestFastTick() const {
			host_.mods->requestFastTick(ctx_);
		}

		void Log(std::string_view message, RSLogLevel level = RSLogInfo) const {
			Detail::Log(host_, mod_, level, message);
		}

		// Saves this mod's own settings, to keep and use outside the hook.
		[[nodiscard]] SettingSaver Saver() const { return SettingSaver(host_.settings, mod_); }

		// From OnInitialize only. Runs `action` on MainThread when the key named by the Key setting `keySetting` is
		// pressed. An exception from it faults the mod. False when the host refuses the binding.
		bool BindKey(std::string_view keySetting, std::function<void(Context&)> action, KeyOptions options = {}) const;

		// The same, for an action that asks how the key was pressed, such as with Ctrl held.
		bool BindKey(std::string_view keySetting, std::function<void(Context&, const RSKeyEvent&)> action,
			KeyOptions options = {}) const;

		// MainThread. Shows or updates the line `id`; it is cleared when the mod stops being Active. False when the host
		// can't, as for an anchor newer than the host.
		bool SetHud(std::string_view id, const HudText& text) const;

		// From OnInitialize only. `processor` must live as long as the game. False when the host refuses it, as it does once
		// the guitar's stream is open.
		bool AddProcessor(InputProcessor& processor, int order = 0) const;

		// From OnInitialize only. `processor` must live as long as the game. False when the host refuses it, as it does
		// when the game's playback can't be hooked.
		bool AddProcessor(PlaybackProcessor& processor) const;

		// MainThread, during a song. Pauses its audio or resumes it; it resumes by itself when the mod stops being
		// Active and when the song ends, before OnSongExit. False when the host refuses.
		bool PauseSong(bool paused) const {
			return host_.playback && host_.playback->pauseSong(ctx_, paused ? 1 : 0) == RSOk;
		}

		// MainThread, during a song. Plays it from the start. False when the host refuses.
		bool RestartSong() const {
			return host_.playback && host_.playback->restartSong(ctx_) == RSOk;
		}

		// MainThread, during a song. Seconds into it. Nullopt outside a song, while it can't be read, or on a host that
		// doesn't say. For a moment after SeekSong it may still be the old place.
		[[nodiscard]] std::optional<float> SongTime() const {
			float seconds = 0.0f;
			if (!Has(host_.playback, &RSPlaybackV1::songTime) || host_.playback->songTime(ctx_, &seconds) != RSOk)
				return std::nullopt;

			return seconds;
		}

		// MainThread, during a song in Learn a Song. Jumps back to `seconds`; below 0 is the start. False when the host
		// refuses, as it does for a place ahead of the song and in every other mode.
		bool SeekSong(float seconds) const {
			return Has(host_.playback, &RSPlaybackV1::seekSong) && host_.playback->seekSong(ctx_, seconds) == RSOk;
		}

		// MainThread, while the mod is Active. Changes every object of `kind` during a song: the game's own name for it, or
		// the start of one followed by *. A size or field of view is multiplied by the first number, where a
		// size of 0 hides, a place and a rotation in degrees are added to, and a colour is replaced. Undone with
		// RestoreObjects, or when the mod stops. False when the host or the game can't.
		bool ChangeObjects(std::string_view kind, RSObjectSetting setting, const std::array<float, 3>& amount) const {
			return host_.objects && host_.objects->change(ctx_, Str(kind), setting, amount.data()) == RSOk;
		}

		// MainThread. Undoes the mod's changes to `kind`, spelled as it was then, or all of them.
		void RestoreObjects(std::string_view kind = {}) const {
			if (host_.objects)
				host_.objects->restore(ctx_, Str(kind));
		}

		// MainThread, during a song. The objects of `kind` as the game last had them. Nullopt until the game has been
		// asked, which the first call does, and on a host or game that can't say.
		[[nodiscard]] std::optional<std::vector<RSObject>> Objects(std::string_view kind) const {
			std::uint32_t count = 0;
			if (!host_.objects || host_.objects->list(ctx_, Str(kind), nullptr, 0, &count) != RSOk)
				return std::nullopt;

			RSObject empty{};
			empty.structSize = sizeof(empty);
			std::vector<RSObject> objects(count, empty);
			if (host_.objects->list(ctx_, Str(kind), objects.data(), count, &count) != RSOk)
				return std::nullopt;

			objects.resize((std::min)(objects.size(), static_cast<std::size_t>(count)));
			return objects;
		}

		// MainThread, during a song. The number of the chart `player` is playing: 0, or 1 for player 2 in split screen. It costs
		// little, so ask on every tick and call ReadChart when it changes. Nullopt while there is none.
		[[nodiscard]] std::optional<std::uint32_t> ChartNumber(std::uint32_t player = 0) const {
			RSChartInfo info{};
			info.structSize = sizeof(info);
			if (!host_.chart || host_.chart->info(ctx_, player, &info) != RSOk)
				return std::nullopt;

			return info.number;
		}

		// MainThread, during a song. A copy of everything in the chart.
		[[nodiscard]] std::optional<Chart> ReadChart(std::uint32_t player = 0) const {
			RSChartInfo info{};
			info.structSize = sizeof(info);
			if (!host_.chart || host_.chart->info(ctx_, player, &info) != RSOk)
				return std::nullopt;

			Chart chart;
			chart.number = info.number;
			chart.length = info.length;
			const bool whole = ReadList(host_.chart->beats, player, chart.beats)
				&& ReadList(host_.chart->sections, player, chart.sections)
				&& ReadList(host_.chart->phrases, player, chart.phrases)
				&& ReadList(host_.chart->notes, player, chart.notes)
				&& ReadList(host_.chart->chords, player, chart.chords);
			return whole ? std::optional(std::move(chart)) : std::nullopt;
		}

		// MainThread, during a song. The number of what `player` is shown now. Ask on every tick, like ChartNumber, and call
		// ReadShown when it changes. Nullopt while there is no chart or the player's levels aren't known.
		[[nodiscard]] std::optional<std::uint32_t> ShownNumber(std::uint32_t player = 0) const {
			RSChartInfo info{};
			info.structSize = sizeof(info);
			const bool known = host_.chart && host_.chart->info(ctx_, player, &info) == RSOk && info.shownNumber != 0;
			return known ? std::optional(info.shownNumber) : std::nullopt;
		}

		// MainThread, during a song. The level of each phrase and the notes the player is shown.
		[[nodiscard]] std::optional<ShownChart> ReadShown(std::uint32_t player = 0) const {
			const auto number = ShownNumber(player);
			std::uint32_t count = 0;
			if (!number || host_.chart->levels(ctx_, player, nullptr, 0, &count) != RSOk)
				return std::nullopt;

			ShownChart shown;
			shown.number = *number;
			shown.levels.resize(count);
			const bool whole = host_.chart->levels(ctx_, player, shown.levels.data(), count, &count) == RSOk
				&& ReadList(host_.chart->shownNotes, player, shown.notes);
			return whole ? std::optional(std::move(shown)) : std::nullopt;
		}

		// MainThread, while the mod is Active. Fades the whole picture to `amount` over `in` seconds, keeps it for `hold`
		// and fades back over `out`. A saturation uses the first number: 0 is grey. False while an earlier fade of the
		// same effect still runs, and when the host or the game can't.
		bool FadeScreen(RSScreenEffect effect, const std::array<float, 3>& amount, float in, float hold, float out) const {
			const RSScreenFade fade{ sizeof(fade), effect, { amount[0], amount[1], amount[2] }, in, hold, out };
			return host_.screen && host_.screen->fade(ctx_, &fade) == RSOk;
		}

		// From OnInitialize only. Runs `listener` on MainThread for every note the game judges while the mod is Active,
		// before OnTick and OnSongExit. Up to a tick late, so time a note by its hitTime; RequestFastTick shortens the
		// wait. An exception from it faults the mod. False when the host refuses, as it does when the game's scoring
		// can't be hooked.
		bool OnNoteJudged(std::function<void(Context&, const RSNoteJudged&)> listener) const;

		// The plugin's own folder, where it may save data. Empty on a host that doesn't say.
		[[nodiscard]] std::filesystem::path Folder() const;

		// This mod's tap, to keep and use outside the hook.
		[[nodiscard]] InputTap Tap() const { return InputTap(host_.audio, mod_); }

		// From OnEnabled, or while the mod is Active. Holds one of RSMods' own on/off settings, such as "AllowLooping", on or
		// off for as long as the mod runs, whatever the player has it at; their setting doesn't change. False, with nothing
		// changed, when another mod holds it the other way, when the player took it back, or for one that can't be held; see
		// RSModsFeatures.h.
		bool HoldFeature(std::string_view key, bool on) const {
			return host_.features && host_.features->hold(ctx_, Str(key), on ? 1 : 0) == RSOk;
		}

		// Lets go of it sooner. False when the mod doesn't hold it.
		bool ReleaseFeature(std::string_view key) const {
			return host_.features && host_.features->release(ctx_, Str(key)) == RSOk;
		}

		// OnInitialize only. `decide` runs on the render thread for each of the game's draws on `paths` (RSDrawPath flags)
		// while the mod is Active, thousands of times a frame: see RSDrawFn for what it may do. A last call may overlap
		// OnDisabled. An exception from it faults the mod. False when the host refuses. RSModsDraw.h says what `priority` to
		// use.
		bool InterceptDraws(std::uint32_t paths, std::int32_t priority, std::function<RSDrawOutcome(const GameDraw&)> decide) const;

		// From OnEnabled. For a sound engine of your own: `provide` runs on the game's thread when the game asks Windows for its
		// sound devices, with the list it would get. Return another one holding a reference for the game, or nullptr to leave
		// it. An exception from it faults the mod. False when the host refuses, as when another mod does this already.
		bool ReplaceSoundDevices(std::function<IMMDeviceEnumerator*(IMMDeviceEnumerator*)> provide) const;

		// From OnEnabled, or while the mod is Active. A number other mods can read, by this mod's id and `name`, until this
		// mod stops. Say in your documentation what it means. False when the host can't take it.
		bool Publish(std::string_view name, double value) const {
			return host_.shared && host_.shared->publish(ctx_, Str(name), value) == RSOk;
		}

		// MainThread. What another mod publishes. Nullopt while it doesn't, as when that mod is off or not installed. Read it
		// on every tick.
		[[nodiscard]] std::optional<double> Published(std::string_view mod, std::string_view name) const {
			double value = 0;
			const bool published = host_.shared && host_.shared->read(ctx_, Str(mod), Str(name), &value) == RSOk;
			return published ? std::optional(value) : std::nullopt;
		}

		// Reads the game's memory, to keep and use outside the hook.
		[[nodiscard]] MemoryReader Memory() const { return MemoryReader(host_.memory); }

		// The game executable, the same for the whole run. RSBuildUnknown for one RSMods doesn't know, outside the
		// game, or on a host without rsmods.game.
		[[nodiscard]] RSGameBuild Build() const {
			return host_.game ? host_.game->build() : RSBuildUnknown;
		}

		// MainThread. Nullopt while the game loads, or on a host without rsmods.game.
		[[nodiscard]] std::optional<GameState> State() const;

		// MainThread. Nullopt outside a song, its tuner and the loading between them, while the song can't be read yet,
		// or on a host without rsmods.game.
		[[nodiscard]] std::optional<SongInfo> Song() const;

		// MainThread. What `player` plays now, in a song or outside one. Ask on every tick, with RequestFastTick, or a pick
		// may be missed. Nullopt while the game isn't listening to them, as in Disconnected mode, and on a host that can't
		// say.
		[[nodiscard]] std::optional<HeardNote> Heard(std::uint32_t player = 0) const;

		// MainThread, in a song or outside one. Whether `player` just played the chord of these 2 to 6 different MIDI notes,
		// such as ChordNotes gives. It stays true for a fifth of a second after the pick. Nullopt as in Heard, and when the
		// notes are no such chord.
		[[nodiscard]] std::optional<bool> ChordPlayed(const std::vector<std::int32_t>& notes, std::uint32_t player = 0) const {
			std::int32_t played = 0;
			const bool answered = host_.detection
				&& host_.detection->chordPlayed(ctx_, player, notes.data(), static_cast<std::uint32_t>(notes.size()), &played) == RSOk;
			return answered ? std::optional(played != 0) : std::nullopt;
		}

		// MainThread, for a mod that claims "tuning-controller". Detection expects `player`'s notes `cents` higher
		// than the chart, until set again; 0 when the mod stops being Active. Set it before the pre-song tuner
		// opens, which takes its targets once. False when the host refuses.
		bool ShiftDetection(std::uint32_t player, std::int32_t cents) const {
			return host_.detection && host_.detection->setShift(ctx_, player, cents) == RSOk;
		}

		// MainThread. The reference `player`'s arrangement was built with before any shift, in Hz. Nullopt until a
		// shift has been set and the reference read, or on a host without rsmods.detection.
		[[nodiscard]] std::optional<float> AuthoredReferenceHz(std::uint32_t player) const {
			float hz = 0.0f;
			if (!host_.detection || host_.detection->authoredHz(ctx_, player, &hz) != RSOk)
				return std::nullopt;

			return hz;
		}

		// From OnEnabled, or while the mod is Active. Replaces the group's bytes in the game's code until RevertPatch or
		// the mod stops being Active. False, with nothing changed and the reason in the log, when the host refuses; a
		// mod that can't do without the patch throws then. Bytes only: see RSModsPatch.h for what a patch may not do.
		bool ApplyPatch(const PatchGroup& group) const;

		// Puts one group's bytes back while the mod stays Active. The host does it for every group before OnDisabled.
		bool RevertPatch(std::string_view name) const {
			return host_.patch && host_.patch->revert(ctx_, Str(name)) == RSOk;
		}

		// From OnEnabled, or while the mod is Active. From here until RemoveHooks, or until the mod stops being Active, the
		// game runs each site's function when it gets there. False, with nothing changed and the reason in the log, when
		// the host refuses; a mod that can't do without the hooks throws then.
		bool PlaceHooks(const HookGroup& group) const;

		// No function of the group starts after it; one that is running may still finish. The host does it for every group
		// before OnDisabled.
		bool RemoveHooks(std::string_view name) const {
			return host_.hooks && host_.hooks->remove(ctx_, Str(name)) == RSOk;
		}

		// For rsmods.imgui, which RSModsSdkImGui.hpp helps with: pass Raw() as its RSCtx.
		[[nodiscard]] RSCtx Raw() const { return ctx_; }
		[[nodiscard]] const Interfaces& Host() const { return host_; }

	private:
		template <typename Element>
		using ChartList = RSResult(RSCALL*)(RSCtx, std::uint32_t, Element*, std::uint32_t, std::uint32_t*);

		template <typename Element>
		bool ReadList(ChartList<Element> list, std::uint32_t player, std::vector<Element>& elements) const {
			std::uint32_t count = 0;
			if (list(ctx_, player, nullptr, 0, &count) != RSOk)
				return false;
			if (count == 0)
				return true;

			elements.resize(count);
			elements.front().structSize = sizeof(Element);
			return list(ctx_, player, elements.data(), count, &count) == RSOk;
		}

		RSCtx ctx_;
		const Interfaces& host_;
		RSMod mod_;
	};

	// A mod in a plugin. Mirrors Framework::IMod, and the host calls its hooks under the same rules, on MainThread.
	class Mod {
	public:
		virtual ~Mod() = default;

		// Unique among all mods: 1 to 64 letters, digits, _ and -. The host leaves out a mod with any other.
		virtual std::string_view Id() const = 0;

		// Give each one .Ini("Plugin.<Id>", name), as they start out in RSMods' own sections. The host leaves out a mod with a
		// setting anywhere else.
		virtual SettingDefs Settings() const { return {}; }
		virtual std::vector<std::string_view> ClaimsExclusive() const { return {}; }

		// The interfaces the mod is no use without, such as RS_DRAW_INTERFACE. An RSMods that lacks one leaves the whole plugin
		// out, and the Plugins page says why. Calls through any other do nothing where it is missing. A mod with settings needs
		// rsmods.settings without naming it. Not for rsmods.imgui, which any RSMods may run without.
		virtual std::vector<std::string_view> Needs() const { return {}; }
		virtual int Priority() const { return 0; }

		// Cheap and side-effect free.
		virtual bool IsEnabled(const Context&) const { return true; }

		virtual void OnInitialize(Context&) {}
		virtual void OnShutdown(Context&) {}
		virtual void OnSettingsChanged(Context&) {}
		virtual void OnEnabled(Context&) {}
		virtual void OnDisabled(Context&) {}
		virtual void OnTick(Context&) {}
		virtual void OnMenuTick(Context&) {}
		virtual void OnSongEnter(Context&) {}
		virtual void OnSongTick(Context&) {}
		virtual void OnSongExit(Context&) {}
		// Once each time the mod becomes Active, before OnTick: the game has reached its main menu.
		virtual void OnMainMenu(Context&) {}
	};

	// A mod's settings as the host reads them: a JSON array of declarations.
	inline std::string SettingsJson(const SettingDefs& settings) {
		nlohmann::ordered_json declarations = nlohmann::ordered_json::array();
		for (const SettingDef& setting : settings)
			declarations.push_back(Framework::DeclarationJson(setting));

		return declarations.dump();
	}

	namespace Detail {
		// What each hook gets back as `self`.
		struct Registration {
			Mod* mod = nullptr;
			const Interfaces* host = nullptr;
			RSMod handle = nullptr;
		};

		// Never destroyed: the host keeps calling hooks with these until the process exits, and a plugin is never
		// unloaded. A deque keeps every element where it is as more are added.
		inline std::deque<Registration>& Registrations() {
			static auto& registrations = *new std::deque<Registration>();
			return registrations;
		}

		// Inside a catch block, so it must not throw itself.
		inline void LogException(const Interfaces& host, RSMod mod, std::string_view where, const char* what) noexcept {
			try {
				Log(host, mod, RSLogError, std::string(where) + " threw: " + what);
			}
			catch (...) {
			}
		}

		template <void (Mod::*Hook)(Context&)>
		RSResult RSCALL CallHook(void* self, RSCtx ctx) {
			const Registration& registration = *static_cast<Registration*>(self);
			Context context(ctx, *registration.host, registration.handle);

			try {
				(registration.mod->*Hook)(context);
				return RSOk;
			}
			catch (const std::exception& e) {
				LogException(*registration.host, registration.handle, "A hook", e.what());
				return RSErr;
			}
			catch (...) {
				LogException(*registration.host, registration.handle, "A hook", "an unknown exception");
				return RSErr;
			}
		}

		// -1 for a throw, which faults the mod as it does an in-tree one.
		inline int32_t RSCALL CallIsEnabled(void* self, RSCtx ctx) {
			const Registration& registration = *static_cast<Registration*>(self);
			const Context context(ctx, *registration.host, registration.handle);

			try {
				return registration.mod->IsEnabled(context) ? 1 : 0;
			}
			catch (const std::exception& e) {
				LogException(*registration.host, registration.handle, "IsEnabled", e.what());
				return -1;
			}
			catch (...) {
				LogException(*registration.host, registration.handle, "IsEnabled", "an unknown exception");
				return -1;
			}
		}

		// One whose settings throw is refused later, when it is registered.
		inline bool HasSettings(const Mod& mod) {
			try {
				return !mod.Settings().empty();
			}
			catch (...) {
				return false;
			}
		}

		// Without rsmods.settings, a mod that asks whether its own switch is on would stay off and nobody would know why.
		inline std::vector<std::string_view> NeedsOf(const Mod& mod) {
			std::vector<std::string_view> needs = mod.Needs();
			if (HasSettings(mod))
				needs.push_back(RS_SETTINGS_INTERFACE);

			return needs;
		}

		// Leaves in `needs` what the host doesn't offer. The rest of `needs` is recorded in the plugin's requires.json, so an
		// RSMods without it leaves the plugin out. An interface nobody needs is null where the host has none.
		inline Interfaces FetchInterfaces(const RSHost& host, std::vector<std::string_view>& needs) {
			Interfaces interfaces;
			std::string absent;
			const auto fetch = [&]<typename Table>(const Table*& table, std::string_view name, std::uint32_t version) {
				const bool needed = std::ranges::find(needs, name) != needs.end();
				const auto ask = needed ? host.getInterface : host.queryInterface;
				table = reinterpret_cast<const Table*>(ask(Str(name), version));

				if (table)
					std::erase(needs, name);
				else if (!needed && name != RS_IMGUI_INTERFACE)
					absent.append(absent.empty() ? "" : ", ").append(name);
			};

			fetch(interfaces.mods, RS_MODS_INTERFACE, RS_MODS_VERSION);
			fetch(interfaces.settings, RS_SETTINGS_INTERFACE, RS_SETTINGS_VERSION);
			fetch(interfaces.commands, RS_COMMANDS_INTERFACE, RS_COMMANDS_VERSION);
			fetch(interfaces.hud, RS_HUD_INTERFACE, RS_HUD_VERSION);
			fetch(interfaces.audio, RS_AUDIO_INTERFACE, RS_AUDIO_VERSION);
			fetch(interfaces.imgui, RS_IMGUI_INTERFACE, RS_IMGUI_VERSION);
			fetch(interfaces.game, RS_GAME_INTERFACE, RS_GAME_VERSION);
			fetch(interfaces.detection, RS_DETECTION_INTERFACE, RS_DETECTION_VERSION);
			fetch(interfaces.patch, RS_PATCH_INTERFACE, RS_PATCH_VERSION);
			fetch(interfaces.hooks, RS_HOOKS_INTERFACE, RS_HOOKS_VERSION);
			fetch(interfaces.playback, RS_PLAYBACK_INTERFACE, RS_PLAYBACK_VERSION);
			fetch(interfaces.notes, RS_NOTES_INTERFACE, RS_NOTES_VERSION);
			fetch(interfaces.objects, RS_OBJECTS_INTERFACE, RS_OBJECTS_VERSION);
			fetch(interfaces.screen, RS_SCREEN_INTERFACE, RS_SCREEN_VERSION);
			fetch(interfaces.memory, RS_MEMORY_INTERFACE, RS_MEMORY_VERSION);
			fetch(interfaces.features, RS_FEATURES_INTERFACE, RS_FEATURES_VERSION);
			fetch(interfaces.chart, RS_CHART_INTERFACE, RS_CHART_VERSION);
			fetch(interfaces.shared, RS_SHARED_INTERFACE, RS_SHARED_VERSION);
			fetch(interfaces.draw, RS_DRAW_INTERFACE, RS_DRAW_VERSION);
			fetch(interfaces.devices, RS_DEVICES_INTERFACE, RS_DEVICES_VERSION);

			if (interfaces.mods && !absent.empty())
				Log(interfaces, nullptr, RSLogInfo, "This RSMods doesn't offer " + absent + ". What the plugin does with that has no effect");
			return interfaces;
		}

		inline RSModDesc Describe(Registration& registration, const std::string& id, const std::string& settingsJson,
			const std::vector<RSStr>& claims) {
			RSModDesc desc{};
			desc.structSize = sizeof(desc);
			desc.id = Str(id);
			desc.priority = registration.mod->Priority();
			desc.claims = claims.data();
			desc.claimCount = static_cast<std::uint32_t>(claims.size());
			desc.settingsJson = Str(settingsJson);

			desc.isEnabled = &CallIsEnabled;
			desc.onInitialize = &CallHook<&Mod::OnInitialize>;
			desc.onShutdown = &CallHook<&Mod::OnShutdown>;
			desc.onSettingsChanged = &CallHook<&Mod::OnSettingsChanged>;
			desc.onEnabled = &CallHook<&Mod::OnEnabled>;
			desc.onDisabled = &CallHook<&Mod::OnDisabled>;
			desc.onTick = &CallHook<&Mod::OnTick>;
			desc.onMenuTick = &CallHook<&Mod::OnMenuTick>;
			desc.onSongEnter = &CallHook<&Mod::OnSongEnter>;
			desc.onSongTick = &CallHook<&Mod::OnSongTick>;
			desc.onSongExit = &CallHook<&Mod::OnSongExit>;
			desc.onMainMenu = &CallHook<&Mod::OnMainMenu>;
			return desc;
		}

		// A key binding's action. The host keeps the pointer for the game's lifetime, so these are never freed.
		struct KeyAction {
			std::function<void(Context&, const RSKeyEvent&)> action;
			const Interfaces* host;
			RSMod mod;
		};

		inline std::deque<KeyAction>& KeyActions() {
			static auto& actions = *new std::deque<KeyAction>();
			return actions;
		}

		inline RSResult RSCALL CallKeyAction(void* user, RSCtx ctx, const RSKeyEvent* event) {
			const KeyAction& entry = *static_cast<KeyAction*>(user);
			Context context(ctx, *entry.host, entry.mod);

			try {
				entry.action(context, *event);
				return RSOk;
			}
			catch (const std::exception& e) {
				LogException(*entry.host, entry.mod, "A key action", e.what());
				return RSErr;
			}
			catch (...) {
				LogException(*entry.host, entry.mod, "A key action", "an unknown exception");
				return RSErr;
			}
		}

		// A draw interceptor. The host keeps the pointer for the game's lifetime, so these are never freed.
		struct DrawListener {
			std::function<RSDrawOutcome(const GameDraw&)> decide;
			const Interfaces* host;
			RSMod mod;
		};

		inline std::deque<DrawListener>& DrawListeners() {
			static auto& listeners = *new std::deque<DrawListener>();
			return listeners;
		}

		inline RSDrawOutcome RSCALL CallDrawListener(void* user, void* device, const RSDrawCall* call,
			const RSDrawContext* context) {
			const DrawListener& entry = *static_cast<DrawListener*>(user);

			try {
				return entry.decide(GameDraw(entry.host->draw, device, *call, *context));
			}
			catch (const std::exception& e) {
				LogException(*entry.host, entry.mod, "A draw interceptor", e.what());
				return RSDrawFailed;
			}
			catch (...) {
				LogException(*entry.host, entry.mod, "A draw interceptor", "an unknown exception");
				return RSDrawFailed;
			}
		}

		// What gives the game its sound devices. The host keeps the pointer for the game's lifetime, so these are never freed.
		struct DeviceSource {
			std::function<IMMDeviceEnumerator*(IMMDeviceEnumerator*)> provide;
			const Interfaces* host;
			RSMod mod;
		};

		inline std::deque<DeviceSource>& DeviceSources() {
			static auto& sources = *new std::deque<DeviceSource>();
			return sources;
		}

		inline RSDevicesAnswer RSCALL CallDeviceSource(void* user, void* enumerator, void** replacement) {
			const DeviceSource& entry = *static_cast<DeviceSource*>(user);

			try {
				*replacement = entry.provide(static_cast<IMMDeviceEnumerator*>(enumerator));
				return *replacement ? RSDevicesReplace : RSDevicesKeep;
			}
			catch (const std::exception& e) {
				LogException(*entry.host, entry.mod, "Replacing the sound devices", e.what());
				return RSDevicesFailed;
			}
			catch (...) {
				LogException(*entry.host, entry.mod, "Replacing the sound devices", "an unknown exception");
				return RSDevicesFailed;
			}
		}

		// A note listener. The host keeps the pointer for the game's lifetime, so these are never freed.
		struct NoteListener {
			std::function<void(Context&, const RSNoteJudged&)> listener;
			const Interfaces* host;
			RSMod mod;
		};

		inline std::deque<NoteListener>& NoteListeners() {
			static auto& listeners = *new std::deque<NoteListener>();
			return listeners;
		}

		inline RSResult RSCALL CallNoteListener(void* user, RSCtx ctx, const RSNoteJudged* note) {
			const NoteListener& entry = *static_cast<NoteListener*>(user);
			Context context(ctx, *entry.host, entry.mod);

			try {
				entry.listener(context, *note);
				return RSOk;
			}
			catch (const std::exception& e) {
				LogException(*entry.host, entry.mod, "A note listener", e.what());
				return RSErr;
			}
			catch (...) {
				LogException(*entry.host, entry.mod, "A note listener", "an unknown exception");
				return RSErr;
			}
		}

		inline RSResult RSCALL PrepareProcessor(void* self, uint32_t input, const RSCaptureFormat* format) {
			try {
				static_cast<InputProcessor*>(self)->Prepare(input, *format);
				return RSOk;
			}
			catch (...) {
				return RSErr;
			}
		}

		// An audio thread can't log what was thrown, so a throw can only be reported as a failure.
		template <typename Body>
		int32_t AudioResult(Body body) {
			try {
				return body() ? RSAudioChanged : RSAudioUnchanged;
			}
			catch (...) {
				return RSAudioFailed;
			}
		}

		inline int32_t RSCALL Process(void* self, uint32_t input, float* const* channels, uint32_t channelCount,
			uint32_t frames, int32_t active) {
			return AudioResult([&] {
				return static_cast<InputProcessor*>(self)->Process(input, channels, channelCount, frames, active != 0);
			});
		}

		inline uint32_t RSCALL LatencyFrames(void* self, uint32_t input) {
			return static_cast<const InputProcessor*>(self)->LatencyFrames(input);
		}

		// The sites as the ABI takes them, pointing into `sites`.
		inline std::vector<RSPatchSite> PatchSites(const std::vector<PatchSite>& sites) {
			std::vector<RSPatchSite> converted;
			for (const PatchSite& site : sites) {
				converted.push_back(RSPatchSite{ site.address, Str(site.expected), site.replacement.data(),
					static_cast<std::uint32_t>(site.replacement.size()) });
			}
			return converted;
		}

		template <typename Function>
		struct HookOwner;

		template <typename Owner>
		struct HookOwner<RSHookNext (Owner::*)(RSHookRegisters&)> {
			using Type = Owner;
		};

		template <typename Owner>
		struct HookOwner<RSHookNext (Owner::*)(RSHookRegisters&) noexcept> {
			using Type = Owner;
		};

		// A game thread, so a throw can only be reported as a failure.
		template <auto Function>
		RSHookNext RSCALL CallHookFunction(void* user, RSHookRegisters* registers) {
			using Owner = typename HookOwner<decltype(Function)>::Type;
			try {
				return (static_cast<Owner*>(user)->*Function)(*registers);
			}
			catch (...) {
				return RSHookFailed;
			}
		}

		// The sites as the ABI takes them, pointing into `sites`.
		inline std::vector<RSHookSite> HookSites(const std::vector<HookSite>& sites) {
			std::vector<RSHookSite> converted;
			for (const HookSite& site : sites) {
				converted.push_back(RSHookSite{ site.address, Str(site.expected), site.run.callback, site.run.user,
					site.argumentBytes, site.exits.data(), static_cast<std::uint32_t>(site.exits.size()) });
			}
			return converted;
		}

		inline constexpr RSInputProcessor kProcessorTable{ sizeof(RSInputProcessor), &PrepareProcessor, &Process, &LatencyFrames };

		inline int32_t RSCALL ProcessMusic(void* self, const RSPlaybackBlock* block, float* const* channels) {
			return AudioResult([&] { return static_cast<PlaybackProcessor*>(self)->ProcessMusic(*block, channels); });
		}

		inline int32_t RSCALL ProcessMix(void* self, const RSPlaybackBlock* block, float* const* channels) {
			return AudioResult([&] { return static_cast<PlaybackProcessor*>(self)->ProcessMix(*block, channels); });
		}

		inline RSPlaybackProcessor PlaybackTable(const PlaybackProcessor& processor) {
			return { sizeof(RSPlaybackProcessor), &ProcessMusic, &ProcessMix, processor.FadeOutMs() };
		}

		// The host copies the description, so the strings only need to live through registerMod.
		inline RSMod Register(const Interfaces& host, Mod& mod) {
			Registration& registration = Registrations().emplace_back(Registration{ &mod, &host, nullptr });

			const std::string id(mod.Id());
			const std::string settingsJson = SettingsJson(mod.Settings());
			std::vector<RSStr> claims;
			for (std::string_view claim : mod.ClaimsExclusive())
				claims.push_back(Str(claim));

			const RSModDesc desc = Describe(registration, id, settingsJson, claims);
			registration.handle = host.mods->registerMod(&desc, &registration);
			return registration.handle;
		}
	}

	inline bool Context::BindKey(std::string_view keySetting, std::function<void(Context&)> action, KeyOptions options) const {
		return BindKey(keySetting, [action = std::move(action)](Context& ctx, const RSKeyEvent&) { action(ctx); }, options);
	}

	inline bool Context::BindKey(std::string_view keySetting, std::function<void(Context&, const RSKeyEvent&)> action,
		KeyOptions options) const {
		if (!host_.commands)
			return false;

		Detail::KeyAction& entry = Detail::KeyActions().emplace_back(Detail::KeyAction{ std::move(action), &host_, mod_ });
		RSKeyBinding binding{};
		binding.structSize = sizeof(binding);
		binding.keySetting = Str(keySetting);
		binding.edge = options.edge;
		binding.availability = options.availability;
		binding.action = &Detail::CallKeyAction;
		binding.user = &entry;
		return host_.commands->bindSetting(ctx_, &binding) == RSOk;
	}

	inline bool Context::SetHud(std::string_view id, const HudText& text) const {
		if (!host_.hud)
			return false;

		RSHudText snapshot{};
		snapshot.structSize = sizeof(snapshot);
		snapshot.anchor = text.anchor;
		snapshot.order = text.order;
		snapshot.visible = text.visible ? 1 : 0;
		snapshot.text = Str(text.text);
		snapshot.colorArgb = text.colorArgb;
		snapshot.fontHeight = text.fontHeight;
		return host_.hud->set(ctx_, Str(id), &snapshot) == RSOk;
	}

	inline std::optional<GameState> Context::State() const {
		RSGameState reading{};
		reading.structSize = sizeof(reading);
		if (!host_.game || host_.game->state(ctx_, &reading) != RSOk)
			return std::nullopt;

		GameState state{ reading.mode, reading.paused != 0, reading.multiplayer != 0, {} };
		if (reading.songKey.ptr)
			state.songKey.assign(reading.songKey.ptr, reading.songKey.len);
		return state;
	}

	inline std::optional<SongInfo> Context::Song() const {
		RSSongInfo reading{};
		reading.structSize = sizeof(reading);
		if (!host_.game || host_.game->song(ctx_, &reading) != RSOk)
			return std::nullopt;

		SongInfo song;
		if (reading.songKey.ptr)
			song.songKey.assign(reading.songKey.ptr, reading.songKey.len);
		song.path = reading.path;
		for (std::size_t string = 0; string < song.tuning.size(); ++string)
			song.tuning[string] = reading.tuning[string];
		song.referenceHz = reading.referenceHz;
		return song;
	}

	inline std::optional<HeardNote> Context::Heard(std::uint32_t player) const {
		RSHeardNote reading{};
		reading.structSize = sizeof(reading);
		if (!Has(host_.detection, &RSDetectionV1::heard) || host_.detection->heard(ctx_, player, &reading) != RSOk)
			return std::nullopt;

		return HeardNote{ reading.note, reading.pick, reading.pickedAgo };
	}

	inline bool Context::ApplyPatch(const PatchGroup& group) const {
		if (!host_.patch)
			return false;

		const std::vector<RSPatchSite> september2022 = Detail::PatchSites(group.september2022);
		const std::vector<RSPatchSite> learnAndPlay = Detail::PatchSites(group.learnAndPlayDec2024);

		RSPatchGroup patch{};
		patch.structSize = sizeof(patch);
		patch.name = Str(group.name);
		patch.september2022 = september2022.data();
		patch.september2022Count = static_cast<std::uint32_t>(september2022.size());
		patch.learnAndPlayDec2024 = learnAndPlay.data();
		patch.learnAndPlayDec2024Count = static_cast<std::uint32_t>(learnAndPlay.size());
		return host_.patch->apply(ctx_, &patch) == RSOk;
	}

	template <auto Function, typename Owner>
	HookFunction Hook(Owner* owner) {
		using Declared = typename Detail::HookOwner<decltype(Function)>::Type;
		Declared* const object = owner;
		return { &Detail::CallHookFunction<Function>, object };
	}

	inline bool Context::PlaceHooks(const HookGroup& group) const {
		if (!host_.hooks)
			return false;

		const std::vector<RSHookSite> september2022 = Detail::HookSites(group.september2022);
		const std::vector<RSHookSite> learnAndPlay = Detail::HookSites(group.learnAndPlayDec2024);

		RSHookGroup hooks{};
		hooks.structSize = sizeof(hooks);
		hooks.name = Str(group.name);
		hooks.september2022 = september2022.data();
		hooks.september2022Count = static_cast<std::uint32_t>(september2022.size());
		hooks.learnAndPlayDec2024 = learnAndPlay.data();
		hooks.learnAndPlayDec2024Count = static_cast<std::uint32_t>(learnAndPlay.size());
		return host_.hooks->place(ctx_, &hooks) == RSOk;
	}

	inline bool Context::AddProcessor(InputProcessor& processor, int order) const {
		if (!host_.audio)
			return false;

		return host_.audio->addProcessor(ctx_, &Detail::kProcessorTable, &processor, order) == RSOk;
	}

	inline bool Context::AddProcessor(PlaybackProcessor& processor) const {
		if (!host_.playback)
			return false;

		const RSPlaybackProcessor table = Detail::PlaybackTable(processor);
		return host_.playback->addProcessor(ctx_, &table, &processor) == RSOk;
	}

	inline bool Context::OnNoteJudged(std::function<void(Context&, const RSNoteJudged&)> listener) const {
		if (!host_.notes)
			return false;

		Detail::NoteListener& entry = Detail::NoteListeners().emplace_back(Detail::NoteListener{ std::move(listener), &host_, mod_ });
		return host_.notes->addListener(ctx_, &Detail::CallNoteListener, &entry) == RSOk;
	}

	inline bool Context::InterceptDraws(std::uint32_t paths, std::int32_t priority,
		std::function<RSDrawOutcome(const GameDraw&)> decide) const {
		if (!host_.draw)
			return false;

		Detail::DrawListener& entry = Detail::DrawListeners().emplace_back(Detail::DrawListener{ std::move(decide), &host_, mod_ });
		return host_.draw->intercept(ctx_, paths, priority, &Detail::CallDrawListener, &entry) == RSOk;
	}

	inline bool Context::ReplaceSoundDevices(std::function<IMMDeviceEnumerator*(IMMDeviceEnumerator*)> provide) const {
		if (!host_.devices)
			return false;

		Detail::DeviceSource& entry = Detail::DeviceSources().emplace_back(Detail::DeviceSource{ std::move(provide), &host_, mod_ });
		return host_.devices->replace(ctx_, &Detail::CallDeviceSource, &entry) == RSOk;
	}

	inline std::filesystem::path Context::Folder() const {
		if (!Has(host_.mods, &RSModsV1::folder))
			return {};

		std::u8string folder(host_.mods->folder(mod_, nullptr, 0), u8'\0');
		host_.mods->folder(mod_, reinterpret_cast<char*>(folder.data()), static_cast<std::uint32_t>(folder.size()));
		return std::filesystem::path(folder);
	}

	inline std::optional<std::uint32_t> InputTap::Prepare(std::uint32_t input, const RSCaptureFormat& format) const {
		if (!audio_)
			return std::nullopt;

		RSCaptureFormat sized = format;
		sized.structSize = sizeof(sized);
		std::uint32_t latency = 0;
		if (audio_->prepareTap(mod_, input, &sized, &latency) != RSOk)
			return std::nullopt;

		return latency;
	}

	inline bool InputTap::Process(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
		std::uint32_t frames) const noexcept {
		return audio_ && audio_->processTap(mod_, input, channels, channelCount, frames) != 0;
	}

	inline void InputTap::Release(std::uint32_t input) const {
		if (audio_)
			audio_->releaseTap(mod_, input);
	}

	// Fetches the host's interfaces and registers `mods`, which must live as long as the game. A mod the host refuses
	// is logged and the others still load. False when the host doesn't offer rsmods.mods v1 or something a mod needs, in
	// which case RSModsPluginMain should return 0.
	inline bool Start(const RSHost* host, const std::vector<Mod*>& mods) {
		std::vector<std::string_view> needs{ RS_MODS_INTERFACE };
		for (const Mod* mod : mods) {
			const std::vector<std::string_view> ofMod = Detail::NeedsOf(*mod);
			needs.insert(needs.end(), ofMod.begin(), ofMod.end());
		}

		static Interfaces interfaces;
		interfaces = Detail::FetchInterfaces(*host, needs);
		if (!interfaces.mods)
			return false;

		if (!needs.empty()) {
			Detail::Log(interfaces, nullptr, RSLogError, "The plugin needs " + std::string(needs.front()) + ", which this RSMods doesn't offer");
			return false;
		}

		for (Mod* mod : mods) {
			try {
				Detail::Register(interfaces, *mod);
			}
			catch (const std::exception& e) {
				Detail::LogException(interfaces, nullptr, "Registering a mod", e.what());
			}
			catch (...) {
				Detail::LogException(interfaces, nullptr, "Registering a mod", "an unknown exception");
			}
		}

		return true;
	}
}
