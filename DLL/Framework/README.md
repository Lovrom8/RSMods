# Mod Framework

Generalizes the `CCEffect` pattern to *all* mods so that a mod owns its own state, activation, and lifecycle 
instead of `ModManager` doing it, and adding a mod is adding one `.cpp` rather than editing the orchestrator.

> **Status: mod-suite migrated.** Every built-in namespace mod now registers through the framework and its
> logic has been removed from `ModManager` (MIDI — the last and hardest — ported the auto-tune / pedal-revert
> cluster and retired the transitional `GameLoopState`). `ModManager` retains only host plumbing: startup/init,
> per-tick game-state sync, and settings. A versioned C plugin ABI over `IMod`/`ModContext` lets a mod ship as
> its own DLL; see "Plugins" below.

## Design boundaries (read first)

- **Two layers, kept separate.** `IMod`/`ModContext` are an **internal C++ API** for built-in
  mods. They are **not** the third-party plugin boundary and must not be used as an ABI. That boundary
  is the C interfaces in `DLL/Plugin/include/`, which `PluginHost` adapts onto `IMod`.
- **Activation ownership lives in the framework, not in each mod.** A mod says *what* it wants
  (enabled? which resources?); the registry decides *whether* and *when* it runs. All mod hooks
  run on `MainThread`.
- **Hooks must not block.** `MainThread` also drains keybind commands, so a sleeping hook freezes
  every keybind and every other mod's tick, including the one that would undo the wait. To wait,
  hold a `steady_clock` deadline and return early until a later tick passes it (see
  `ExtendedRangeMod`); to do real work, own a thread and join it in `OnShutdown`. The framework times
  every hook and logs a throttled warning when one runs over budget on `MainThread`, so a slow hook is
  surfaced instead of shipping silently, and a monitor thread names any hook or command that has been
  running for 5 s (see [`docs/hook-watchdog.md`](docs/hook-watchdog.md)).
- **No raw input/WndProc surface.** `Keybindings` remains the Win32 adapter and never exposes
  consumable window messages to mods. It snapshots key events into non-consumable `KeyEvent`s;
  mods register named commands through `ModContext`.

## Host wiring (`dllmain.cpp`)

- `MainThread` - `InstantiatePending()` → `LoadPlugins()` → `ModManager::InitializeMods` → `ApplyStartupMods` →
  `DispatchInitialize()`, then each loop `DispatchCommands` on every wake and `Registry().Tick(phase)`
  on the maintenance tick, and `Registry().Shutdown()` after the loop. `InstantiatePending` and the plugins
  come first because `InitializeMods` loads settings from the schemas they register.
- `WndProc` `WM_CLOSE` - sets `GameClosing`, wakes `MainThread` and waits up to 10 s for `Registry().Shutdown()`
  to return before the game's own close runs, so every mod's `OnShutdown` finishes before the process exits.
- `WndProc` `WM_COPYDATA` - `Keybindings::UpdateSettingsOnGUIChange` posts the settings mutation
  as a closure onto the `MainThreadInbox` instead of applying it on the message thread.
- `WndProc` key messages - snapshot modifiers/repeat state and post a `KeyEvent` to the same
  `MainThreadInbox`, the single main-thread work queue (see below). Commands are delivered promptly
  on `MainThread`; key input doesn't bring the maintenance tick forward (it runs every 250 ms, or
  33 ms while a mod calls `ctx.RequestFastTick()`) and missed deadlines are not replayed as
  catch-up bursts.

## Adding a mod

1. **Scaffold it:** `powershell Build/New-Mod.ps1 -Name ShowBpm` writes `Mods/ShowBpmMod.hpp/.cpp`
   (a mod with one toggle that builds as-is) and lists both in `DLL.vcxproj` and `.filters`.
2. **Write the mod.** Declare every setting and key binding in `Settings()` and read them through
   `ctx`. Keep state as members.
3. **Build `RSMods.sln`** (Release|Win32). A `.cpp` that isn't listed in `DLL.vcxproj` fails the build
   by name: an unlisted file never compiles, so its mod would otherwise silently not exist.
4. **Regenerate the manifest:** `powershell DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest`. The GUI
   renders its settings screen and keybindings page from it, so there's no GUI code to write.

That's the whole list. A mod doesn't edit `Settings.hpp`/`.cpp`, `ModManager`, `dllmain.cpp`,
`D3DHooks` or the GUI.

A mod that needs only what plugins get can be written against the plugin SDK instead: derive from `RSModsSdk::Mod` and
register it with `SdkModRegistrar`, as `Mods/ShowCurrentNoteMod` does. It has no Windows code in it, so its tests run on every
platform, and RSMods uses the interfaces it offers to others.

A mod kept in its own repo goes in `DLL/ExternalMods/<repo>/` instead and needs no project entries; see
[`../ExternalMods/README.md`](../ExternalMods/README.md). Or it ships as a plugin, its own DLL; see below.

### Worked example: a toggle, a hotkey and a HUD line

```cpp
namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kEnabled[] = "ShowBpmEnabled";
	constexpr char kToggleKey[] = "ShowBpmKey";
}

SettingDefs ShowBpmMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Show BPM")
			.Hint("Shows the song's tempo in the top right corner."),     // becomes the GUI tooltip
		Framework::KeyBind(kToggleKey, "Show / Hide BPM", "J"),           // appears on the keybindings page
	};
}

bool ShowBpmMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);   // the registry activates and deactivates the mod from this
}

void ShowBpmMod::OnInitialize(ModContext& c) {
	c.Commands().BindSetting(kToggleKey, KeyEdge::Up, Availability::Active,
		[this](ModContext&, const KeyEvent&) { shown = !shown; });
}

void ShowBpmMod::OnSongTick(ModContext& c) {
	c.Hud().Set("bpm", { HudAnchor::TopRight, 10 },
		{ .visible = shown, .text = std::to_string(CurrentBpm()) + " BPM" });   // CurrentBpm(): your game read
}

void ShowBpmMod::OnSongExit(ModContext& c) {
	c.Hud().Set("bpm", { HudAnchor::TopRight, 10 }, {});   // otherwise the last line stays up in the menus
}
```

Things worth knowing:

- **Setting keys** live in the mod as `constexpr` strings, as above; the schema is the source of truth.
  The `Settings::Setting` constants in `Settings.hpp` are how the older mods were written; new mods don't
  need to add one.
- **Hooks:** `OnTick` runs every active tick in every phase, including `Loading` (guard game memory
  there), before `OnMenuTick`/`OnSongTick`. A mod that must undo its patch when switched off keeps the
  toggle check inside its ticks and reverts in `OnDisabled`; an apply-only mod can gate on `IsEnabled()`.
- **A plugin may hold an on/off setting** either way while it runs (`rsmods.features`), and `c.IsOn` then returns what it
  holds. Mark a setting `.HoldableAs(Holdable::OffOnly)` when turning it on takes a restart, and `Holdable::Never` when it
  is read only as the game starts or protects the player, such as their backups.
- **HUD elements** are cleared automatically when the mod deactivates. A mod that owns one must be
  `Active` whenever it can show, so gate the element's visibility, not the mod.
