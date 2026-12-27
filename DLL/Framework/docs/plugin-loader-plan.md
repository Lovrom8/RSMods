# Plugin loader: plan (2026-12-15)

> **Status: every step but 7 is built. Step 23 has what was tried in the game last.** This turns [`plugin-abi-sketch.md`](plugin-abi-sketch.md) (the interfaces) and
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
- **All of `Draw()`.** It hands out reverse-engineered game structs, so it stays in-tree. Step 43 has since added the draw calls
  themselves.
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
- **The second bar is met.** It asks for at least two outside authors who want to ship binaries, and more than
  Cheesewizard have asked to.

## Decisions to take first

1. **Go or wait: go** (2026-12-17). More than one outside author wants to ship binaries, so v1 is frozen at its
   first release rather than on one consumer's needs.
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
  setup program, and refuses a mod with keys outside its own `Plugin.<Id>` section.
- Portable tests drive a fake plugin compiled into the test, without `LoadLibrary`: hook order, `RSErr` to
  `Faulted`, settings round trip, ownership in the HUD, command and audio registries.

**Done (2026-12-15).**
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

**Done (2026-12-16), and tried in Learn & Play,** where it loaded the hook trial of step 17.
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

**Done (2026-12-16).**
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
which builds each with MSVC and clang-cl into `Binaries/` (committed, about 0.8 MB in all):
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
  - *Maps onto `rsmods.detection`:* the detection reference. It detours the game's reference builder (a naked stub
    with its own Steam and Learn & Play addresses) and writes the reference float for both players with
    `MemUtil::PatchAdr`. In a plugin that would be game addresses and unchecked writes outside `PreparedPatchSet`;
    step 11 moves both into the host.
  - *Not covered: Speaker Mode.* It hooks Wwise's Vorbis codec registration before Wwise registers its codecs and
    runs a helper exe to pre-render the song. Step 16's `rsmods.playback` is enough for shifting it live (step 18). The
    pre-rendering hasn't been tried in a plugin.
  - *Not covered: the overlay page,* which rests on its patch adding a row to Mod Settings. `rsmods.imgui`'s
    `registerMenu` is the plugin route. Of the other four patches, the two for the overlay's input and typing are
    covered by step 23 and most of the one for clicks reaching the game is in already. The one for draw interception
    needs upstreaming.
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
- **An event bus** (`rsmods.events` in the sketch), for plugin-to-plugin messages. Step 42 has since added shared numbers.
- **Notes, chords and the score.** These are per-note game structs that change between game updates, the same
  reason `Draw()` stays in-tree. Step 19 has since added the judged notes, copied out of those structs.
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

Optional interfaces and fallbacks:
- **`queryInterface` is the unrecorded lookup.** It returns what `getInterface` would but never records it. A plugin
  that can fall back from `hud` v2 queries v2 and asks for v1 through `getInterface`, so it is recorded as needing
  v1 only. Recording the last major asked for wouldn't do: dumped against a host with v2, such a plugin never asks
  for v1. `RSHost` gained it before v1 shipped, so no plugin has to check for it.
- **The SDK queries everything but `rsmods.mods`,** and asks through `getInterface` for what a mod names in `Needs()`. Until
  step 45 it asked for the whole v1 set.

### 11. Moving note detection's reference: `rsmods.detection`

Drop Pedal's Speaker Mode shifts the song's music and moves note detection with it, so the player plays the chart in
their own tuning. The game sets detection's reference once per arrangement: a builder function (Steam `0x004DCCB0`,
Learn & Play `+0xDD930`, byte-described as `LnpSites::kPitchReference`) turns the arrangement's cent offset into
`440 * 2^(cents / 1200)` and stamps it at `[detection + 0x135C]`. The pre-song tuner takes its targets from that
stamp. Drop Pedal detours the builder with a naked stub that adds its shift to the cent argument, and rewrites the
stamped float while a song is up. In a plugin that is game addresses, a hand-written stub and writes no byte check
covers, which is what the ABI exists to keep out of plugins.

On Learn & Play `SongTuning` already hooked the builder's entry to learn each route's detection object, and the
in-tree True Tuning mod (`Mods/TrueTuning.cpp`, built but no longer called) patches inside the same function. So
RSMods owns one hook on the entry, `ReferenceBuilderHook`, and both `SongTuning` and `rsmods.detection` go through
it. The interface is `RSDetectionV1` in `DLL/Plugin/include/RSModsDetection.h`: `setShift(ctx, player, cents)` and
`authoredHz(ctx, player, &hz)`.

How the host does it:
- **One hook, installed on first use.** A shift other than 0 installs it, or `SongTuning` does at startup on Learn &
  Play. The whole known function is byte-checked first: `kPitchReference` on Learn & Play, and on Steam the two runs
  without unknown absolute operands, the entry through the cent test and the reference constant through the stamp.
  An unknown executable gets no hook and `setShift` returns RSErr. The gateway is never freed.
- **The stub only records and adds.** `ReferenceBuilderStub.cpp` calls `ReferenceBuilderHook::Detail::OnBuilt`,
  which reports the object to `SongTuning` and to `Framework::DetectionReference`. That records the pair in an
  eight-slot lock-free ring and returns the cents plus the player's shift, so the game does its own maths, the
  -1200 bass octave included. `MemoryProtectionIsolated.ReferenceBuilderStub` in the framework unit tests runs the
  stub against a synthetic builder with a stack canary.
- **Players are told apart on MainThread.** Player 1's detection object is `SongTuning::PlayerOneDetection()`: the
  `ptr_trueTuning` chain on Steam, the route manager's confirmed object on Learn & Play. Any other object stamped
  after player 1's is player 2's. Until player 1's has been seen, a stamp counts as player 1's and is held, so an
  unexpected build can't break single player. That is Drop Pedal's rule, and `DetectionReferenceTests` covers it.
- **The live write is a data write.** Once a mod has shifted, each tick moves both players' stamps to the authored
  reference times the shift, after checking the stamped value can be that player's: no further from the authored
  reference than a shift may go (2400 cents), or 100 to 1000 Hz while that isn't known. It is heap data, not code, so
  it needs no `PreparedPatchSet`. An arrangement loaded before the hook went in was never recorded, so its stamp is
  taken as authored. Player 2's object is written only while the game's pitch manager still holds it.
- **The claim decides who may shift.** Only an Active mod declaring `tuning-controller` gets RSOk, so two plugins
  can't fight over detection. When that mod stops being Active its shifts go back to 0, as its HUD lines are
  cleared, and the next tick restores the authored references.
- **The SDK** wraps it as `ctx.ShiftDetection(player, cents)` and `ctx.AuthoredReferenceHz(player)`, and the
  configurator lists it in `PluginInterfaces.Offered`.
- **Tests:** `DetectionReferenceTests` for the shift, the players and the targets; `PluginHostTests` for the claim,
  the refusals, the hook installing once, and the reset on a fault.

Not in it:
- **Shifting the guitar's input.** Drop Pedal's Drop mode retunes the input audio and leaves detection alone; that
  already works through `rsmods.audio`.
