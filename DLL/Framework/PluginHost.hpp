#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../Plugin/include/RSModsDetection.h"
#include "../Plugin/include/RSModsGame.h"
#include "../Plugin/include/RSModsNotes.h"
#include "../Plugin/include/RSModsPlugin.h"
#include "GameSites.hpp"
#include "GameVersion.hpp"
#include "HookGroups.hpp"
#include "PatchGroups.hpp"
#include "PluginRun.hpp"
#include "SettingsSchema.hpp"
#include "SongChart.hpp"

// The host side of the plugin ABI (DLL/Plugin/include): a plugin's mods become ordinary IMods in the registry, and
// every interface table is a thin wrapper over ModContext's binders. See Framework/docs/plugin-loader-plan.md.
namespace Framework::PluginHost {
	// ImGui's side of rsmods.imgui. Only the DLL links ImGui, so it provides these; until it does, the interface is
	// NULL and plugins skip their windows.
	struct ImGuiAccess {
		int versionNum = 0;
		void* (*context)() = nullptr;
		void (*allocators)(void** allocFn, void** freeFn, void** user) = nullptr;
		// The IDirect3DDevice9 being drawn to, or nullptr outside an ImGui callback.
		void* (*device)() = nullptr;
		// Of ImGuiContext, ImDrawVert and ImDrawIdx.
		std::uint32_t contextSize = 0;
		std::uint32_t drawVertSize = 0;
		std::uint32_t drawIdxSize = 0;
	};

	// MainThread, before any plugin runs.
	void ProvideImGui(const ImGuiAccess& access);

	// The DLL's side of saving through rsmods.settings. Until it is provided, as when a plugin's settings are dumped,
	// every save is refused.
	struct SettingsAccess {
		// Any thread. Applies `value`, already checked against the declaration, and writes it to RSMods.ini.
		void (*save)(const SettingDef& setting, std::string value) = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideSettings(const SettingsAccess& access);

	// The DLL's side of rsmods.detection. Until it is provided, or while install fails, a shift other than 0 is
	// refused, and nobody is heard.
	struct DetectionAccess {
		// MainThread. Hooks the game's reference builder on its first call; returns whether the hook is in place.
		bool (*install)() = nullptr;
		// MainThread. What `player`, 0 or 1, plays now. Nullopt while the game isn't listening to them.
		std::optional<RSHeardNote> (*heard)(std::uint32_t player) = nullptr;
		// MainThread. Whether `player` just played the chord of these 2 to 6 different MIDI notes. Nullopt as in `heard`.
		std::optional<bool> (*chordPlayed)(std::uint32_t player, std::span<const std::int32_t> notes) = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideDetection(const DetectionAccess& access);

	// MainThread, before any plugin runs. Until then, as when a plugin's settings are dumped, the build is unknown.
	void ProvideGameBuild(GameVersion::Build build);

	// The DLL's side of rsmods.patch and rsmods.hooks, which write to the running game, and of rsmods.memory, which reads it.
	struct PatchAccess {
		GameImage image;
		// Any thread, a hook's callback included, so it must not allocate, lock or log.
		ReadGame read = nullptr;
		OpenPatch open = nullptr;
		WriteHooks hook = nullptr;
	};

	// MainThread, before any plugin runs. Until it is provided, as when a plugin's settings are dumped, every patch and
	// hook is refused and every read fails.
	void ProvidePatching(const PatchAccess& access);

	// The DLL's side of rsmods.playback, all on MainThread. Until it is provided, every call is refused.
	struct PlaybackAccess {
		// Starts feeding Framework::Playback(), on its first call; returns whether the game's playback is hooked.
		bool (*install)() = nullptr;
		// The song that is playing. Each returns whether the game took it. Resuming is for the song that was paused, also when
		// it is no longer playing.
		bool (*pauseSong)(bool paused) = nullptr;
		bool (*restartSong)() = nullptr;
		// Seconds into the song. Nullopt while it can't be read.
		std::optional<float> (*songTime)() = nullptr;
		// Only ever a place behind the song's own. Returns whether the mode allows it and the game took it.
		bool (*seekSong)(float seconds) = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvidePlayback(const PlaybackAccess& access);

	// The DLL's side of rsmods.notes. Until it is provided, or while install fails, every listener is refused.
	struct NotesAccess {
		// MainThread. Hooks the game's scoring on its first call; returns whether the hook is in place.
		bool (*install)() = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideNotes(const NotesAccess& access);