- **Game addresses** can be a `VersioningStruct` in the mod's own `.cpp`; shared ones live in
  `Offsets.cpp`.

`MOD_ID(Type)` makes the internal framework ID match the concrete class name and verifies that
its argument names the containing class. IDs must be **unique**; duplicates are rejected at
registration. They are deliberately separate from settings keys. The
`static Framework::ModRegistrar<T>` line must stay in the `.cpp`, never a header: it only pushes a POD
factory node at load time (loader-lock safe), and the registry constructs the mod later on MainThread.

### Patching game memory

Use `Framework::InstructionPatch::MakeSite` to describe exact expected bytes for each supported build.
Use `UnavailablePattern` for an unconfirmed build and `LnpSites::Expand` for Learn & Play absolute
operands; those operands are based on the live module address. `CaptureSites` checks the live bytes and
stores the originals. `SitePatch::PatchedSiteGroup` is the adapter used by host and mod callers; it owns
the `MemUtil::PreparedPatchSet` that installs and restores those sites. `PreparedPatchSet` is the only
code-memory writer.

A site both builds have is a row in each table: `SeptSites.hpp` holds the September 2022 VA and bytes,
`LnpSites.hpp` the Learn & Play RVA and bytes, under the same name. `GameVersion::CheckedSite(owner, name,
SeptSites::kX, LnpSites::kX)` byte-checks the running build's row and logs a mismatch.
`Tests/VerifySeptSites.py` and `Tests/VerifyLnpSites.py` check each table against its game image.

- **Keep the owner with the patch.** Keep a group alive while its replacement bytes are installed.
  Restore only through the same group, and only while its replacement bytes still own the site. Never
  restore from inside a hook: code may already be executing its callback.
- **Read the outcome.** `Installed` means replacement bytes were verified and the instruction cache was
  flushed; `Original` means the original bytes were confirmed; `RollbackIncomplete` means the result is
  unresolved. Keep an incomplete group, surface the failure to the owning mod, and do not retry it every
  tick. A mod that cannot install its required patch must not remain `Active`.
- **A boot bundle is host-owned.** It stages related startup sites as one transaction before the registry
  exists, and its settings take effect on the next start. It does not imply that the game has no native
  threads: this proxy loads after DirectInput8 creation, so game threads can already run when `DllMain`
  and boot bundles commit. Pausing every other thread is opt-in per set
  (`PreparedPatchSet::RequireThreadExclusion`) and reserved for the allocator groups: general pausing made
  the protected executable exit silently. Any other code patch needs its own reasoning for why the site is
  not executing while it is written.
- **Hooks run on the game's thread, not `MainThread`.** They have no `ModContext`, cannot report an
  exception to the registry, and must not block. Cache any setting a hot hook needs. The framework has
  no registry for game functions; when multiple mods need one site, move the hook into core and expose
  an event, as `DeviceEvents` does for D3D.
- **A green build does not prove execution.** Run the Win32 memory-protection tests and have the owner
  boot the game before treating a patch as hardware-verified.

## Plugins

A mod in its own repo can reach players two ways:

- **Source** (`DLL/ExternalMods/`): it compiles into RSMods' own `xinput1_3.dll`. It gets the whole internal
  API, our mesh and texture helpers and the configurator's built-in setting editors included, and a framework change
  breaks its build rather than a player's game. But you ship a full copy of RSMods, and players get our releases only when you rebuild.
- **Binary** (a plugin): it is a DLL of its own that the official RSMods loads. You and RSMods release
  independently, and a player can run several plugins at once. It gets only the C interfaces: `rsmods.mods`,
  `settings`, `commands`, `hud`, `audio`, `playback`, `game`, `notes`, `objects`, `screen`, `detection`, `patch`, `hooks`,
  `memory`, `features`, `chart`, `shared`, `draw`, `devices` and an optional `imgui`.

Pick the plugin unless it needs what only the source route has.

### Writing one

Unpack the SDK, `RSModsSdk-<version>.zip` from an RSMods release or from `Build/Pack-Sdk.ps1`, and let it create the
plugin:

```
powershell Build/New-Plugin.ps1 -Name DropPedal -Repo someone/DropPedal -Path C:\src\DropPedal
```

That folder builds as it is and is ready to be a repo of its own. It holds a small working mod, its project and version
info, and a GitHub workflow that publishes `DropPedal.rsmod` for every version tag you push. `DLL/Plugin/Examples/Probe`
is the example that uses every interface.

A mod derives from `RSModsSdk::Mod`, which mirrors `IMod` and runs under the same rules, on `MainThread`. Declare
settings with the framework's builders, and list every mod in `RSModsSdk::PluginMods`. `RSModsSdkMain.hpp` writes the
plugin's one export around it; include it in exactly one source file:

```cpp
#include "RSModsSdkMain.hpp"

std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	static DropPedalMod dropPedal;
	return { &dropPedal };
}
```

- Build a 32-bit DLL with any compiler that emits Win32 `__cdecl` code. Only C types cross into RSMods: an
  exception stops at the hook it came from and faults that mod.
- `PluginMods` also runs outside the game, when the manifest is dumped, so it and the mods' constructors touch
  no game memory.
- A plugin can't be unloaded; it stays until the game exits.
- **Call `Context` on `MainThread` only,** inside the hook or key action that got it. From another thread, such as an audio
  processor's, a game hook's or one of the plugin's own, a call through it does nothing and returns false or empty.
  `RSMods_debug.txt` then names the plugin and the function, once for each place. `ctx.Log`, `ctx.Build()` and
  `ctx.Folder()` work on any thread, and so do the readers and savers from `ctx.Memory()` and `ctx.Saver()`.
- **When to act:** `OnInitialize` runs while the game still boots, `OnEnabled` whenever the mod becomes Active, which may be
  then too, and `OnMainMenu` once the game has reached its main menu. Use that one for a patch or a read that needs the
  game to be up. It comes once per activation, so a mod the player switches on later gets it as well.
- A mod's `Id()` is 1 to 64 letters, digits, `-` and `_`, as a plugin's is. RSMods leaves out a mod with any other.
- Give every setting `.Ini("Plugin.<Id>", "Name")` with its mod's id. RSMods leaves out a mod with a setting in another
  section, and the log names each one with the line to add. To take over a value from an older place, use `.MigratesFrom`.
- Prefix setting keys with the plugin's id. A key another mod already has gets that mod refused in the game,
  and the configurator then leaves out all of the plugin's settings.
- For a setup program of its own, give a setting `.WithEditor("exe:Setup.exe")` and ship `Setup.exe` in the
  plugin's folder. Its pane shows a button that starts it, with the RSMods folder as the working directory, and
  rereads `RSMods.ini` when it exits. Only a plain `.exe` name is allowed, and the verified mark covers the
  plugin's DLL, not this program. The configurator's own named editors and `EditedBy` are for built-in mods.