- **Shifting the song's music.** Speaker Mode's Wwise codec hook stays the plugin's own (step 7).
- **True Tuning.** It still patches inside the builder on its own. If it is ever wired up again it becomes a
  caller: forcing A440 is a shift of minus the authored cents, except for the -1200 bass case.

**Done (2026-12-17).** The Steam byte runs come from True Tuning's site and the Learn & Play layout. On both editions the
reference builder was hooked and the probe's shift was accepted, with the song's reference read (2026-12-24). Whether the
shifted notes are judged right wasn't checked.

The pre-song tuner reads the stamp once, as it opens, so a shift set after it opens moves detection but not the
tuner's targets until it reopens. The contract says to set the shift before the tuner opens, which is what Drop
Pedal does, from the chart's tuning. Making an open tuner follow would mean finding where it keeps its targets.

Open:
- Player 2's identification is a heuristic. A misidentified object fails the plausibility check and is skipped, but
  the second player then plays at the authored reference until the next arrangement.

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

**Done (2026-12-17), not yet tried in the game.** The DLL builds with MSVC.

### 13. One file to share: `.rsmod` packages

Steps 3 to 6 load a plugin from a folder, but left getting the folder there to the player. Other mod managers settled
on one file that the author uploads and the player installs, so a plugin gets that too.

- **The format is the folder, zipped:** `<Id>/<Id>.dll` and what belongs beside it, named `.rsmod`. It has no metadata
  file of its own. The version and author are in the DLL, the settings and required interfaces in the files the dump
  writes, and a second copy of any of them could disagree. Unzipping one by hand into `RSMods/Plugins` works as well.
- **Only the configurator reads it.** The DLL still loads plain folders, so nothing is unpacked while the game starts,
  and DLLs in a package resolve as they always did.
- **Checked before it is installed** (`GUI.Core/Settings/PluginPackage.cs`): one folder with a plain id, nothing written
  outside it, a 32-bit `<Id>.dll`, and no interface this release lacks. It is unpacked to `Plugins/.staging`, which the
  loader skips, and then moved into place, so a refused or failed update leaves the working build alone.
- **Installing isn't consent.** A new plugin arrives switched off. An unreviewed build over a switched-on plugin would
  load without the player ever seeing the warning, so that asks first.
- **An update keeps files the package doesn't hold,** because plugins save their data beside their DLL. The old build's
  manifest and required interfaces go with it.
- **Community mods are told apart everywhere.** Their mods have a category of their own on the Mods page and name their
  plugin there and in Mod Settings. A fragment that reuses another mod's id is left out, or its settings would have
  shown on that mod's card.
- **Authors** pack with `Build/Pack-Plugin.ps1`, which dumps the manifest first.

**Done (2026-12-23).** Tests: `PluginPackageTests`, and the label cases in `PluginManifestTests`. The pack script has
run on Windows on a conformance plugin, and the configurator installs what it wrote.

Left out:
- **A list of plugins to download from inside the configurator.** It needs someone to host and curate it. The updates
  list already points at a plugin's own releases.
- **Opening a `.rsmod` by double-clicking it.** It needs a file association from the installer. Step 38 adds it.

### 14. Which game build runs

`rsmods.game` says it: `build` returns `RSBuildSeptember2022`, `RSBuildLearnAndPlayDec2024` or `RSBuildUnknown`. v1 isn't
released, so it is part of `RSGameV1` rather than a later minor version. It names exact executables, not editions,
because that is what a plugin's own addresses depend on. The RSMods version is no gate: a plugin depends on each
interface's major, which step 10 records.

**Done (2026-12-23), not yet tried in the game.** The DLL builds with MSVC and the new tests pass there.

### 15. Patching the game's code: `rsmods.patch`

Many in-tree mods work by changing bytes of the game's code. A plugin that did so itself would need its own page
protection, byte checks and restore, and RSMods couldn't see its patches. With `rsmods.patch` it describes the bytes and
the host does the rest. The interface is `RSPatchV1` in `DLL/Plugin/include/RSModsPatch.h`: `apply(ctx, group)` and
`revert(ctx, name)`.

The shape:
- **Sites are listed per build.** `RSPatchGroup` has a list for September 2022 and one for Learn & Play, since the
  compiler's output differs in more than addresses. A new build is an appended field, which an older plugin leaves at
  zero: no sites, so no patch. `RSPatchSite` has no `structSize` and is frozen like `RSStr`, so arrays of it are safe.
- **Bytes only.** A hook needs a gateway, saved registers and a rule for threads still inside the plugin. That is an
  interface of its own (step 17). The host can't tell that replacement bytes jump into the plugin, so the header
  forbids it.
- **Every byte is compared, addresses too.** Expected bytes are text, as RSMods' own sites are, and an address inside
  the game is `@` and its offset in the image. The host moves it to where the image is before comparing. So there is no
  way to skip a byte, and an in-tree patch that points such an operand anywhere else is refused, not overwritten.
  Replacements stay raw bytes, which a plugin may compute.

How the host does it:
- **The checks are portable** (`Framework/PatchGroups.{hpp,cpp}`): the build, the image's bounds, the bytes, and
  overlap with every group a plugin has in the game. The DLL provides the image, a safe read and the writer through
  `ProvidePatching`. Until then, as when a manifest is dumped, every patch is refused.
- **The writer is the in-tree one.** `PluginPatchWriter` wraps `SitePatch::PatchedSiteGroup`, so a group is one
  `PreparedPatchSet`: it checks the bytes again before writing and rolls back a write that fails part way. It doesn't
  stop the game's threads, as no code patch outside the allocator groups does.
- **Patches live as long as their mod is Active.** They may go in from `onEnabled`, which runs just before the mod
  counts as Active. The host reverts them before `onDisabled`, so nothing they point at is gone yet, and after a failed
  `onEnabled`, for which the registry calls no `onDisabled`. `onDisabled` and `onShutdown` can't patch.
- **Bytes that can't be confirmed are left alone.** If a write or a revert ends in neither state, the group stays on
  record so that nothing else patches its sites, isn't written again, and faults its mod when the mod is switched off.
- **Tests:** `PatchGroupsTests` for the checks; `PluginHostTests` for the mod's lifecycle; `PluginSdkTests` for the
  wrapper; `MemoryProtectionIsolated.PluginPatchWriter`, Windows only, for the writer on the production `MemUtil`.

Not covered:
- **An in-tree patch that goes in after a plugin's.** One that checks its bytes stays off. `MemUtil::PatchAdr` doesn't
  check them itself, so a mod that calls it without checking overwrites the plugin's patch, whose revert then leaves the
  site alone.
- **Expected bytes copied from a game that RSMods had already patched.** They match the patch, not the game. Take them
  from the executable without mods.