	// The DLL's side of rsmods.objects. Until it is provided, or while it says no, every call is refused.
	struct ObjectsAccess {
		// MainThread. Whether this game's objects can be changed.
		bool (*available)() = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideObjects(const ObjectsAccess& access);

	// The DLL's side of rsmods.screen. Until it is provided, or while it says no, every fade is refused.
	struct ScreenAccess {
		// MainThread. Whether this game's picture can be faded.
		bool (*available)() = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideScreen(const ScreenAccess& access);

	// The DLL's side of rsmods.devices. Until it is provided, or while install fails, every plugin is refused.
	struct DevicesAccess {
		// MainThread. Takes over the game's call for its sound devices on its first call; returns whether it is taken over.
		bool (*install)() = nullptr;
	};

	// MainThread, before any plugin runs.
	void ProvideDevices(const DevicesAccess& access);

	// Any thread. The IMMDeviceEnumerator a plugin gives the game in place of `enumerator`, with a reference for the game, or
	// nullptr to leave the game the one it has.
	void* DevicesInPlaceOf(void* enumerator);

	// The file name of the module `address` is in; empty when it is in none.
	using ModuleNameAt = std::string (*)(const void* address);

	// MainThread, once per tick. Logs the calls that were refused because a plugin made them from the wrong thread, each
	// place in a plugin once.
	void LogRefusedCalls(ModuleNameAt moduleNameAt);

	// MainThread, once per tick before the mods tick: the notes judged since the last call.
	void PublishNotes(std::span<const RSNoteJudged> notes);

	// What rsmods.game reports, read from the game by the DLL.
	struct GameReading {
		RSGameMode mode = RSModeOther;
		bool paused = false;
		bool multiplayer = false;
		std::string songKey;
	};

	struct SongReading {
		std::string songKey;
		RSPath path = RSPathUnknown;
		std::array<std::int8_t, 6> tuning{};
		// 0 while the game has none.
		float referenceHz = 0.0f;
	};

	// MainThread, once per tick before the mods tick. No game while it loads; no song outside a song and its tuner,
	// or while the song can't be read.
	void PublishGame(std::optional<GameReading> game, std::optional<SongReading> song);

	// MainThread, once per tick before the mods tick: the arrangement `player` (0 or 1) is playing, null for none. The same
	// pointer means the same chart. `shownLevels` is the level each of its phrases is shown at, empty while that isn't known.
	void PublishChart(std::uint32_t player, std::shared_ptr<const SongChart> chart, std::span<const std::int32_t> shownLevels);

	// Whether a plugin has asked for a chart, so the DLL reads them only then. Any thread.
	bool ChartWanted();

	// MainThread, before the mods tick: the game's main menu has been up. Calling it again changes nothing.
	void NoteMainMenu();

	// Whether a plugin was given rsmods.game, so the DLL reads the game for it only then. Any thread.
	bool GameWanted();

	// An interface and the major a plugin was given, with the table size it asked for: 0 when any would do.
	struct InterfaceVersion {
		std::string name;
		std::uint32_t version = 0;
		std::uint32_t minSize = 0;

		bool operator==(const InterfaceVersion&) const = default;
	};

	// Whether this host has the interface at that major, with a table of at least minSize bytes. rsmods.imgui counts
	// only once it is provided.
	bool Offers(std::string_view name, std::uint32_t version, std::uint32_t minSize = 0);

	// Whether `id` can name a plugin or one of its mods: 1 to 64 letters, digits, _ and -. It becomes an ini key and part of
	// a section's name, and a plugin's is a folder's too.
	bool IsPlainId(std::string_view id);

	// Calls a plugin's RSModsPluginMain, the only time its mods may register. MainThread, after
	// Registry().InstantiatePending() and before the settings are first read, so a plugin's settings load with every
	// other mod's. `folder` is the plugin's own, absolute and in UTF-8. `run` records when its mods run from here on, so
	// it must outlive them. Returns whether RSModsPluginMain accepted the host.
	bool RunPluginMain(RSPluginMainFn main, std::string_view pluginName, std::string_view hostVersion,
		std::string_view folder = {}, PluginRun* run = nullptr);

	// The same for a mod of RSMods' own that is written against the plugin SDK; SdkModRegistrar calls it during
	// InstantiatePending(). Its settings may be in any section, and plugins can hold them like the rest of RSMods'.
	bool RunBuiltInMain(RSPluginMainFn main);

	// MainThread. What the last RunPluginMain handed its plugin, each once, in the order first asked for. Only calls
	// on the thread running RSModsPluginMain count, so a thread the plugin started doesn't add to it.
	const std::vector<InterfaceVersion>& LastGranted();
}