- The SDK wraps the host's interfaces on `Context`, so C++ code needs none of the C headers' macros or
  callbacks: `ctx.BindKey("DropPedalKey", [this](Context&) { ... })`, `ctx.SetHud("id", { .text = ... })` and
  `ctx.AddProcessor(processor)` with a class derived from `RSModsSdk::InputProcessor`. `ctx.State()` and
  `ctx.Song()` say which screen is up and what is playing, in which tuning, so a plugin reads no game memory for
  that. The song's `referenceHz` is 0 in Disconnected mode, where the game has none. `ctx.Build()` says which game
  executable runs; a plugin with game addresses of its own checks it and leaves
  an unknown build alone. Only `rsmods.imgui` is reached through `ctx.Raw()`. A plugin with windows compiles in the SDK's
  ImGui and includes `RSModsSdkImGui.hpp`, which checks that RSMods' is the same build and lets the plugin draw with it.
- A key action that takes `(Context&, const RSKeyEvent& event)` also learns how the key was pressed: `event.control` is
  set while Ctrl is held.
- `ctx.Log("text")` writes to `RSMods_debug.txt`, and `ctx.Log("text", RSLogWarning)` or `RSLogError` marks the line as
  one.
- `ctx.Saver()` saves the mod's own settings: `saver.Save("DropPedalTuning", "Eb")` takes the value as `RSMods.ini`
  stores it, checks it against the declaration and refuses anything else. Keep the saver and use it from any thread, such
  as a window drawn through `rsmods.imgui`. The new value and `OnSettingsChanged` arrive with the next tick. Every call
  writes the file, so save when a slider is let go, not while it moves.
- The guitar goes through an `RSModsSdk::InputProcessor` before the game hears it, mono and per player. RSMods reads it for
  every plugin, so several can process it one after another. Outside Disconnected mode it arrives as soon as the game
  listens to the guitar.
- What the game plays goes through a class derived from `RSModsSdk::PlaybackProcessor`: `ProcessMusic` gets every
  decoded stream before the mixer, `ProcessMix` the final mix. `ctx.PauseSong` and `ctx.RestartSong` act on the song
  that is playing; RSMods resumes a song you paused when it ends or your mod stops. `ctx.SongTime()` says how many seconds
  in it is, and `ctx.SeekSong(seconds)` jumps back, in Learn a Song only.
- A processor that changes the volume or the sound returns a time from `FadeOutMs`. RSMods goes on calling it for that long
  after its mod was switched off, with `block.active` at 0, so that it can glide back. Without that the sound jumps, which is
  heard as a click.
- `ProcessMusic` gets songs, previews and ambience alike, and nothing marks the song. Either take the stream that is as long
  as the chart and within a second of `ctx.SongTime()`, as RSMods' metronome does, which works from about a tick into the
  song. Or take the longest stream since the song began, which works from its first sample but is a guess.
- `ctx.ChangeObjects("MeshGuitarNumber*", RSObjectSize, { 2 })` resizes, hides, moves, turns or recolours things in
  the game during a song, and `ctx.Objects(kind)` lists them. The host puts the game's own values back with
  `ctx.RestoreObjects()` or when the mod stops.
- `ctx.FadeScreen(RSScreenSaturation, { 0 }, 1, 2, 1)` asks the game to fade the stage behind the highway to grey and
  back; the notes, the fretboard and the text keep their colours.
- An overlay gets clicks and typing with the F9 menu closed only in the frames it asks for them: call
  `imgui->claimInput()` from its draw while a window that takes input is up.
- Save the plugin's own data in `ctx.Folder()`, its folder in `RSMods\Plugins`, not beside the game.
- An interface that gains fields later keeps its version. Calls through the SDK handle that; for a raw table,
  test a field with `RSModsSdk::Has(table, &RSHudV1::set)` before calling it.

### Following the player's notes

`ctx.OnNoteJudged`, from `OnInitialize`, runs a function for every note the game counts as hit or missed, a chord being
one note:

```cpp
void OnInitialize(Context& ctx) override {
	const bool following = ctx.OnNoteJudged([this](Context&, const RSNoteJudged& note) {
		if (note.hit && note.counted)
			offsets_.push_back(note.hitTime - note.noteTime);
	});
	if (!following)
		throw std::runtime_error("this game's notes can't be followed");
}

void OnSongTick(Context& ctx) override { ctx.RequestFastTick(); }
```

- **It runs on `MainThread`,** before the mod's `OnTick`, while the mod is Active. A song's last notes come before
  `OnSongExit`.
- **It comes up to a tick after the game's decision,** 250 ms, or about 33 ms while the mod asks for fast ticks as above.
  Time a note by its `hitTime`, not by when the function runs.
- **Skip notes without `counted` in a score.** The game judges some notes that its own totals leave out.

The contract is `Plugin/include/RSModsNotes.h`.

### Hearing what the player plays

`ctx.Heard()` says which note the game's note detection hears now, in a song or outside one, whether or not the chart has
a note there:

```cpp
void OnTick(Context& ctx) override {
	ctx.RequestFastTick();
	const auto heard = ctx.Heard();
	if (!heard || heard->pick == lastPick_ || heard->note < 0)
		return;

	lastPick_ = heard->pick;
	ctx.SetHud("heard", { .text = "MIDI note " + std::to_string(heard->note) });
}
```

- **`note` is a MIDI number,** or -1 while nothing sounds or detection isn't sure. In a song it is the open string (40, 45,
  50, 55, 59, 64 on a guitar; 28, 33, 38, 43 on a bass) plus `ctx.Song()->tuning` plus the fret, so it compares directly
  with a chart's note.
- **`pick` changes every time a string is picked.** Compare it to tell the same note played twice from one that rings on.
  Wait for `note` as above: detection may need a moment after the pick.
- **Ask on every tick, with fast ticks.** It looks back half a second and gives only the last pick.
- **It is made for single notes.** A chord may give any of its notes, or none.
- **It is empty while the game isn't listening,** as in Disconnected mode. `ctx.Heard(1)` is player 2.

For a chord, `ctx.ChordPlayed()` says whether one you name was just played. `ChordNotes` turns a chord of the chart into the
MIDI notes it takes:

```cpp
const auto notes = RSModsSdk::ChordNotes(chart_.chords[next->chord], *ctx.Song());
if (ctx.ChordPlayed(notes).value_or(false))
	++chordsPlayed_;
```

- **It asks about one chord, and doesn't name the one being played.** Two to six different notes, in any order.
- **It stays true for a fifth of a second after the pick.** Ask on every tick, with fast ticks, or a chord can go by unseen.
- **It forgives as the game does.** Extra notes don't matter in a small chord, and a chord of five or more notes may lack one.

The contract is `Plugin/include/RSModsDetection.h`.

### Reading the chart

`ctx.ReadChart()` copies the arrangement being played: beats, sections, phrases, notes and chords, as the game loaded them.
Read it when `ctx.ChartNumber()` changes, and look things up in the copy from then on:

```cpp
void OnSongTick(Context& ctx) override {
	const auto number = ctx.ChartNumber();
	if (number && *number != chart_.number)
		chart_ = ctx.ReadChart().value_or(RSModsSdk::Chart{});

	const float now = ctx.SongTime().value_or(0.0f);
	const auto next = std::ranges::lower_bound(chart_.notes, now, {}, &RSChartNote::time);
	if (next != chart_.notes.end() && next->chord >= 0)
		ctx.SetHud("next", { .text = chart_.chords[next->chord].name });
}
```