**Tried on an in-tree mod (2026-12-23).** The two-cable bypass, written as a plugin with the SDK, leaves the same bytes as
`TwoRTCBypassMod` and restores the same originals: on the page of a running Steam game, and on the Learn & Play bytes at
the addresses Windows gave the image. With both switched on, the second is refused. The first version had a mask that
skipped an address if it pointed anywhere inside the game. It patched a site whose operand `TwoRTCBypassMod` refused,
which is why addresses are now compared.

**Done (2026-12-23), not yet booted.** The DLL builds with MSVC and `MemoryProtectionIsolated.PluginPatchWriter` passes.

### 16. What the game plays: `rsmods.playback`

Porting a real mod showed what v1 lacked. SimpForShrimp's Audio Normalizer (issue 282) evens out the volume of songs
and previews. It was written against RSMods' source, with four detours of its own on Wwise. As a plugin its settings,
keys, HUD line and ImGui windows fitted the interfaces as they were. The port isn't part of RSMods yet. Missing were:

| What it needs | What it did in-tree | Now |
|---|---|---|
| The decoded music, to measure and scale | Detoured the Vorbis codec's registration, factory and decoder | `music` of `rsmods.playback` |
| The final mix | Detoured Wwise's output callback | `mix` |
| Pausing and restarting the song | Called Wwise with the song's event name | `pauseSong`, `restartSong` |
| The song whose preview is playing | Detoured `PostEvent` | `RSGameState.songKey` |
| Somewhere to save | A file beside the game | `folder` of `rsmods.mods` |

How the host does it:
- **One set of hooks.** The metronome already hooked the same decoder and output callback. Those hooks moved to
  `DLL/GamePlayback.cpp`, and the metronome listens to them, so nothing depends on who detours a function first. In the
  output callback plugins run first and the clicks go on top, so a plugin that turns the music down doesn't turn down
  the clicks.
- **`Framework::PlaybackChain`** splits a buffer into planar float blocks of at most 1024 frames, runs the processors
  whose mod is Active, and writes back only what changed. Nothing in it allocates or locks. 16-bit samples survive an
  unchanged round trip exactly.
- **A fault costs one mod, not the game.** Each processor runs under SEH of its own: one that crashes is switched off with its
  mod, and the other plugins and the metronome go on (step 35).
- **A pause belongs to a mod.** The host resumes the song when the mod that paused it stops being Active, as it clears a
  mod's HUD lines, so a faulting plugin can't leave the game silent.
- **No preview event.** The song key changes when a preview starts, and a mod that asks for fast ticks sees that within
  about 33 ms. Whether that is early enough for the start of a preview hasn't been timed in the game; if it isn't, a
  detour on `PostEvent` can publish the key at once without changing the interface.

The song key isn't cleared when a preview ends or a menu closes. The normalizer tells a preview by the stream that starts
with the change, so that didn't matter to it.

`folder` is the first function added to `rsmods.mods`, and it landed where `ConformanceFuture` had its invented one. That
one now comes after a gap of 32, and only that plugin was rebuilt.

**Done (2026-12-23), not yet tried in the game.** The DLL builds with MSVC, and `PlaybackChainTests` and
`PluginHostTests` pass there. The metronome's move to the shared hooks hasn't run in the game either.

### 17. Hooking the game's code: `rsmods.hooks`

`rsmods.patch` can't run a plugin's code. With `rsmods.hooks` the plugin gives an address, its bytes and a C function.
RSMods places the jump, hands the function the registers and continues where it says. How it works, its limits and what is
left to check are in [`plugin-hooks.md`](plugin-hooks.md).

**Done (2026-12-23), and tried in Learn & Play.** Three of RSMods' own hooks ran there as a plugin without a mismatch; the
September 2022 build hasn't been booted with it. `PluginHookIsolated` runs the production stub on x86 code on Windows.
`HookPointTests`, `HookGroupsTests`, `PluginHostTests` and `PluginSdkTests` cover the rest on every platform.

### 18. What a trial port of Drop Pedal lacked

Drop Pedal's source (commit `9a1ee35`) was moved onto the interfaces once, as a trial that isn't shipped or committed, to
see whether step 7 can be done with what there is. It can. About 3,700 lines ran unchanged. What had hooked the game
itself went onto `rsmods.detection`, `rsmods.playback` and `rsmods.hooks`; the last taps the guitar at the two places
where the game's PortAudio code has just received a packet, which doesn't touch what RS_ASIO patches. Four things were
missing:

| What it needs | Why it couldn't | Now |
|---|---|---|
| Ctrl with a key, for Player 2 | The SDK's `BindKey` dropped the key event | A key action may take the `RSKeyEvent` |
| Keeping the tuning picked in its window | `rsmods.settings` only read | `save` of `rsmods.settings`, `ctx.Saver()` |
| Errors that look like errors in the log | `log` has no level | `logAt` of `rsmods.mods`, `ctx.Log` with a level |
| The song's tuning while it loads | `song` answered nothing between the tuner and the song | It keeps the tuner's reading until the arrangement can be read |

How the host does it:
- **A save goes the way of the in-game settings window** (`SettingEdits`): applied on MainThread, then written to
  `RSMods.ini` by the game, or by the configurator while it runs and owns the file.
- **A mod saves only what it declared in its own section,** and only a value its declaration allows, so a save can't
  change another mod's settings.
- **`Framework::GameModes::SongFollower`** decides which song is reported. None of the game's screens is a loading
  screen, so it doesn't look for one: from the tuner on the reading stands, until the arrangement is read, the player is
  back on a screen where songs are chosen, or the song key changes.

Both functions are appended, so v1 stays v1: a plugin built before them runs as it did, and the SDK copes with a host
that lacks them.

**Done (2026-12-23), not yet tried in the game.** `PluginHostTests`, `PluginSdkTests` and `SongFollowerTests` cover it on
every platform. Which menu name the game gives while a song loads hasn't been seen, only that the rule doesn't depend on
it.

### 19. Which notes were hit: `rsmods.notes`

The game's Lua scripts aren't told when a note is judged, and RSMods itself only read running totals. One native function
reports every hit and miss, in both builds, so the host hooks it once (`Mods/NoteJudgedHook.cpp`) and hands each note on.

- **A listener, not a hook of the plugin's own.** The game's thread only copies the note into a queue. The listener runs on
  MainThread with a context, so it may log, allocate and set HUD text.
- **Notes come before `onTick` and before `onSongExit`,** since the registry reports a song's end before it ticks.
- **The hook goes in with the first listener.** Without one, a release build leaves the game's scoring alone.
- **`counted` is the game's own rule:** a note the chart marks as ignored, or one outside every phrase, isn't in its totals.
- **Left out:** the technique flags, whose bits are the game's own, and the game mode, which `rsmods.game` has.

**Done (2026-12-23); the interface hasn't been tried in the game.** The hook has, on both builds: its counts matched the
game's totals in Learn a Song and Score Attack. Split screen and Guitarcade haven't been tried. `NoteJudgedTests`,
`PluginHostTests` and `PluginSdkTests` cover the rest on every platform.

### 20. Song time and jumping back

