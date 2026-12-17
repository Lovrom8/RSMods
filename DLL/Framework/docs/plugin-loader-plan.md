# Plugin loader: plan (2026-12-15)

> **Status: steps 1 to 6, 8 to 10 and 12 done; 7 to go.** This turns [`plugin-abi-sketch.md`](plugin-abi-sketch.md) (the interfaces) and
> steps #2 and #3 of [`plugin-distribution.md`](plugin-distribution.md) (binary loading and trust) into ordered
> steps, with Drop Pedal as the first plugin. The sketch stays the reference for the interfaces themselves; this
> note covers what has to be built around them and in which order.

## Goal

A player installs RSMods and, separately, a plugin such as Cheesewizard's Drop Pedal. Both run in the same game,
and either can be updated without rebuilding the other.

Today that takes one combined build: an external mod compiles into RSMods' own `xinput1_3.dll`
(`DLL/ExternalMods/README.md`), so the Rocksmith Audio Bridge ships its own copy of RSMods and lags our releases.
Its current release (v4.3.0, 2026-12-05) predates 2.0, so players pick one or the other.

Not in v1:

- **Unloading or reloading a plugin.** A plugin loads once per game run, like in-tree mods (sketch, "Problems",
  #2).
- **Draw interceptors (`Draw()`).** They hand out reverse-engineered game structs; they stay in-tree.
- **The configurator's own editors** (a named `editor`, `editedBy`). A plugin's own setup program
  (`editor: "exe:Setup.exe"`) is allowed, and the configurator starts it from the plugin's folder.
- **Plugin views in the configurator** (a plugin assembly with its own view and view model). They would tie every
  plugin to the configurator's Avalonia version, its settings types and its style keys, so each configurator
  upgrade could break them. When a plugin needs more than the generated form, add field types to the manifest.
- **Any sandbox.** A native plugin can do anything the game can (`plugin-distribution.md` #3). The answer is
  consent and a visible trust signal, not enforcement.

## Where things stand

- **The ABI is designed, not built.** Per-subsystem C interfaces (`rsmods.mods`, `settings`, `commands`, `hud`,
  `audio`, optional `imgui`), settings as JSON, and a committed conformance plugin.
- **The source route is built** (2026-10-09). Drop Pedal and the Audio Bridge's audio side were to move to it,
  and the audio input chain and the `tuning-controller` claim were added for them.
- **The freeze bar is close.** `plugin-distribution.md` asks for about two months without a breaking change to
  the mod-facing headers. Since the audio chain rework on 2026-10-18, changes there have been additions only: a
  HUD anchor, menu window flags, a mod's setup program, legacy-setting fallbacks.
- **The second bar isn't met yet.** It asks for at least two outside authors who want to ship binaries.
  Cheesewizard is one. The other recent outside contributions (Metronome, ultrawide, Missed Note Dots) merged
  in-tree.

## Decisions to take first

1. **Go or wait.** Start now with Drop Pedal as the only consumer, or wait for a second author. Starting now means
   freezing `mods`, `settings`, `commands`, `hud` and `audio` v1 on one consumer's needs.
2. **Where plugins live.** Proposed: `RSMods/Plugins/<Id>/` beside the game executable, one folder per plugin
   holding its DLL, its manifest fragment and its own files. Resolved relative to the game executable, never the
   current directory.
3. **Consent.** Proposed: a plugin loads only when the player has switched it on in the configurator
   (`[Plugins] <Id> = on` in `RSMods.ini`). Copying a DLL into the folder isn't enough, so nothing loads that the
   player didn't choose in a screen that shows whether it is verified.
4. **What "verified" means.** Proposed: each RSMods release carries the SHA-256 of every plugin build the team has
   reviewed, in the configurator and the DLL. Verified then means "this exact binary was reviewed". The
   alternative is code-signing certificates, which cost plugin authors money and still say nothing about the code.
5. **Supported toolchains.** Any compiler that produces Win32 `__cdecl` code. The conformance step proves it for
   MSVC and clang-cl.

## Steps

Each step lands on its own and changes nothing for players until step 6.

### 1. Headers and the C++ SDK

- The headers from the sketch go into `DLL/Plugin/include/`: `RSModsPlugin.h` plus one header per interface.
- A header-only C++ SDK on top:
  - an `IMod`-like base class;
  - the same setting builders as in-tree mods, serialized to JSON with the code `DumpManifestJson` uses (moved into
    a portable header);
  - `RSModsSdk::Has` for fields added in a later minor version;
  - `catch (...)` at every hook boundary, mapped to `RSErr`.
- Tests in the portable set (`BuildAndRun.sh`): the headers compile as C and C++, and `static_assert`s pin every
  struct's size and field offsets for Win32.

**Done (2026-12-15).**
- **Headers and SDK:** in `DLL/Plugin/include/`.
- **JSON writer:** `Framework/SettingJson.hpp` holds it; `DeclarationJson` adds the listing hints.
- **Tests:**
  - `Framework/Tests/UnitTests/Cases/PluginSdkTests.cpp` runs the SDK against a fake host.
  - `Plugin/Tests/AbiLayout.h` pins the Win32 offsets. The portable script checks them through clang's Win32
    target, and `BuildAndRun.ps1` with the 32-bit `cl`.

Where the headers differ from the sketch:
- `RSHudBottomRight`, added to the framework since.
- `RS_HAS_FIELD(Type, table, field)` for C. C can't name a type from an expression, so only C++ gets `RSModsSdk::Has`, a function rather than a macro.
- `log` takes a NULL mod for messages about the plugin as a whole.
- No prototype for `RSModsPluginMain`: MSVC rejects a `dllexport` definition after a plain declaration. The header
  gives `RS_PLUGIN_EXPORT`, `RS_PLUGIN_MAIN_NAME` and the `RSPluginMainFn` type instead.

### 2. The host adapter

- In the DLL, `PluginMod : IMod` wraps one `RSModDesc`. Each hook calls through its function pointer, and `RSErr`
  becomes a throw inside the host, so the registry's existing `Faulted` handling applies unchanged.
- The `getInterface` tables are thin wrappers over the existing binders (`Commands()`, `Hud()`, `Audio()`,
  `Menu()`).
- Settings: the adapter parses `settingsJson` into `SettingDefs` and registers them through
  `ModRegistry::Register`, the path in-tree mods use. It rejects `editedBy` and any `editor` but an `exe:`
  setup program, and warns when keys sit outside the plugin's own `Plugin.<Id>` section.
- Portable tests drive a fake plugin compiled into the test, without `LoadLibrary`: hook order, `RSErr` to
  `Faulted`, settings round trip, ownership in the HUD, command and audio registries.

**Done (2026-12-15), portable side.**
- **The adapter:** `Framework/PluginHost.{hpp,cpp}`.
- **Registration:** `ModRegistry::Register` now returns whether it kept the mod, so `registerMod` can return NULL.
- **Settings:** declarations are read back with `SettingFromDeclaration` in `Framework/SettingJson.hpp`, which
  `SettingsManifest` now shares.
- **Test:** `Framework/Tests/UnitTests/Cases/PluginHostTests.cpp` runs an SDK plugin through the registry, settings, keys, HUD,
  the audio chain and faults.

Where it differs from the sketch:
- `isEnabled` returns -1 for a failure, which faults the mod as a throw from `IsEnabled` does in-tree.
- Binding keys, processors, menus and fonts outside `onInitialize` returns `RSErr`.
- A plugin whose `RSModsPluginMain` returns 0 keeps any mods it registered first. Refuse before registering.
- `rsmods.imgui` is NULL until the DLL calls `PluginHost::ProvideImGui`, which belongs to step 3.

### 3. The loader

- **Where it runs:** on `MainThread`, between `Registry().InstantiatePending()` and `ModManager::InitializeMods`
  (`dllmain.cpp`). That is after the in-tree mods register their settings and before `Settings::Initialize` reads
  the ini, so plugin settings are read like any other mod's. Never in `DllMain`, which holds the loader lock.
- **What it does:**
  - loads each enabled plugin with `LoadLibraryExW` and `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`, so a plugin's own
    dependencies resolve from its folder;
  - calls `RSModsPluginMain`;
  - logs the plugin's id, version, file hash and verified state to `RSMods_debug.txt`.
- **When something goes wrong:** a missing export, a refusal, a duplicate id or rejected settings JSON skips that
  plugin and logs why; RSMods keeps running.
- **Lifetime:** a loaded module is pinned and never freed. Hooks, audio processors and inbox items may still point
  into it.
- **Test:** a Win32 test that loads a small test plugin DLL through the real loader.

**Done (2026-12-16), not yet built with MSVC or booted in the game.**
- **The loader:** `DLL/PluginLoader.{hpp,cpp}`, called from `MainThread` in `dllmain.cpp`, which also provides
  ImGui to `rsmods.imgui`. It lives beside the other Win32 code, outside `Framework/`, so the portable build skips it.
- **Decisions 2 and 3, as proposed:** a plugin is `RSMods\Plugins\<Id>\<Id>.dll` beside the game, and loads only
  with `<Id> = on` under `[Plugins]` in `RSMods.ini`. An id is letters, digits, `_` and `-`.
- **Decision 4, as proposed:** `kReviewedBuilds` in `PluginLoader.cpp` holds the reviewed SHA-256s, empty until a
  build is reviewed. The hash is taken after loading, when Windows no longer lets the file change.
- **Logged:** each plugin's file version, SHA-256 and verified state, the ones switched off, and how many loaded.
- **Test:** `PluginLoaderIsolated` in the framework unit tests (`Framework/Tests/UnitTests/Cases/PluginLoaderTests.cpp`)
  loads a C plugin with a dependency in its own folder, both built by `UnitTests/Plugins/`, and checks what loads, what
  doesn't, that the dependency resolves from the plugin's folder, and the pin. It runs on Windows with the rest of
  `UnitTests.exe`.

### 4. Plugin settings in the configurator

- The configurator runs without the game, so it gets a plugin's settings from a manifest fragment shipped beside
  the plugin.
- Proposed: a `DumpPluginManifest` export in the RSMods DLL loads a plugin with a stub host and writes its
  `<Id>.manifest.json`. That avoids building and shipping a separate dump tool. Plugin authors run it after each
  build.
- `ManifestService` merges the fragments of enabled plugins with its own manifest and rejects duplicate keys
  across them, so plugin settings appear on the Mods page, in search, in the in-game window and on the Hotkeys
  page, like external mods' do today.
- At load, the host compares a plugin's JSON with its fragment and warns on a mismatch, since a stale fragment
  means the configurator shows the wrong settings.
- `GUI.Core` tests cover the merge and the duplicate check.

**Done (2026-12-16); the DLL side is not yet built with MSVC.**
- **The dump:** `rundll32 xinput1_3.dll,DumpPluginManifest path\to\<Id>.dll`, with the 32-bit rundll32. It registers
  only the plugin's mods, so `<Id>.manifest.json` beside the DLL is in `mods.manifest.json`'s format and holds only
  the plugin's settings. It is exported by a linker pragma in `dllmain.cpp`, leaving `xinput1_3.def` alone.
- **The stale check:** after a plugin loads, the loader compares the manifest entries it added with the fragment
  and warns when the fragment is missing or differs.
- **The merge:** `PluginManifests` in `GUI.Core/Settings` reads the fragments of the plugins switched on under
  `[Plugins]`, in id order, after the core manifest. A fragment is left out whole when it is missing, unreadable,
  names an editor other than its own setup program, or repeats a key already taken. A setup program's setting
  carries the plugin's folder (`SettingDescriptor.SetupFolder`), and Mod Settings starts the program from there,
  with the RSMods folder as its working directory, as for an external mod's. `ManifestService.PluginProblems` says why, for the Plugins
  page in step 6.
- **The game folder:** the configurator's `ManifestService` reads plugins from the folder it knows at startup. On a
  first run that folder isn't known yet, and no plugin is switched on.
- **Tests:** `GUI.Core.Tests/PluginManifestTests.cs`.

### 5. The conformance plugin

As in the sketch:

- `DLL/Framework/Tests/PluginConformance/` builds a plugin against a frozen copy of the v1 headers, and **the
  built binary is committed**.
- A second binary, built against an invented `hud` v2, checks that the host returns NULL for a major it doesn't
  know and that the plugin skips fields it doesn't have.
- Both run in the `DLL (Windows)` workflow and in AppVeyor's framework step.
- Build the committed binary with clang-cl as well as MSVC, to show the ABI doesn't depend on our compiler.

**Done (2026-12-16).** `Tests/PluginConformance/` holds the frozen v1 headers, three plugins and `Build.ps1`,
which builds each with MSVC 19.44 and clang-cl 19.1 into `Binaries/` (committed, about 0.8 MB in all):
- `ConformancePlugin` (C) checks that no table shrank, registers a mod with a claim and four settings, binds a
  key, adds an audio processor and shows what it read on a HUD line. A second line records the order its hooks
  ran in and whether they all ran on one thread, and its song exit returns `RSErr` to show that faults the mod.
- `ConformanceFuture` (C) asks for `hud` v2, skips a `rsmods.mods` field the host lacks, and hands the host a
  larger `RSModDesc` and `RSHudText`.
- `ConformanceSdk` (C++) is the same kind of mod written with the SDK, which freezes the SDK's compiled-in code.

`Tests/UnitTests/Cases/PluginConformanceTests.cpp` runs each binary through `PluginLoader::LoadPluginFile`, in a
suite of its own and so a process of its own, with the rest of the framework unit tests. Building the SDK
with clang-cl at `/W4 /WX` turned up two designated initializers in `SettingsSchema.hpp` and `SettingJson.hpp`
that skipped a field, now filled in. ImGui isn't covered: the test host doesn't provide it.

### 6. Configurator and installer

- **Plugins page:** lists what is in `RSMods/Plugins` with id, version, author and the verified badge or the
  unverified warning, plus the switch from decision 3.
- **Updates:** a plugin may name its release repository and version, like `RSModsRelease.props` does for external
  mods, so the Updates list and the in-game notice cover it.
- **Installer:** keeps `RSMods/Plugins` on upgrade, and asks before removing it on uninstall.
- **Support:** Collect logs and Report an issue list the loaded plugins with their versions and hashes, so a crash
  report shows what else was running in the game.

**Done (2026-12-16), apart from the in-game notice and uninstall; not yet looked at in a running app.**
- **The page:** `Plugins` in the configurator's sidebar (`PluginsPageViewModel`, `PluginsPageView`) lists each
  `RSMods\Plugins\<Id>\<Id>.dll` with its file version, company name, SHA-256 and the verified badge or the
  unverified warning, plus the switch. It lists the folder again on every visit.
- **Consent:** switching on an unverified build asks first. The switch saves `<Id> = on` or `off` under `[Plugins]`
  and takes effect at the next game start; the plugin's settings show after the configurator restarts.
- **Verified:** `PluginCatalog.ReviewedBuilds` in `GUI.Core` mirrors `kReviewedBuilds` in `DLL/PluginLoader.cpp`.
  Both are empty until a build is reviewed, and a release that adds one updates both.
- **Problems:** the reasons `ManifestService` left a plugin's settings out show at the foot of the page.
- **Updates:** a plugin declares its releases as a custom RSMods build does, with `Releases: owner/repo 1.2.3` as
  `PrivateBuild` in its version resource. Each one that does gets a row in the configurator's updates list. The
  in-game notice still covers only RSMods and RS_ASIO: the DLL fetches those itself, and plugins would need more of
  that DLL code.
- **Installer:** `RSMods/Plugins` is one of the payload installer's preserved directories, so an upgrade never
  deletes from it. The repo has no uninstaller, so asking before removing plugins waits for one.
- **Support:** Collect logs adds `plugins.txt`, every installed plugin with its switch, version, author, verified
  state and the start of its hash. Report an issue adds a Plugins line with the ones switched on.
- **Tests:** `PluginCatalogTests`, plus plugin cases in `BugReportLogCollectorTests`, `IssueReportTests`,
  `ModUpdatesTests` and `ConfiguratorPayloadInstallerTests`.

### 7. Drop Pedal as the first plugin

Done with Cheesewizard, who maintains it.

- **What he changes:** his external-mod source moves to the SDK. The sketch's "What maps" table says that part is
  mechanical. His cable-engine detours stay his own hooks.
- **What we add:** his ASIO tap feeds the audio chain through the tap side of `rsmods.audio` (step 12).
- **What the current source needs** (`Cheesewizard/RocksmithAudioBridge`, branch `feature/avalonia-consolidated`,
  read 2026-12-16). Drop Pedal is built into the RSMods DLL there as an external mod, from a submodule of this
  repository with five patches applied.
  - *It isn't alone.* It calls Audio Bridge's own input tap (`CaptureTap`) and shares its helpers (`HelperExe`,
    `Hooking`, the settings editor mark). The plugin is Audio Bridge as one DLL holding all its mods, with Drop
    Pedal one of them; on its own it would lose the tap.
  - *Maps onto v1 as it is:* its settings and key bindings (Ctrl for Player 2 is `RSKeyEvent.control`), the
    `tuning-controller` claim at priority 10, the tick, menu-tick and song-tick hooks, the input processor at order
    0, the coloured HUD rows, and `tapLive` for Player 2's input.
  - *Maps onto `rsmods.game`:* the pre-song tuner, the chart's tuning from the tuner or the arrangement, the song
    key Speaker Mode caches by, multiplayer, and whether the game has loaded.
  - *Not covered: the detection reference.* It detours the game's reference builder (a naked stub with its own
    Steam and Learn & Play addresses) and writes the reference float for both players with `MemUtil::PatchAdr`.
    In a plugin that means game addresses and unchecked writes outside `PreparedPatchSet`. The way in is a host
    interface that owns the hook and the byte checks, along the lines of `setReferenceShift(player, cents)`.
  - *Not covered: Speaker Mode.* It hooks Wwise's Vorbis codec registration before Wwise registers its codecs and
    runs a helper exe to pre-render the song. Like the cable-engine detours, that stays its own hook unless a
    music-processing interface is worth adding.
  - *Not covered: the overlay page,* which rests on its patch adding a row to Mod Settings. `rsmods.imgui`'s
    `registerMenu` is the plugin route. The other four patches change the overlay's input and draw interception
    and need upstreaming or an interface each.
  - *Settings:* they are marked as edited by the Audio Bridge app, which plugins can't use; that app becomes the
    plugin's setup program. Keys must carry the plugin's id, and the key bindings' `DropPedal...` names don't.
- **When it's done:**
  - With RSMods and the Drop Pedal plugin installed, the game boots on the Steam and Learn & Play builds.
  - `RSMods_debug.txt` shows the plugin loaded and its patches committed, with no mismatch lines.
  - The pedal works through RS_ASIO and through the cable.
  - Installing a newer RSMods build over it keeps the plugin working without rebuilding it.

### 8. Documentation

- `DLL/Framework/README.md` and `DLL/ExternalMods/README.md` describe the binary route next to the source route
  and say when to pick which.
- The two design notes this plan builds on get their status updated.

**Done (2026-12-16).** `DLL/Framework/README.md` has a "Plugins" section: when to pick a plugin over a source
build, writing one with the SDK, the folder layout, the manifest dump, consent, verification and updates.
`DLL/ExternalMods/README.md` points at it, and both design notes say what is built.

### 9. Game state and the current song: `rsmods.game` (done)

v1 told a plugin only the phase (loading, menu, song) and when a song starts and ends. In-tree mods decide far more
from `GameState` and `SongTuning`: which screen is up, whether the song is paused, what is playing and in which
tuning. Without that a plugin acts everywhere or nowhere, or reads game memory itself and ties itself to the offsets
this ABI exists to hide. It is a new interface, so nothing in v1 changes and the conformance plugins stay valid.

`DLL/Plugin/include/RSModsGame.h` is the contract:
- `state` gives the screen group (`RSGameMode`), whether a pause menu is up and whether it is a multiplayer
  session. RSErr while the game loads.
- `song` gives the song key, the path, the tuning in semitones from E Standard and the detection reference in Hz.
  It answers in the song and in its pre-song tuner, where the tuning is the tuner's targets, so a plugin can act
  before the arrangement loads. RSErr otherwise, or while a read fails.
- The DLL reads the game once per tick on MainThread, before the mods tick, and only once a plugin has been given
  the interface (`DLL/dllmain.cpp`, `PublishGameToPlugins`). The calls return that reading.
- The screen groups come from the menu name through a table in `Framework/GameModes.hpp`. The mixer and the chords
  list keep the mode of the song they open over.
- The SDK wraps it as `ctx.State()` and `ctx.Song()`, returning `std::optional` of C++ structs.

Decided while building it:
- **The pre-song tuner is a mode of its own** (`RSModeSongTuner`), separate from the tuner in the menus. Drop Pedal
  needs that difference, and the song's tuning is known there.
- **`referenceHz` is a float.** `SongTuning::GetTrueTuning` floors to whole Hz, and one Hz at A440 is four cents,
  too coarse for a pedal that shifts by cents.
- **No `timeSeconds`.** Nothing asks for it yet, and it would be the one value that changes every frame.

Left out, each until a plugin asks:
- **A mode-changed hook.** A plugin compares `state` from one tick to the next. A hook would be an appended
  `RSModDesc` field, a minor change.
- **An event bus** (`rsmods.events` in the sketch), for plugin-to-plugin messages.
- **Notes, chords and the score.** These are per-note game structs that change between game updates, the same
  reason `Draw()` stays in-tree.
- **The song's title and artist.** The key identifies the song; the names need a read of the song's manifest.
- **Player 2's song.** `song` reads Player 1's arrangement and tuner.

### 10. Required interfaces beside the manifest fragment (done)

A plugin built for a newer RSMods asks `getInterface` for something an older host doesn't have, logs why, and
returns 0. That works, but only in the game, and only in `RSMods_debug.txt`. The configurator should say it first.

- **Recorded, not declared.** `DumpPluginManifest` already runs `RSModsPluginMain` against the host. The host
  notes every interface and major it returned non-NULL during that call and writes them to `<Id>.requires.json`
  beside the fragment: `[{ "interface": "rsmods.game", "version": 1 }]`. Authors write nothing, and the list can't
  drift from the code. An optional interface the plugin handles NULL for, such as `rsmods.imgui`, is NULL in the
  dump, so it isn't recorded.
- **A file of its own.** The fragment is a bare JSON array of settings, and every configurator already released
  reads it as one. Changing it into an object would break them. A new file is ignored by older configurators and
  older DLLs.
- **The loader** checks the list before `LoadLibraryExW` and skips the plugin with one log line naming what is
  missing. A plugin without the file loads as today.
- **The Plugins page** shows "needs a newer RSMods", naming the interface, and greys out the switch (it can still be
  switched off). Its settings are left out of the settings pages with the same reason. That is the main gain: the
  player sees it before starting the game.
- **Only the thread running `RSModsPluginMain` counts.** A call from a thread the plugin started, or a later call
  from a hook, isn't recorded. The configurator's list of what each release offers is tested against the headers
  in `DLL/Plugin/include`.
- **Minors aren't recorded.** A plugin checks fields with `Has` and copes; only a missing major stops it.

Open:
- A plugin that asks for `hud` v2 and falls back to v1 records v2 when dumped against a host that has it, and would
  be refused on an older host it can actually run on. Recording only the last major asked for under each name would
  fix that case, if it comes up.
- The SDK fetches every table it knows in `RSModsPluginMain`, so an SDK plugin records all of them, used or not.
  That is harmless while they all ship in the same release. An interface added to the SDK later has to be fetched
  on first use, or the SDK needs a way for a plugin to say which it needs.

### 12. A plugin feeding the input chain: the tap side of `rsmods.audio`

Audio Bridge's capture tap is what puts the guitar through the chain at all: it hooks the game's capture stream,
binds each stream to a player, and hands every buffer to `AudioInput().ProcessTap`. A plugin that can add a
processor but can't be a tap would have processors and no audio. Since v1 isn't released, the tap goes into
`RSAudioV1` itself rather than a later minor version: `prepareTap`, `processTap` and `releaseTap` after `tapLive`,
in `DLL/Plugin/include/RSModsAudio.h`.

How the host does it:
- **An `RSMod`, not an `RSCtx`.** The tap runs on the game's capture thread and the thread that opens streams, where
  no hook context exists. The handle `registerMod` returned lasts as long as the game.
- **The claim decides who taps.** Two taps on one input would run the same processors from two threads. Only a mod
  claiming `audio-input-tap`, the claim `audio-input.md` already asks a source tap to make, may prepare, and the
  registry keeps a second claimant from being Active.
- **The holder is an atomic per input.** `prepareTap` stores the mod and its channel count, `releaseTap` clears
  them, and `processTap` compares both before calling `ProcessTap`. That is two loads and two compares on the audio
  thread, and `ProcessTap`'s own in-flight count keeps a release safe.
- **Only while Active.** `prepareTap` runs on MainThread and refuses a mod that isn't Active. A mod becomes Active
  only after every mod's `onInitialize`, so the chain is complete before the first prepare fixes it, which the
  in-tree tap only promises in a comment.
- **Leaving Active releases.** When the holding mod stops being Active, by a fault or the player's switch, the host
  releases its inputs before the plugin's `onDisabled`, as `rsmods.hud` clears its lines. A tap still calling
  `processTap` gets zero and passes its buffer through.
- **A refused prepare closes the input.** The chain keeps an open stream's latency, so a failed re-prepare releases
  the stream rather than leaving it open and not live.
- **Nothing new on the audio side.** A processor's faults are still collected by `TakeFaults` on MainThread;
  `processTap` doesn't go through `Guarded`, which logs.
- **The SDK** wraps it as `RSModsSdk::InputTap`, from `Context::Tap()`: a copy of the mod's handle and the audio
  table that the mod keeps and uses from the capture threads, with `Prepare` returning the latency or nothing.
- **Tests:** `PluginHostTests` covers the refusals (from `onInitialize`, without the claim, another mod's handle, a
  different channel count), a buffer through the chain, release, and release on a fault. The frozen conformance
  plugins are unaffected: they check only that the host's table is at least as large as theirs.

What maps from Audio Bridge's `CaptureTap`: `PrepareRoute` becomes `InputTap::Prepare` from its tick, with the
result as the success check instead of `TapLive`; the `GetBuffer` hook calls `InputTap::Process` with its one mono
channel; `ReleaseRoute` and the release on rebinding call `InputTap::Release`. Its hooks on PortAudio's unmarshal
and on `IAudioCaptureClient::GetBuffer` stay its own, like the cable-engine detours, and its tap mod declares
`audio-input-tap`.

**Done (2026-12-17), portable side; not yet built with MSVC.**

## Risks

- **Two mods patching the same game code.** An in-tree mod's patches go through `MemUtil::PreparedPatchSet`,
  with byte checks and thread exclusion. A plugin's own detours don't, and the host can't see them. `ClaimsExclusive`
  arbitrates only what plugins declare. A later `rsmods.patch` interface over `PreparedPatchSet` would give plugins
  the same byte checks; v1 relies on declared claims and the patch-site byte checks in-tree mods already have.
- **Memory across the boundary.** Nothing allocated on one side is freed on the other. Strings are borrowed for
  one call, and ImGui gets the host's allocators through its interface.
- **Thread rules.** Every function's thread is part of its contract (sketch, "Rules"). The audio callback must
  not allocate, lock or fail, for plugins as for in-tree code.
- **Learn & Play and Wine.** The interfaces don't depend on the game build, so a plugin's own game addresses are
  its own concern, as they are for external mods. `LoadLibraryExW` behaves the same under Wine.
- **Reputation.** "An RSMods plugin was malware" damages the project as a whole. The consent switch, the
  unverified warning and the hash list in each release are the mitigation.