- **The notes are those of each phrase's hardest level,** which is the whole song. A player on a lower level is shown fewer:
  `ctx.ReadShown()` gives those, with the level of each phrase. The game changes levels during a song, so read it again when
  `ctx.ShownNumber()` changes. It is empty while the levels aren't known.
- **A chord is one note,** with its frets in `chart.chords`. `chord` is the same number as in `RSNoteJudged`, so what the
  player hits can be found in the chart.
- **It is there about a tick after the song has loaded,** and gone when the song ends. Charts are read from the first time a
  plugin asks, so keep asking for the number rather than once on song enter. `ReadChart(1)` is player 2's in split
  screen.

The contract is `Plugin/include/RSModsChart.h`.

### Patching the game's code

A plugin doesn't write to the game's code itself. It describes the bytes to `rsmods.patch`, and RSMods checks, writes
and restores them through `MemUtil::PreparedPatchSet`, as it does its own patches:

```cpp
void OnEnabled(Context& ctx) override {
	const bool patched = ctx.ApplyPatch({
		.name = "skip-fade",
		.september2022 = { { .address = 0x00401234, .expected = "74 10", .replacement = { 0xEB, 0x10 } } },
		.learnAndPlayDec2024 = { { .address = 0x2345, .expected = "74 12", .replacement = { 0xEB, 0x12 } } },
	});
	if (!patched)
		throw std::runtime_error("the fade can't be patched on this game");
}
```

- **List the sites per game build.** On the September 2022 Steam build an address is the virtual address a disassembler
  shows. Learn & Play is relocated, so there it is an offset from the start of the image. A build without sites, or an
  executable RSMods doesn't know, gets no patch.
- **A group is written whole or not at all.** Every byte of every site has to be what `expected` says. A site that
  overlaps another plugin's patch is refused, and one RSMods has patched itself no longer matches.
- **Write an address inside the game as `@` and its offset.** On Learn & Play an absolute operand differs from run to
  run. `"68 @E25C50"` is a push of the address 0xE25C50 bytes into the image, and RSMods compares it with where that is
  in this run. It is the notation RSMods' own sites use. The replacement is written over the address too, so to keep one,
  split the site around it.
- **Apply from `OnEnabled` or later, not from `OnInitialize`.** RSMods takes a mod's patches out when it stops being
  Active, before its `OnDisabled`, or when its `OnEnabled` throws. `ctx.RevertPatch("skip-fade")` takes one out sooner.
- **The game keeps running while the bytes are written.** Patch code that isn't executing at that moment.
- **Bytes only.** Replacement bytes must not jump or call into the plugin. To run code of your own, hook the place instead.

The log says why a patch was refused. The contract is `Plugin/include/RSModsPatch.h`.

### Hooking the game's code

With `rsmods.hooks` the game runs a function of the plugin's when it reaches an address. RSMods places the jump and saves
the registers, so the plugin needs no assembly:

```cpp
// The game's own function takes one argument, a record. Leaves the function when the record is an axis it has no room for.
RSHookNext CheckAxis(RSHookRegisters& regs) {
	const auto* arguments = reinterpret_cast<const std::uint32_t*>(regs.esp) + 1;
	const auto* record = reinterpret_cast<const std::uint32_t*>(arguments[0]);

	const bool isAxis = record[2] == 0xFFFFFFFF;
	return isAxis && record[1] >= 4 ? RSHookReturn : RSHookRun;
}

void OnEnabled(Context& ctx) override {
	const auto check = RSModsSdk::Hook<&AxisGuard::CheckAxis>(this);
	const bool placed = ctx.PlaceHooks({
		.name = "axis-guard",
		.september2022 = { { .address = 0x005E2080, .expected = "55 8B EC 83 EC 08", .run = check, .argumentBytes = 4 } },
		.learnAndPlayDec2024 = { { .address = 0x001E3070, .expected = "55 8B EC 83 EC 08", .run = check, .argumentBytes = 4 } },
	});
	if (!placed)
		throw std::runtime_error("the axis guard doesn't fit this game");
}
```

- **Builds, addresses and `expected` work as for a patch.** The replaced bytes are whole instructions, 5 to 32 bytes in all.
  Check in a disassembler that nothing jumps into the middle of them, since RSMods can't see that.
- **The function says where the game goes on:** `RSHookRun` with the replaced instructions, `RSHookSkip` after them,
  `RSHookReturn` in the function's caller, with `regs.eax` as the result, or `RSHookExit` at one of the site's `exits`.
- **It runs on the game's threads, several at once if they get there.** It must not allocate, lock, log or block, except at a
  function that does so itself, such as one that opens a device. It gets no `Context`: leave results in atomics and act on
  them in `OnTick`.
- **A function that crashes or throws switches the mod off as faulted.** The game goes on as if it weren't hooked. Follow a
  pointer that may be bad through a `MemoryReader` (next section), whose reads fail instead.
- **RSMods stops calling it when the mod stops being Active,** before its `OnDisabled`. The jump stays in the game and leads
  back to the replaced instructions, so switching the mod on again writes nothing.

The contract is `Plugin/include/RSModsHooks.h`; how it works is in [`docs/plugin-hooks.md`](docs/plugin-hooks.md). Prefer an
interface that already covers what you need, such as `rsmods.playback`: a hook has to be found again for each game build.

### Reading the game's memory

`ctx.Memory()` returns a reader whose reads fail when the memory isn't there, where a plain pointer would crash the game. It
also follows pointer chains as Cheat Engine lists them, without a check at every step. This is the clock of the song that is
playing:

```cpp
std::optional<float> SongClock(const RSModsSdk::MemoryReader& memory) {
	const auto service = memory.Locate(0x0135F54C, 0x00F6054C);
	const auto clock = service ? memory.Follow(*service, { 0x10, 0x50, 0x3B4 }) : std::nullopt;
	return clock ? memory.Read<float>(*clock) : std::nullopt;
}
```

- **`Locate` takes the place on both builds,** as a patch does: the virtual address on the September 2022 Steam build, then the
  offset from the start of the image on Learn & Play. Write 0 for a build you don't know it on, and it has no value there.
- **`Follow` returns the address after the last offset,** still to be read. It has no value when a pointer on the way is
  missing, which is normal: outside a song there is no song clock.
- **`Read<T>` copies one value,** `ReadBytes` a run of bytes.
- **Keep the reader and use it from any thread,** a game hook's function included. It doesn't allocate, lock or log.
- **A read that works isn't proof of what was read.** The game keeps running, and memory it frees and reuses still reads. Check
  a vtable or a range before you rely on an object.
- **It only reads.** To change the game's code, use a patch.

Prefer `ctx.State()`, `ctx.Song()` and `ctx.SongTime()` where they cover it: those addresses are RSMods' to keep right. The
contract is `Plugin/include/RSModsMemory.h`.

### Changing what the game draws

`ctx.InterceptDraws` asks your function about each of the game's draw calls. This one draws only the first half of a mesh:

```cpp
void OnInitialize(Context& ctx) override {
	ctx.InterceptDraws(RSDrawIndexed, 100, [this](const RSModsSdk::GameDraw& draw) {
		if (!halved_ || draw.Context().stream0Stride != 32 || draw.Call().primitiveCount != 24)
			return RSDrawPass;

		RSDrawCall half = draw.Call();
		half.primitiveCount /= 2;
		draw.Draw(half);
		return RSDrawHide;
	});
}
```

- **It runs thousands of times a frame,** on the render thread. Decide from `Call()` and `Context()` first, and don't allocate,
  lock or log. `halved_` above is a `std::atomic<bool>` that `OnTick` sets.
- **`Call()` is what you can change, `Context()` is what you can only look at.** The first holds the call's arguments; the second
  says which function it was, where it came from and what is bound. To draw with something else bound, set it on the device.
- **Tell draws apart** by stride and counts, and where those are the same, by `caller`: the place in the game's code, as a
  disassembler shows it on September 2022 and as an RVA on Learn & Play.
- **`Draw()` draws past every interceptor,** and so does what you draw on the device yourself in there. Return `RSDrawHide`
  afterwards. For other device state in one draw, set it, call `Draw()` and put it back.
- **Use a priority of 100 or more** to run after RSMods' own mods, so that what you draw has the player's colours.
- **For something new on the screen,** use an overlay (`rsmods.imgui`), not this.

The contract is `Plugin/include/RSModsDraw.h`.

### Bringing your own sound engine

A plugin that plays the game's sound itself, or reads the guitar from a device of its own, can give the game other sound
devices than Windows':

```cpp
void OnEnabled(Context& ctx) override {
	const bool replaced = ctx.ReplaceSoundDevices([this](IMMDeviceEnumerator* windows) { return engine_.Wrap(windows); });
	if (!replaced)
		throw std::runtime_error("the game's sound devices can't be replaced");
}
```

- **You return an `IMMDeviceEnumerator` of your own,** holding a reference for the game, or `nullptr` to leave it Windows'. The
  game's sound goes through whatever its devices do, so this is a whole audio backend's work. To change what is heard, use
  `rsmods.playback` or `rsmods.audio`.
- **It runs on the game's thread while the game waits,** so it may open devices and take its time.
- **Do it in `OnEnabled`.** The game asks while it starts.
- **RS_ASIO comes first when it is installed:** you are given its list.
- **What you gave the game stays with it** after your mod is switched off, so keep it working until the game exits.
- **One plugin at a time.** A second one gets false.

The contract is `Plugin/include/RSModsDevices.h`.

### Sharing values between plugins

A mod can publish numbers for others to read, such as how far it shifts the guitar:

```cpp
ctx.Publish("inputShift", -2);                                        // in DropPedalMod
const auto shift = ctx.Published("DropPedalMod", "inputShift");       // in any other mod; std::optional<double>
```

- **A value belongs to its mod,** so two mods may use the same name. It is read by the publishing mod's `Id()`.
- **It goes when the mod stops.** `Published` returns nothing then, and when that mod isn't installed, so decide what your
  plugin does without it.
- **Read it on every tick,** not once in `OnInitialize`: mods start in no particular order.
- **Both work on MainThread only.** Copy a value into an atomic for an audio callback.
- **Write down what you publish,** with its unit, and keep it. Other plugins rely on it as yours does on RSMods.

The contract is `Plugin/include/RSModsShared.h`.

### Switching RSMods' own features

When a plugin gets in the way of a feature RSMods has, or replaces it, it can hold that feature off, or on, while it runs:

```cpp
void OnEnabled(Context& ctx) override {
	ctx.HoldFeature("AllowLooping", false);   // this plugin brings its own loops
}
```

- **It takes the setting's key,** the `key` of a `Bool` setting in `mods.manifest.json`, the same as `ctx.IsOn`.
- **The player's setting doesn't change,** in `RSMods.ini` either. RSMods releases every hold when the mod stops being Active,
  before its `OnDisabled`. `ctx.ReleaseFeature("AllowLooping")` lets go sooner.
- **It takes effect like a change in the settings window:** reads return it at once, and every mod gets `OnSettingsChanged` on
  the next tick.
- **The first plugin wins.** Two may hold a feature the same way, and it stays held until both have let go. One that wants the
  opposite gets false, and the log names the holder.
- **The player can take it back:** by clicking it in the in-game settings window, which says who holds it, by changing it in
  the configurator, or by pressing the feature's key when that would have done something. No plugin can hold it again until
  the game restarts, so handle false. A key your mod binds too is yours and takes nothing back.
- **Some can't be held.** What RSMods reads only as the game starts is refused, and so is what is there for the player: the
  settings window, update notices, profile backups and score integrity. The metronome, release dates and author groups can
  only be held off, since turning them on takes a restart.

The contract is `Plugin/include/RSModsFeatures.h`. For a resource two mods can't share, such as the tuning, use
`ClaimsExclusive()`.

### When something you need is missing

Go down this list and stop at the first step that does the job:

1. **Look for it.** The sections above cover the common cases, `Plugin/include/RSMods*.h` lists every function, and the
   probe (`Plugin/Examples/Probe`) uses each interface once.
2. **Read it from the game** with `ctx.Memory()`, if reading is enough.
3. **Change the game's code** with `rsmods.patch` or `rsmods.hooks`. RSMods checks the bytes first, and the change stops when
   the mod does.