`songTime` and `seekSong` are appended to `rsmods.playback`, for practice tools such as bookmarks. A seek is the one the
Rewind key and `restartSong` make: Wwise's `SeekOnEvent`, then the game's boundary for greyed notes.

- **Backward only.** What the game does with notes a forward jump skips hasn't been seen.
- **Learn a Song only,** as for the Rewind key, so a jump can't add to a Score Attack run.
- **The game's own `GRGame_SongSeek` doesn't help.** Its Lua function checks its argument and returns, in both builds.

**Not yet tried in the game.** `PluginHostTests` covers what the host refuses.

### 21. The game's objects: `rsmods.objects`

The game keeps the fret numbers, the venue and its lights as objects with named settings, which its own Lua scripts can
change. A plugin says what it wants, and the host makes the same native calls those scripts end in.

- **The host holds the changes.** They are applied on the thread that runs the game's scripts, never on the plugin's. The
  host also remembers the game's values, so a mod that stops can't leave anything behind.
- **Objects off the game's list count too.** The game stores used beat lines and takes the same ones out again, with the
  size they had. The host knows them by their id, so a change doesn't pile up and is also undone in the store.
- **By kind, not by object.** The game creates and parks objects all the time, so an id is stale within a song.
- **Relative to the game's value.** Asking twice changes nothing, and two mods' changes combine.
- **Only a few settings:** `Scale`, `Position`, `Rotation`, a camera's `FOV`, and the lights' `DiffuseColor` and
  `AmbientColor`. The game also accepts the fog's colour, but nothing changed on screen.
- **A surface's colour isn't a setting.** It is the glow of each material in the object's model, found the way the game
  recolours one. Every material gets its own colour back.
- **The highway's camera moves by its rail.** The game glides it from where it is towards a place between two settings, so
  a change of its `Position` was added again on every pass. `Position` changes both ends of the rail instead.
- **Hiding is a size of 0.** The game accepts `IsVisible` on the fret numbers and still draws them. It hides its own
  spares by parking them far below the stage.
- **Objects the game moves itself only change size,** through the function the game resizes them with, since it never looks
  at their settings.
- **What the game draws many at once is resized the same way.** The notes, gutters and beat lines in play are copies that
  hang under the object's own model, so they follow its size. They share one copied material for the whole batch, so
  recolouring them is left out.
- **Both builds.** Learn & Play's functions were found by their code, with the same object layout and setting ids.
- **Setting ids come from the game's own list of names.** A setting's description holds a text too, but not its name.

**Tried in the September 2022 game (2026-12-23):** hiding and turning the fret numbers, hiding the venue, whose back wall
stays, recolouring fret numbers and fret bars, the camera's field of view and place, and resizing the notes, gutters and
beat lines in play. Not tried: anything on Learn & Play.
`ObjectChangesTests`, `ObjectReadsTests` and `PluginHostTests` cover the rest on every platform.

### 22. Fades of the whole picture: `rsmods.screen`

The game fades its saturation and a tint of the picture there and back, for its own menus and scenes. A plugin asks for one
fade, and the game runs it to the end.

- **Nothing to undo.** A mod that stops leaves at most the rest of one fade, which is why it may last a minute at most.
- **One at a time for each effect.** The game may take the picture's current state as the one to come back to, so a second
  fade started in the middle could leave a tint behind.
- **The host shows them with the game's colour filter.** The game counts its fades in its colour correction, whose shader
  doesn't use those numbers. A separate filter has shaders for exactly these two effects, but nothing in the game was
  found to switch it on. The host copies the numbers to it on every frame of a fade, then switches it off.
- **Grey wins over a tint.** With both at once the filter adds the colour first and then takes all colours away.
- **Left out:** bloom, depth of field and colour grading, whose numbers aren't understood yet.

**Tried in the September 2022 game (2026-12-23):** the filter changes the stage behind the highway, not the notes, the
fretboard or the text. Measured on screen, it adds its colour to the picture and multiplies the brightness, so the 1 that
means "as usual" in a fade is an added 0. Grey, tints both ways and the return to the usual picture all work. On Learn & Play
the probe's fade to grey and back works (2026-12-24).
`ScreenFadesTests` and `PluginHostTests` cover the rest.

### 23. Last changes before v1

What would need a new major later, or would be awkward to append, went in while v1 was still open.

- **Input for overlays.** `rsmods.imgui` gained `claimInput`. An overlay calls it in each frame in which it has a window that
  takes clicks and typing; without it, both went to the game while the F9 menu was closed.
- **The device.** `rsmods.imgui` gained `device`, so an overlay can make its own textures.
- **ImGui 1.93.1**, from 1.85. An upgrade is a new major of `rsmods.imgui`, so it is cheapest before the first release. The
  new version bakes font sizes as they are drawn, which took the atlas rebuilds out of the host.
- **Sizes as requirements.** `getInterfaceSized` returns NULL when the host's table is too short, and the size goes into
  `requires.json`. Without it, a plugin that can't do without an appended function loads on an older host and fails there.
- **Settings from newer headers.** A heading the host doesn't know is ignored with a warning, so a later RSMods can add
  some without older ones refusing the plugin's settings.
- **`getString` reads numbers** as text too, instead of returning an empty string.
- **Songs without a reference pitch.** `rsmods.game` reports the song in Disconnected mode, with `referenceHz` 0. The game
  has no reference there, and until the probe ran nothing about the song was reported either.

`ConformanceGame` covers the nine interfaces the other conformance plugins don't, through the production patch and hook
writers.

`Build/Pack-Sdk.ps1` packs what an author builds against into one zip, and CI builds the example from it. The example,
`Plugin/Examples/Probe`, uses every interface once in the game and reports what worked, so one session on each edition checks
a release's interfaces.

**The probe on Steam (2026-12-23), in Disconnected mode.** Settings, the patch, the hook, ImGui with its texture and typing,
playback with pause and seek, the objects and the fade all worked. The judged notes and the detection shift need a guitar and
are still open, as is the guitar input, which needed a plugin that feeds it. Step 31 changed that.

**The probe on Learn & Play (2026-12-23), also in Disconnected mode.** The same worked, and the song was reported without a
reference, but playback processors were refused: the Detours library couldn't hook Wwise's codec registration there. The
playback hooks now go through `MemUtil` like the others. The music decoder is hooked in its vtable, at a known address on both
builds, so nothing depends on being in place before the game registers its codecs.

With those hooks and a guitar connected, everything passed on both editions except the guitar input.

**The probe with RSMods reading the guitar (2026-12-24).** Nothing failed on either edition, and the fades show on Learn & Play
too. The guitar went quiet when the probe muted it; which edition that was isn't recorded. The heard note and the refused call
passed on both.

**To do before the release:** if the headers change again, refresh `PluginConformance/v1/` and rebuild the conformance plugins
with both compilers.

### 24. A plugin that crashes the game

A plugin that crashed while loading did so on every start, until the player found out which one it was and switched it off.
Now the next start leaves it out.

- **A record of what the plugin is doing.** `RSMods\Plugins\<Id>.run` is mapped into memory (`Framework/PluginRun.hpp`). The
  host marks each call into the plugin there and clears the mark after it. Windows saves a mapped file when its process
  dies, however it dies, so a mark that is still there means the game stopped inside the plugin.
- **Not an exception handler.** One would miss `abort`, a full stack and a hang the player ends, and the game may install
  its own.
- **By build.** The record holds the DLL's SHA-256, so a fixed build loads without the player doing anything.
- **The switch stays as the player set it.** The Plugins page says what happened and offers "Try again", which deletes the
  record. The page can tell a crash from a plugin that is running, since the game keeps the file open.
- **A close isn't a crash.** Once the game is closing, nothing more is held against a plugin.
- **It can blame the wrong one.** If the game crashes by itself while a plugin happens to run, the plugin is left out. Calls
  are short, so that is rare. The audio threads are left out of the record because there it wouldn't be.
- **Not covered:** crashes on a plugin's own threads, and those that a plugin's writes cause later. A hook of `rsmods.hooks`
  and the audio processors are caught as they crash, so they need no record.

`PluginRunTests` and `PluginRunRecordTests` cover the record and `PluginCrashIsolated`, Windows only, a process that ends
inside a plugin.

### 25. Reads that can't crash the game: `rsmods.memory`

A plugin could always read the game through plain pointers, and a pointer the game had freed took the game down. Following a
chain safely took a check at every step, which each author had to write.

- **Three functions:** `locate` finds a place in the executable, `follow` walks a pointer chain and `read` copies bytes. They
  are the reads RSMods' own mods use, `MemUtil::TryReadBytes` and `GameMemory::FollowChain`.
- **Both builds' addresses in one call.** Learn & Play is relocated, and an address of one build means nothing on the other.
  `locate` takes both, as patch and hook groups list both, so a plugin can't use the wrong one.
- **Any thread, without an `RSCtx`.** The place that needs it most is a hook's callback, which has neither a context nor the
  right to allocate, lock or log. So a failed read isn't logged either: the plugin gets RSErr and decides.
- **No writes.** A write to the game's data can break it long after, where nothing points back to the plugin, and nothing
  would undo it when the mod stops, as the host does for patches and objects. It would be an interface of its own, if a plugin
  needs one.
- **What it can't catch:** an object that was freed and used again still reads. The plugin has to know what it looks at.

`PluginHostTests` covers the rules on a fake game and `PluginMemoryIsolated`, Windows only, the DLL's own read on memory that
is freed meanwhile. The probe checks the song clock, reached through a chain, against `rsmods.playback`.

### 26. Switching RSMods' own features: `rsmods.features`

A plugin that got in the way of a feature of RSMods', or replaced it, could only ask the player to switch it off. Exclusive
claims settle that for the few resources both sides claim.

- **A hold, not a save.** The plugin's value lies over the player's in `SettingsStore`, which every mod already reads, so no
  mod had to change. `RSMods.ini` keeps the player's. If a plugin could save, removing it would leave settings behind that
  nobody remembers changing.
- **The two places that need the player's own value ask for it.** `SettingEdits::ReapplyPending` compares memory with the file
  under `PlayersValues`, or a hold could be written to it.
- **On/off settings only.** Most mods decide with one switch whether they run. Colours, numbers and keys stay the player's.
- **Each switch says whether it can be held,** in its declaration. One read only at startup would report success and do
  nothing.
- **First come, first served,** and a hold is shared by plugins that want the same. Priorities would let a later plugin change
  what an earlier one relies on.
- **The player has the last word.** Changing the setting anywhere ends the hold, for the rest of the run, or a plugin that asks
  on every tick would win it back.
- **The feature's key counts as asking for it back,** but only where it would have done something with the player's own
  settings, so typing in the song search ends nothing. It doesn't count when the plugin binds the same key, as one that
  replaces the feature will.
- **The configurator doesn't show a hold.** It knows `RSMods.ini`, not the running game.

`SettingsStoreTests`, `CommandRouterTests` and `PluginHostTests` cover it, and the probe holds one switch in the game.

### 27. Reaching the main menu: `onMainMenu`

Plugins knew loading, menu and song. The menu phase already starts with a dialog the game may show before its main menu, so a
plugin that wanted to act once the game is up had to guess.

- **A hook of the mod's, not an interface.** It is the first field `RSModDesc` gained since the headers were frozen, so
  `registerMod` now reads only what the plugin's `structSize` covers and leaves the rest empty.
- **Once per activation, not per run.** RSMods takes a mod's patches out when it stops, so a mod switched on again has to
  apply them again.
- **No event for the intro movie.** Ultrafast Load, which is on by default, removes it.

### 28. Updating a plugin from the configurator

The updates list knew when a plugin had a newer release, but only opened its page. When that release carries `<Id>.rsmod`,
the list and the Plugins page now show a button that downloads and installs it.

- **It goes through the same install as a file.** The package is checked, what the plugin saved is kept, and an unreviewed
  build that would replace one that is switched on is asked about first.
- **The package has to hold the same plugin,** so a release can't bring in another one.
- **Nothing updates by itself.** A plugin runs code in the game, so each new build stays the player's decision.

### 29. A starting point for plugin authors

The probe uses every interface, which makes it a poor first read. `Build/New-Plugin.ps1` creates a plugin from
`DLL/Plugin/Template/`: one small mod, its version info, and a GitHub workflow that builds it and publishes a release per tag.

- **The SDK package carries RSMods' own DLL.** Packing a plugin runs its `DumpPluginManifest`, so with it one download is all
  a plugin's workflow needs. `windows.yml` attaches the package to each new version's release.
- **The workflow refuses a tag that doesn't match the DLL's version,** since players would then be offered the same update
  forever, or none.
- **CI creates, builds and packs a new plugin from the package** (`Pack-Sdk.ps1 -VerifyBuild`), so the template can't fall
  behind the SDK.

### 30. What the song holds: `rsmods.chart`

Several requested mods need to know what comes next: a tab view, a note overlay, waiting for the right note. Plugins only
learned of a note once it was judged.

- **The game keeps the arrangement file's records as they are,** so nothing had to be hooked. The metronome, the missed note
  dots and the chart speedups already read them; `GameReads/ChartReads.hpp` reads all of it in one place.
- **A copy, not pointers.** The game frees a chart when the song ends, at a moment no plugin can know.
- **Read once, after two ticks that saw the same vectors.** The game makes them before it fills them. Every index and time is
  checked, and a chart that changed while it was read is dropped.
- **Only once a plugin asks for a chart.** The SDK fetches every interface for every plugin, so having the table says nothing.
- **Each phrase at its hardest level.** That is the whole song, and the same for every player. Which level the game shows
  right now is the player's state, not the chart's, and has functions of its own (step 35).
- **The technique bits are RSMods' own,** so plugins don't depend on the file's.

The places of the levels, chords and sections come from the September 2022 build. On Learn & Play they are taken to be the
same because the vectors around them are, and the probe read a plausible chart there (2026-12-24).