4. **Ask for it.** Open an [issue](https://github.com/Lovrom8/RSMods/issues) named "Plugin API - XYZ", even if you got by with
   step 2 or 3 and think others will need it too.

With steps 2 and 3, leave the feature off on a game build you have no addresses for. Neither of them changes the game's data
or calls its functions. If no interface does that for you, as `rsmods.objects` does for the things on the stage, ask.

Don't go around RSMods: no writes to the game's code of your own, no hooking library, no calls into RSMods' own functions.
RSMods can't check those or undo them, two plugins that do it at the same place break each other, and the next RSMods release
may move what you relied on.

In the issue, say:

- what the plugin should do for the player, not only which function you want
- which game builds you have, and any addresses you found on them
- how often you need it and from which thread
- what you do meanwhile

What gets added first is what several plugins can use, what two of them would fight over, and what is risky to do alone.
What only one plugin needs usually stays in that plugin, as a memory read or a hook. A pull request is welcome too;
"Changing the interfaces" below has the rules.

Once it is there, build against the new SDK. On an older RSMods a function added to an interface you already use returns false
or empty, and `RSModsSdk::Has` tells whether it exists. Calls through a whole new interface do nothing there either, and the
log names it when the plugin loads. When a mod is no use without an interface, name it:

```cpp
std::vector<std::string_view> Needs() const override { return { RS_DRAW_INTERFACE }; }
```

An RSMods without it then leaves the plugin out, and the Plugins page says it needs a newer one. The SDK adds
`rsmods.settings` for a mod that has settings, which couldn't tell whether it is switched on otherwise. Name only what you
can't do without: a plugin also stops loading if RSMods ever retires an interface it needs.

### Shipping one

Players install a plugin from one `.rsmod` file: they double-click it, drop it on the configurator's Plugins page or
choose "Install from file" there. Pack it after every build, with an RSMods `xinput1_3.dll` of the version you target:

```
powershell Build/Pack-Plugin.ps1 -Dll <build>\DropPedal.dll -RSMods <RSMods>\xinput1_3.dll
```

A `.rsmod` is a zip with one folder in it, named after the plugin's id, that holds `<Id>.dll` and everything beside
it. The id is letters, digits, `-` and `_`, up to 64. The configurator refuses a package with anything outside that
folder, without a 32-bit `<Id>.dll`, or that needs an interface this RSMods doesn't have.

For a site that wants a `.zip`, such as Nexus Mods, rename the `.rsmod` or zip it, with a readme beside it if you like.
The configurator installs both from its Plugins page; only a `.rsmod` opens with a double-click. Put one plugin in each
file. The configurator offers updates only from GitHub releases, as described below, so publish there too.

Installed, a plugin is `RSMods\Plugins\<Id>\` beside `Rocksmith2014.exe`, and its DLLs resolve from that folder. It
may save its own data there: an update replaces the files its package holds and keeps the others, so never ship a
file the plugin also writes. Removing the plugin deletes the folder.

The script writes the manifest fragment the configurator reads the plugin's settings from. To write it without
packing, use the 32-bit rundll32:

```
%WINDIR%\SysWOW64\rundll32.exe <RSMods>\xinput1_3.dll,DumpPluginManifest <build>\DropPedal.dll
```

It writes `DropPedal.manifest.json` beside the DLL, and `DropPedal.requires.json`: the interfaces the plugin needs, which are
`rsmods.mods`, what its mods name in `Needs()`, and `rsmods.settings` when one has settings. In a plugin written in C they are the ones it asked `getInterface` for
while `RSModsPluginMain` ran. Ship both. Don't name `rsmods.imgui`, since the dump runs without ImGui. RSMods logs a warning
at load when a fragment is missing or no longer matches the DLL.

The player switches a plugin on in the configurator's Plugins page (`[Plugins] <Id> = on` in `RSMods.ini`);
installing it or copying it in isn't enough. The page marks a plugin verified when its SHA-256 is one the RSMods team
has reviewed. It asks before switching on one that isn't, and before installing one over a plugin that is switched on.
Upgrading RSMods keeps the `Plugins` folder.

When Rocksmith stops while a plugin's code runs, RSMods leaves that build out from the next start on. The Plugins page
says what the plugin was doing and offers to try it again; installing another build does so too. The record is
`RSMods\Plugins\<Id>.run`: delete it to try again while you develop. It covers loading and every call on `MainThread`
and the render thread. A crash on a thread of the plugin's own isn't noticed, and neither is one that the plugin's writes
cause later in the game's code.

A processor that crashes on an audio thread doesn't stop the game: RSMods switches off the mod it belongs to, and the other
plugins' processing goes on. The same goes for an exception that leaves one. The log names the mod but not the exception,
since an audio thread can't log it. Don't mark these functions `noexcept`: an exception would then end the game.

A plugin's mods are listed under "Community plugins" on the Mods page, each naming its plugin, and never among RSMods'
own. A plugin whose mod uses the id of a mod that is already there gets none of its settings shown, as the game
refuses that mod.

To appear in the configurator's updates list, put `Releases: owner/repo 1.2.3` in the DLL's version info as
`PrivateBuild`, as `RSModsRelease.props` does for a source build, and tag each release with that version. The
in-game notice covers only RSMods and RS_ASIO. "Get help" beside the plugin on the Plugins page opens the same repo, so say
in its README where to report problems. The configurator sends players there before it lets them report to RSMods.

Attach the package to the release as `<Id>.rsmod`, and players can update from the configurator: the updates list and the
Plugins page show a button that downloads it and installs it as "Install from file" does. It has to hold the same plugin,
and RSMods still asks first when a build it hasn't reviewed would replace one that is switched on. Raise the version in
`PrivateBuild` with every release, or the same update keeps being offered.

### Changing the interfaces

A player's plugins were built against the headers of their day, so a v1 interface only grows: append fields to
a table or struct, never move or retype one, and put anything else in a new major. `Tests/PluginConformance/`
holds that promise: plugins built once, by MSVC and by clang-cl, and committed as binaries.
The `PluginConformance*Isolated` suites of the framework unit tests run them through the loader on every build.
- `ConformancePlugin` is a C plugin built against a frozen copy of the v1 headers.
- `ConformanceGame` is the same for the interfaces that reach into the game.
- `ConformanceFuture` was built against invented newer headers. It checks that the host refuses a major it
  doesn't have and accepts larger structs.
- `ConformanceSdk` is built with the C++ SDK. The SDK compiles into each plugin, so this binary keeps the SDK as
  it was.

None of them runs in the game. The probe (`Plugin/Examples/Probe`) does: it uses every interface once and reports what worked.

When one of the suites fails, the change breaks plugins players already have. Rebuild them with `PluginConformance/Build.ps1`
only when v1 is meant to change.

Background: [`docs/plugin-loader-plan.md`](docs/plugin-loader-plan.md), [`docs/plugin-abi-sketch.md`](docs/plugin-abi-sketch.md).

## Lifecycle state machine

```
Registered ──OnInitialize──▶ Inactive ──OnEnabled──▶ Active
     │                          ▲                       │
     │ OnInitialize throws      └───────OnDisabled──────┘
     ▼
  Faulted ◀──── IsEnabled / OnEnabled / tick hook / OnSettingsChanged / command / render callback throws
     │
     └── Retry faulted (mod status view) ──▶ Registered, OnInitialize again
```

- **Inactive** means initialized but not effectively active. It covers a mod that never activated,
  one the user disabled, and one **suppressed** by losing a resource conflict; their next valid
  transition is identical (the suppressed-vs-disabled distinction lives in the log line and the
  mod status snapshot, not in the state).
- **Effective activation** = `IsEnabled()` **and** winning every resource it contends for. Only
  `Active` mods get tick hooks. A mod leaving `Active` reverts **synchronously**: its `OnDisabled` runs
  in the same `Tick` that deselects it, without waiting for the render thread, which may still be in one
  of its draw or frame callbacks. So textures and other render-side resources are released through the
  deferred render-thread path (`RequestTextureRelease`), in `OnShutdown` too.
- **Ordering guarantees** (edges are per-mod, not global phase edges):
  - Activate in a song: `OnEnabled → OnSongEnter → OnTick → OnSongTick`
  - Deactivate in a song: `OnSongExit → OnDisabled`
  - Enable mid-song fires `OnSongEnter`; disable mid-song fires `OnSongExit`; nothing is missed
    (per-mod `inSong` tracked relative to *its own* activation).
- **Failure policy**:
  - `OnInitialize`/`OnEnabled` throw → **Faulted**: it stops running until the user presses *Retry
    faulted* in the mod status view ([`docs/mod-status.md`](docs/mod-status.md)). `OnEnabled` must be
    strongly exception-safe, as `OnDisabled` is *not* called on a failed enable.
  - A command binding throws → the mod's remaining key events are dropped and it faults like a hook.
  - `IsEnabled` throws → faulted like a hook (retryable), not treated as disabled.
  - A render-thread callback (draw, frame, device, ImGui menu, overlay or font load) throws → the render
    thread stops calling the mod at once and the next
    MainThread pass faults it like a hook ([`docs/draw-registry.md`](docs/draw-registry.md) §8.10).
  - A tick hook (`OnTick`/`OnMenuTick`/`OnSongTick`/`OnSongEnter`/`OnSongExit`) or
    `OnSettingsChanged` throws → the mod is faulted immediately; an `Active` one receives a best-effort
    `OnDisabled` revert first. If `OnDisabled` throws during a normal disable or suppression, teardown
    faults the mod; keep any unresolved patch group owned and do not retry it from `OnDisabled`. An
    `OnSongExit` throw during teardown remains best-effort because the mod is already leaving.
- **Shutdown**: `OnSongExit`(if in song) → `OnDisabled`(if active) → `OnShutdown`, then the
  registry drops every registration but keeps the mod objects alive until it is destroyed itself
  (process exit): the game keeps rendering while it closes, and a frame already in flight may still
  call a mod's menu or draw callback.

## Conflicts & resources

Some mods can't run together (e.g. MIDI auto-tune and any other mod that retunes the guitar, like
DropPedal). They express that by claiming the same named exclusive resource:

```cpp
std::vector<std::string_view> ClaimsExclusive() const override { return { "tuning-controller" }; }
int Priority() const override { return 10; }   // one GLOBAL priority per mod
```

`MidiMod` holds `tuning-controller` at priority 0, and only while `AutoTuneForSong` is on, so another tuning
mod contends with it only when the player has turned both on.

Among all *enabled* mods claiming a resource the highest-`Priority()` one wins it; a mod that loses
any resource it claims is suppressed (its `OnDisabled` reverts its game state). The resolver
(`ConflictResolver.hpp`, pure and unit-tested) is deterministic greedy: order enabled mods by
`(Priority desc, Id asc)`, activate each iff none of its resources are already reserved by an
already-activated mod. `Tick` deactivates losers before activating winners; because a loser's
`OnDisabled` reverts synchronously, it releases its resources before any winner is activated, so a
contested handoff can't double-acquire in a single pass.

`Priority()` orders mods **against each other only**. CrowdControl effects claim the same named
resources through the ledger (`docs/resource-ledger.md`), but registry-vs-CC arbitration is
**first-come, not priority**: a running CC effect holding a resource suppresses every mod claiming it
regardless of the mod's priority, and a mod already holding one makes the CC effect retry.

## On-screen display & in-game menus

The framework manages two decoupled UI interaction surfaces for mods:
- **HUD on-screen display (`ctx.Hud()`):** Snapshot-based text rendering anchored to semantic screen locations (`TopLeft`, `TopCenter`, `TopRight`, `TopTuning`, `HighwayLeft`, `MenuBanner`, `BottomRight`). The renderer copies snapshots on the D3D thread while mods publish on `MainThread`. Anchors lay out in the whole display, or in a narrower band a mod sets with `Hud().SetLayoutAspect()`. See [`docs/hud-registry.md`](docs/hud-registry.md).
- **In-game settings menu (`ctx.Menu()`):** Host-agnostic registry for ImGui settings drawers (`MidiMod`, `CalibrationMod`, `MicrophoneVolumeOverrideMod`, `VoiceOverControlMod`). Dispatched safely during `Hook_EndScene` with per-mod exception isolation. See [`docs/menu-registry.md`](docs/menu-registry.md).
- **Overlay input capture (`Framework::Input()`):** while the menu is open and ImGui wants the mouse, the game's DirectInput mouse reads come back empty, so clicks and scrolls on a panel stop reaching the game. Host-driven; mods don't call it. See [`docs/input-capture.md`](docs/input-capture.md).
- **Procedural texture generation (`D3D::`):** Decoupled graphics utility layer for procedural texture generation (solid, gradient, CRC hashing). Mod-specific textures are owned by their respective mods (`ExtendedRangeMode`, `CustomHighwayColorsMod`) and regenerated at the `Hook_EndScene` frame boundary. See [`docs/texture-utilities.md`](docs/texture-utilities.md).

The framework also publishes a read-only **mod status snapshot** (`Registry().StatusSnapshot()`):
every mod's effective state (`Active` / `Disabled` / `Suppressed` / `Faulted`), surfacing the
disabled-vs-suppressed distinction that `ModState` collapses and the log line otherwise owns alone. The
in-game `RS Mods` window renders it behind an opt-in `Mod status` toggle. See [`docs/mod-status.md`](docs/mod-status.md).

- **In-game overlays (`ctx.Menu().RegisterOverlay`):** an ImGui drawer that runs every frame while the mod is active, menu open or not, for anything beyond a HUD text line; `RegisterFonts` adds atlas fonts for it. See [`docs/menu-registry.md`](docs/menu-registry.md).
- **Draw interception and render-thread callbacks (`ctx.Draw()`):** per-draw interceptors (optionally changing device state for one draw via `ctx.AfterDraw`), plus per-frame, before-reset and device-reset callbacks for mods with render-side state. See [`docs/draw-registry.md`](docs/draw-registry.md).
- **Audio input (`ctx.Audio()`):** processors that edit the guitar signal before pitch detection, per capture stream (player). RSMods reads the guitar for them. See [`docs/audio-input.md`](docs/audio-input.md).

> For the history of the retired render-hook subsystem, and why the frame/reset callbacks don't need its
> machinery, see [`docs/render-hooks.md`](docs/render-hooks.md).

The contributor-facing configuration seam is decoupled via **declarative settings schemas**: mods
declare their configurable settings via `virtual SettingDefs Settings() const`, from which the DLL
drives INI loading and defaults in `Settings.cpp`, and exports `mods.manifest.json` for the GUI.
See [`docs/settings-schema.md`](docs/settings-schema.md).

How third-party mods should be allowed to *ship* — out-of-tree repos vs. runtime binary loading vs. the
trust boundary, and why review becomes a badge rather than a merge gate — is worked through in
[`docs/plugin-distribution.md`](docs/plugin-distribution.md). Short version: the internal C++ API stays
unfrozen; make the source surface zero-core-edit first, freeze a C ABI only once it stops moving.

## Main-thread inbox

`MainThreadInbox` (`Inbox()`) is the single main-thread work queue. Foreign threads post to it -
`WndProc` key input, GUI/`WM_COPYDATA`/Twitch/CrowdControl/render-thread settings writes, and the
window-close wake - and `MainThread` blocks in `WaitUntil`, then drains the two queues at their own
cadences: key events every command-dispatch pass, settings closures on the maintenance tick.

The wake semantics mirror those cadences. Key events wake on a non-empty queue, because they are
drained every pass and the predicate self-clears. Settings and the close signal set a **one-shot**
wake flag, because settings are not drained until the next tick and a queue-based predicate would
spin. The `CommandRouter` no longer owns the wait/wake primitive or an event queue: it is pure
binding storage plus dispatch, taking the already-drained event batch and an owner-availability
query as parameters.

**Lifecycle state has a single source: the registry.** The router does not cache per-mod
`initialized`/`active` bits; at dispatch time it asks the registry (`IsOwnerAvailable`), which
answers from its own `records` + `ModState`. The one thing the router still owns is its **fault
set** - a binding that throws mid-batch must suppress that mod's remaining events before the
registry hears about it - which is discovered by the router, not mirrored from the registry.

## Commands & keybindings

`ctx.Commands().BindSetting(...)` attaches a settings-named keybinding to its owning mod;
`BindKey(...)` does the same for a fixed Win32 virtual key. `Keybindings`
still captures Win32 input, but actions and predicates execute on `MainThread`, serialized with mod
lifecycle and tick hooks. `KeyEvent` contains the virtual key, edge, modifier snapshot, and repeat
bit. Modifier-sensitive actions must use the event snapshot; they must not
poll `GetAsyncKeyState` after delivery.

Every command keeps its own predicate. Owner availability is an additional lifecycle gate:

- `Availability::Active` means **strictly `ModState::Active`**. It becomes unavailable the moment
  the mod leaves `Active` (whose `OnDisabled` revert runs synchronously in that `Tick`).
- `Availability::Initialized` remains available after successful initialization while the mod is normally
  inactive or conflict-suppressed, and disappears on fault/shutdown. It is only for uncontended state.
- **A command that mutates any resource returned by its owner's `ClaimsExclusive()` must use
  `Availability::Active`.** Otherwise conflict suppression could be bypassed through input. MIDI
  tuning commands therefore disappear while `tuning-controller` is owned by another mod.

Physical-key collisions are resolved deterministically. Within the normal setting pass, setting
name order matches the old `std::map`; the first physical match owns the event even when its predicate
is false (no fall-through). Volume adjustments are ordinary setting bindings and follow the same
rule. Fixed-key commands use a final internal pass matching the old inline-host-shortcut behavior.
These passes are router implementation details; binding refreshes log physical collisions rather
than rejecting user configuration.

Force Enumeration is owned by `EnumerationMod` and manual MIDI auto-tune by `MidiMod`.
Settings reload is host-owned and configurable in `Keybindings`.
Input received before `GameLoaded` is discarded at dispatch and is never replayed afterward.

## Settings

All settings writes are serialized onto `MainThread`. GUI/`WM_COPYDATA`, Twitch, CrowdControl,
and render-thread reload requests enqueue closures through `Registry().EnqueueSettingsUpdate`,
which posts them to the `MainThreadInbox`; the next registry `Tick` drains the complete FIFO batch,
then notifies mods via `OnSettingsChanged` before resolving activation. Non-settings GUI and effect
work still runs on its originating thread.

Mods read settings through typed `ModContext` accessors (`IsOn`, `Value`, `Int`, `When`, …) whose
bodies live in `ModContext.cpp`; the framework headers forward-declare the few `Settings` enums
those accessors return and never `#include "Settings.hpp"`. Only that one TU depends on the game's
settings header, which is what keeps the rest of the framework host-agnostic (and unit-testable).

`OnSettingsChanged` is delivered only to mods that are settled `Inactive`/`Active` (a `Registered`
mod isn't initialized yet; a `Faulted` one is terminal). A mod suppressed on the same `Tick` reverts
synchronously, after the notification pass.

The `Settings` maps/vectors are guarded by a single `shared_mutex` in `Settings.cpp`: every
accessor takes a shared lock, every mutator a unique lock, and reads use non-mutating lookups
(the old getters read via `operator[]`, which inserts on a miss and so raced even between two
readers). Worker threads may therefore call the `Settings` getters directly; disk IO in the
reload path stays outside the lock.

## Testing

The framework has no game or Windows dependencies, so it is unit-tested in isolation, in one Google
Test executable: `Tests/UnitTests/UnitTests.vcxproj`, with one file per area in `Tests/UnitTests/Cases/`.
`Tests/UnitTests/CONVERTING.md` explains how to add a test.

Build and run them all with:

```powershell
DLL/Framework/Tests/BuildAndRun.ps1
```

The script locates MSBuild via `vswhere`, builds `UnitTests.vcxproj` (Release|Win32) and runs
`UnitTests.exe`. The Windows build runs the same script (`.github/workflows/windows.yml`),
so a failing test fails the build (and skips publishing) and the tests can't rot out of compilation.

`Tests/BuildAndRun.sh` does the same with g++ or clang++, on Linux, WSL or macOS; the Windows-only cases compile out. GitHub Actions runs it on
Ubuntu and macOS (`.github/workflows/framework-portable.yml`) when the framework changes.

## Other hosts

The framework can be used by a host other than the Windows DLL ([the plan](docs/other-hosts.md)). Everything here builds with g++ as well as MSVC,
without `windows.h` or `stdafx.h`; `DrawRegistry` and `DeviceEvents` only name Direct3D types, but they serve only
the D3D9 hooks. A host provides what `dllmain.cpp` and `ModManager` do on Windows:

- **Loop:** `InstantiatePending()`, load the settings, `DispatchInitialize()`, then `DispatchCommands` and `Tick`
  from one thread, and `Shutdown()`.
- **Keys:** post `KeyEvent`s to `Inbox()`, and give `Commands().SetKeyResolver` a function from a key setting to its
  code. `virtualKey` is a Windows virtual-key code on every platform, because `RSMods.ini` stores key binds by those
  names (`VirtualKeyFromName`), so a host maps its own key codes to them.
- **Settings:** `SettingValues().Load(reader)` with any reader that has `CSimpleIniA`'s `GetValue` and
  `GetLongValue`. Off Windows, SimpleIni needs `ConvertUTF.c` or ICU, or `SI_NO_CONVERSION` for the narrow API alone.
- **Declarations:** a mod that exists on Windows too doesn't declare its settings again. It keeps the Windows mod's
  `Id()` and returns `manifest.ForMod(Id())` from `Settings()`, with `manifest` a `SettingsManifest` of
  `mods.manifest.json`, which the host embeds or ships. The DLL stays that file's only writer. A mod adds its own
  settings to that list, and uses `manifest.Setting(key)` to take only some, or to reword one with `.Hint()` where it
  behaves differently. A mod only this host has declares `Settings()` as usual.
- **Its own manifest:** dump `SettingsSchema().DumpManifestJson()` from the host's build and ship it as
  `mods.manifest.json` next to the GUI, the same way a build with external mods does. It lists exactly what that build
  has, so the GUI shows the host's own mods and none of the Windows-only ones, with no platform list to keep in step.
  The file is build output: generate it on every build, outside the repo root. `.gitignore` covers
  `mods.manifest.json` everywhere but the root, and CI fails if one is force-added, since a second copy would drift
  from the Windows declarations. The one at the root belongs to the DLL. Off Windows the GUI won't start without its
  own, because its built-in list is the Windows one.
- **Keeping one source:** the same build step fails on anything in `manifest.Conflicts(SettingsSchema().GetAll())`, so a
  shared key can't drift from Windows in its INI location, type, default or choices. Labels and hints may differ.

`Tests/UnitTests/Cases/HeadlessHostTests.cpp` is the smallest host there is, with no game or window.