### 31. The guitar without a tap of one's own

A plugin could process the guitar, but only if another one read it from the game. In the September 2022 trial of Drop Pedal
that reader got nothing: of the three places where the game's PortAudio takes a capture packet, it hooked the two that no
packet passed there.

- **RSMods is the tap now** (`GuitarInputMod`), so any number of plugins can process the guitar and none needs a hook for it.
- **One hook, further along.** All three places end in the callback the game gives PortAudio. It gets mono float together with
  the game's input object, which names the player. The code is the same in both editions. `audio-input.md` has the rest.
- **The tap side of `rsmods.audio` stays** for a plugin that reads the guitar another way. Its claim beats RSMods'.
- **The probe checks it:** it counts packets, then mutes the guitar for three seconds in a song and asks whether it did.

**Done (2026-12-24).** `GuitarFeedTests` covers the streams and whose input is whose, and `AudioCrashTests`, Windows
only, a processor that crashes. In the game the guitar sounds normal on both editions, and it goes quiet when the probe mutes
it, so a plugin's changes are heard. RS_ASIO and two players need a session of their own.

### 32. The note being played: `heard` in `rsmods.detection`

A tuner, a scale trainer or a mod that waits for the right note has to know what the player plays when the chart has nothing
to judge. RSMods read the note for Guitar Speak and Show Current Note, but a plugin couldn't ask for it.

- **One reader for both,** `GameReads/HeardNoteReads.hpp`. Guitar Speak still takes the note however unsure detection is of
  it, as before. A plugin gets it under the conditions the game's own scripts use: loud and certain enough, and the same in
  two readings in a row.
- **The pick is what Guitar Speak doesn't have.** The detector keeps its recent readings and marks those where a string was
  picked. Without that, a note that rings on looks like one played again.
- **A number for each pick, not a time.** The detector's clock is its own and starts again with a new detector, so the host
  counts the picks and says how long ago the last one was.
- **Nothing is hooked,** and the game is read only when a plugin asks. The game code these places come from, its scripts'
  own note check, is the same in both editions.

**Done (2026-12-24).** `HeardNoteReadsTests` covers the reader. A trial plugin that stopped a song at each note until it was
played read the same memory by itself, and that worked on September 2022. So do `heard`, in the probe, and Show Current Note
through the shared reader. On Learn & Play the probe heard notes too.

### 33. Calls from the wrong thread

The headers say which thread each function belongs to, but nothing held a plugin to it. A call from an audio thread or a game
hook read and changed `MainThread`'s data while `MainThread` used it, and the crash that followed at some later moment looked
like RSMods' own.

- **One rule covers it.** A function that takes an `RSCtx` belongs to `MainThread`; so do `registerMod` and `prepareTap`. Their
  table entries go through `OnMainThread`, which compares thread ids and otherwise returns `RSErr`, 0 or null.
- **Nothing is logged on the wrong thread,** since that may be an audio thread. `RefusedCalls` keeps the function and the
  address that called it in fixed slots, and the next tick logs each once, with the name of the plugin's DLL.
- **Before v1, because it can't come after.** A plugin that calls from the wrong thread and gets away with it would break.
- **Not covered:** a context kept and used later on `MainThread`, `releaseTap` on its own audio thread, and the functions of
  `rsmods.imgui` that belong to the render thread.

**Done (2026-12-24).** `PluginHostTests` calls every such function from another thread, and `RefusedCallsTests` covers the
slots. The probe makes one such call and says so in the log first. On both editions it was refused, and the log named the
probe and the function.

### 34. Show Current Note on the SDK

None of RSMods' own mods used the interfaces it offers, so a gap in them showed only once a plugin's author ran into it.

- **The mod is an `RSModsSdk::Mod`** and includes nothing of RSMods' but the SDK. `SdkModRegistrar` registers it through
  `rsmods.mods`, where `ModRegistrar` would have, so the manifest keeps its order.
- **It stays one of RSMods' own.** The host marks it as built in: its settings remain in RSMods' sections, and plugins can hold
  it like any other feature.
- **It shows what `heard` gives.** Before, it showed the detector's newest guess, however unsure. Now a note has to be loud and
  certain enough, and the same in two readings in a row.

**Done (2026-12-24).** `ShowCurrentNoteTests` runs it through the host and compares its settings with `mods.manifest.json`. In the
game it came up by itself where it had been switched on before, and it showed the notes: in the menus and a song on Learn & Play,
in the menus on September 2022.

### 35. Three limits taken out before v1

- **A crash in an audio processor costs one mod.** Until now it switched off that kind of processing for every plugin. The
  guard is around each processor instead of around all of them, and the crash faults its mod as any other fault does.
- **What the player is shown:** `levels` and `shownNotes` in `rsmods.chart`. The game keeps the level of each phrase beside the
  chart, in the player's own object, and picks the notes to show by it. A number that changes with the levels tells a
  plugin when to read again.
- **"Was this chord just played?":** `chordPlayed` in `rsmods.detection`. The game's own function for it allocates memory of the
  game's, so RSMods reads the same detector readings and applies the same rules. It can't name an unknown chord,
  because the game's detection only ever checks for one it is told.
- **`ConformanceGame` covers all of v1 now,** with the memory, feature and chart interfaces, which it didn't have.

Both places were found by reading the code of the two editions, where it is the same.

**Done (2026-12-24).** The probe checked all three on both editions, in the same song:
- **Audio crash:** the mod that crashed on purpose was switched off, and the probe's own processor went on hearing the mix.
- **Shown notes:** all 40 notes the game judged were among the shown ones, and no shown note went unjudged. On Learn & Play the
  song was only partly levelled up, 499 of its 546 notes, and the levels moved three times meanwhile. On September 2022 it was at
  its full level, where the shown notes are the whole chart.
- **Chords:** every chord the game counted as hit was heard, 10 on September 2022 and 11 on Learn & Play, and none of them also
  a semitone up.

### 36. Exceptions in audio code

The host catches what a plugin's audio code throws, but the SDK declared those functions `noexcept`, so an exception ended the
game before the host saw it. The audio threads aren't in the crash record either, so the plugin ran again at the next start.

- **`RSAudioResult`** is what `process` of `rsmods.audio` and `music` and `mix` of `rsmods.playback` return: changed, unchanged
  or failed. Failed is handled as a crash. It had to come before v1, since until now anything but 0 meant changed.
- **The SDK catches the exception** and returns `RSAudioFailed`, as it does for a hook. Its functions are no longer `noexcept`.
- **Not covered:** a function the author marks `noexcept`, and `LatencyFrames`, which has no way to report a failure.

`PluginSdkTests` covers the SDK, `PluginHostTests` a throw in the guitar and in the music through the whole host, and
`AudioCrashTests`, Windows only, that a crash still gets through the SDK to the host's guard. Not tried in the game.

### 37. Packages from mod sites

A site such as Nexus Mods hands players a `.zip`, which "Install from file" didn't list.

- **A `.zip` is read like a `.rsmod`,** which is a zip already. One with a `.rsmod` in it installs that and ignores what is
  beside it, so an author can add a readme. It goes one level deep, and a zip with several plugins is refused.
- **A plugin's own DLL decides first,** so a plugin may ship a `.rsmod` among its files without it being installed instead.
- **Dropping the file on the Plugins page** installs it as picking it does, with the same checks and the same question.

Left out: one-click installs from a site.

`PluginPackageTests` covers the packages.

### 38. Opening a package from Explorer

- **The installer registers `.rsmod`** for the current user, which needs no administrator (`Installer.Core/PluginFileType`).
  There is no switch for it, since nothing else uses the extension. Without an uninstaller, the entry stays behind when a
  player deletes RSMods.
- **The configurator installs the file it is started with,** on the Plugins page and with the same checks and question as
  any other install. A new plugin still arrives switched off.
- **One window.** If RSMods is already open, the second instance hands it the path over `WM_COPYDATA` and exits
  (`PluginFileReceiver`). An older RSMods doesn't answer, and then the new one opens as before.
- **Opening another file while RSMods starts** works too, since it takes a few seconds to show. The second instance knows
  of the first by a named mutex and waits for its window, and the packages are installed one after another.
- **One file at a time.** Explorer starts a program once per selected file, so the entry is offered for a single file only.
- **Not `.zip`,** which belongs to the player's archive program.

`PluginFileTypeTests`, Windows only, covers the registration.

### 39. Showing a plugin's settings

The configurator reads the plugins' settings once, when it starts, so a plugin that was just switched on had none to change
until the player closed and reopened RSMods.

- **A button that restarts RSMods** is on the Plugins page while the settings shown elsewhere are out of date. It asks
  what closing the window asks, so unsaved changes and running jobs are safe.
- **Only when something changed.** The settings read at startup are compared with what a new start would read. Switching a
  plugin on and off again, or one without settings, asks for nothing.
- **Not a reload in place.** Every settings page is built from that one list, so each would have to be rebuilt.

`PluginManifestTests` covers the comparison.

### 40. Review before v1

A read of the headers, the host and the game-side code for what can't be corrected once v1 is out.

- **Fields only a newer plugin knows become zero,** as the ABI rules said. The host left them as they were, in single structs
  and in lists, and a released host would have kept doing so.
- **`hud.set` returns an `RSResult`.** Anchors are append-only, and a plugin couldn't tell that an older host lacks one.
- **`bindSetting` and `bindKey` return `RSErr` for a duplicate,** which was dropped while the plugin was told it was bound.
- **Processors are told apart by their functions too,** not only by `self`, which C plugins may leave NULL.
- **A mod that is stopping can't pause the song, shift detection or take the tap,** and a song paused in a failed `onEnabled`
  goes on.
- **A mod is off only once its `releaseTap` is through.** One still closing the input on a capture thread would have closed it
  under the next tap.
- **A failed hook faults its mod even when the mod removed it since.** Removing the group dropped the failure.
- **A shift of note detection is at most 2400 cents either way, and is always undone.** A stamp far from 440 Hz no longer
  counted as a reference, so it stayed when the shift went back to 0.
- **Player 2's stamp is written only while the game's pitch manager holds the object.** The game frees it with its song.

`PluginConformance/v1/` has the changed headers and both compilers' plugins are rebuilt. The C ones now fail their tick when
`hud.set` refuses a line.

**Left as they are,** since what they do in the game wasn't settled by reading:
- A mod that paused a song still counts as its pauser once that song has ended, and resumes whatever song is playing when it
  stops. A pause submenu may leave the song phase with the song still loaded, so the end of the phase can't clear it.
- A plugin is taken for one that crashed the game when the game exits without `WM_CLOSE` while the plugin runs.
- `ScreenFades` times a fade by the clock, so after a stall of over half a second it may accept one while the last still runs.

`PluginHostTests`, `PluginSdkTests`, `HookGroupsTests`, `DetectionReferenceTests` and `HeardNoteReadsTests` cover the fixes.

### 41. Show Song Timer on the SDK

The second of RSMods' own mods to move, after step 34. It has what the first didn't: a key, a choice between two modes, and
state that follows the song. Its settings are the same in the manifest.

What the interfaces lacked:
- **The song's time outside the song phase.** `songTime` refuses there, while the mod read the player's clock wherever the game
  had one. With the key in manual mode it could also show a time in lessons and Session Mode, which it no longer does.
- **A line in the log for a key press.** `RSKeyBinding` has `logMessage`, but the SDK's `KeyOptions` doesn't pass one on. The mod
  logs from its action instead.

`ShowSongTimerTests` runs it through the host and compares its settings with `mods.manifest.json`. Not tried in the game yet.

### 42. One plugin reading another: `rsmods.shared`

Audio Bridge's Note by Note and external amp have to know how far its Drop Pedal shifts the guitar. As separate plugins they
couldn't ask: nothing passed from one plugin to another.

- **Named numbers, not functions.** A mod publishes them and another reads them by the mod's id. A table of functions would
  tie two authors' releases together and need its own rules for lifetime and threads.
- **They go with the mod,** before its `onDisabled`, so nobody acts on a shift that no longer happens.

`PluginHostTests` covers it.

### 43. Draw calls: `rsmods.draw`

Note by Note hides and redraws parts of the highway. For that its fork patched our draw interceptors, to hand over the call's
arguments, where in the game it came from, and a way to issue it again. That patch is in RSMods now, and plugins get the same
through `rsmods.draw`.

- **Decided per draw, with C data only.** The plugin gets the arguments and the device. Our mesh signatures and texture
  checksums stay ours, since both may change.
- **One struct for all four draw functions, split by what a plugin can change.** `RSDrawCall` holds the arguments, which
  Direct3D 9 has fixed. `RSDrawContext` holds what RSMods adds, and can grow at its end. A callback per function would work
  too, but a plugin that watches several would write each decision, and each redraw, once per function.
- **`draw` stands in for undo hooks.** A plugin that needs other device state for one draw sets it, draws, puts it back and
  returns `RSDrawHide`.
- **The caller is written as addresses in `rsmods.hooks` are,** so one constant per build works in both.
- **Left out until someone needs it:** replacing a texture, which the device does already, and the events around the draws.

`PluginHostTests` and `DrawRegistryTests` cover it. In the game the probe repeated a draw on September 2022 (2026-12-25). Not
tried on Learn & Play.

### 44. The game's sound devices, left out of 2.2

Audio Bridge gives the game sound devices of its own, which play through the player's real ones with less delay. To do that it
changes the game's call for Windows' device list and wraps the function that opens a stream. `rsmods.devices` was built for it
and taken out again: no plugin has replaced the devices with it, and a released interface can't be corrected. Adding it later
breaks nothing, and until then Audio Bridge can keep its own patch there. The commit "Let plugins replace the game's sound
devices" has the code.

On September 2022 the game did ask the probe, 0.6 seconds after the probe was switched on (2026-12-25). The probe left it the
devices it had, so that shows a plugin is in time there, without much to spare, and not that the game plays through its devices.

- **RSMods has to own the call.** The copy protection rewrote it, so `rsmods.hooks` can't take it (`plugin-hooks.md`), and RS_ASIO
  changes the same bytes, so RSMods' change goes on top of that one.
- **One call, not two.** RS_ASIO and Audio Bridge change a second one, but that one asks for Windows' management service. A third,
  Wwise's, only listens for device changes. Both were read in the images of the two editions.
- **Opening a stream needs nothing new.** `rsmods.hooks` can wrap that function. Only its rule against waiting was in the way,
  and that now depends on the site.
- **One provider at a time,** since two sound engines can't both be the game's devices.
- **To prove first:** that a plugin is there before the game asks, on Learn & Play too and over repeated starts, and that the
  game plays through what it is given, with and without RS_ASIO.

`ConformanceGame` and the probe use the interfaces of steps 42 and 43.

### 45. A plugin needs what it names

The SDK asked for every interface, so each plugin was recorded as needing all of them. Retiring one would have shut out every
plugin built with that SDK, and rebuilding with a newer one shut out older hosts.

- **`Needs()` on a mod,** in the style of `ClaimsExclusive()`. The SDK queries the rest, and its calls already cope with a
  missing interface. This had to come before v1, since the SDK is compiled into each plugin.
- **Forgetting it is the risk.** Such a plugin loads on a host without the interface and does nothing there, where it used to be
  left out. So the SDK logs, once at load, which interfaces the host doesn't offer.
- **The interfaces and the host didn't change.** A C plugin always had the choice.
- **Settings are the exception.** The SDK adds `rsmods.settings` for a mod that declares any. Without it such a mod reads its
  own switch as off, and nobody would know why (step 46).

### 46. What bringing the Audio Normalization plugin up to date showed

The plugin from step 16 was moved onto the finished interfaces and tested against a simulated game. It worked, but around
these:

| What was awkward | Now |
|---|---|
| A mod that stops takes its processor with it at once, so its gain jumps back with a click | `fadeOutMs`: the host goes on calling it for that long, with `active` at 0 in the block |
| A mod couldn't resume the song it had paused from `onSongExit`, where the song is already over | The pause ends with the song, before `onSongExit` |
| `IMGUI_CHECKVERSION()` compares a plugin's ImGui with itself | The host's struct sizes are in `rsmods.imgui` |
| Every plugin with windows repeated the code that enters the host's ImGui | `RSModsSdkImGui.hpp` |
| A plugin that forgot to name `rsmods.settings` stayed off without a word on a host that lacks it | The SDK adds it for a mod with settings |
| The mix on a surround device doesn't say which channel is which | `channelMask` in the block |
| Nothing says which stream is the song's | Documented, see below |

- **The fade-out is asked for,** not given to every processor. A plugin that frees something in `onDisabled` must be able to
  rely on not being called much longer. A mod switched off while the song is paused gets none, since the time runs on. Neither
  does one that faulted: it no longer runs, and a retry would initialize it while its processor is still being called.
- **A resume goes to the event that was paused.** The host used to name the current song's, which is another one as soon as a
  song list has played the next preview.
- **No flag for the song's stream.** The host could compare each stream with the chart and the song's time, as the metronome
  does, but it knows neither until about a tick into the song. A plugin that sets the volume by such a flag would start every
  song at the wrong one. Knowing it from the first sample means following Wwise from the event to the decoder, which needs work
  in the game. A field can be appended to the block for it later.

`PlaybackChainTests`, `PluginHostTests`, `PluginSdkTests`, `PluginSdkImGuiTests` and the plugin's own tests cover this, and
`ConformanceGame` uses the new fields. The speaker mask and the resumed event are read and used in `GamePlayback.cpp`, which
only the game can test. None of it has run there yet.

## Platforms, scripting and RSMods' own mods

Three questions keep coming up about the public interfaces: whether mods can work on macOS without a Mac build, whether
they should be scripts, and whether RSMods' own mods could use the same interfaces.

**What makes a mod portable is the interfaces, not the language.** On macOS the game is RS Re-ARMed, a recompiled
executable (`other-hosts.md`). Windows addresses, x86 patches and D3D9 calls have no counterpart there, in C++ or in a
script. A mod that uses only `rsmods.*` has nothing Windows-specific in it: a host on macOS offers the same tables with
its own code behind them. `rsmods.patch` is the exception, since a patch is the bytes of one Windows build, and a host
that runs none of those builds refuses it. A compiled plugin still needs a Mac build; a script would not.

**Proposed: scripts as a second kind of plugin, after v1.** A script host would sit on the same tables as the SDK and
register one mod per script, so scripts add no second API to keep stable. The package format has room for it:
`<Id>/<Id>.lua` in place of the DLL. Scripts would suit settings, keys, on-screen text and decisions about the game's
state. Audio processors, patches and hooks stay compiled: the audio thread can't wait for a script's garbage collector.
Not decided: the language, and whether scripts get file access, since without it they could be offered with less of a
warning than a DLL.

**RSMods' own mods are the test of the interfaces, and most of them change the game itself.** Of the 51 mods registered
in `DLL/Mods`, by what their own source files use (2026-12-23):

| Mods | Need | Interface |
|---|---|---|
| 17 | patch or hook game code | `rsmods.patch` for byte patches (step 15); `rsmods.hooks` for hooks (step 17) |
| 13 | replace the game's draw calls | `rsmods.draw` (step 43), without our mesh and texture helpers |
| 5 | read game memory directly | `rsmods.game` as it grows; `rsmods.memory` for the rest (step 25) |
| 16 | none of these | mostly what v1 has; some use in-tree helpers that do |

The first community mod offered since the loader was built, a volume normalizer, found the largest gap: v1 gave a plugin
neither the music nor the final mix. Step 16 adds both.

Moving one or two in-tree mods onto the SDK is a better check of v1 than another conformance plugin. Show Current Note is the
first (step 34). `rsmods.patch` has had that check, with a trial that isn't shipped (step 15).

## Risks

- **Two mods patching the same game code.** A patch through `rsmods.patch` is byte-checked and can't overlap another
  plugin's (step 15, which also lists what that misses). A plugin's own detours aren't checked, and the host can't see
  them. `ClaimsExclusive` arbitrates only what plugins declare.
- **Memory across the boundary.** Nothing allocated on one side is freed on the other. Strings are borrowed for
  one call, and ImGui gets the host's allocators through its interface.
- **Thread rules.** Every function's thread is part of its contract (sketch, "Rules"). The audio callback must
  not allocate, lock or fail, for plugins as for in-tree code.
- **Learn & Play and Wine.** The interfaces don't depend on the game build, so a plugin's own game addresses are
  its own concern, as they are for external mods. `LoadLibraryExW` behaves the same under Wine.
- **Reputation.** "An RSMods plugin was malware" damages the project as a whole. The consent switch, the
  unverified warning and the hash list in each release are the mitigation.
