# Menu Registry

The framework-managed surface for in-game settings and debug menus, decoupling [Menu.cpp](../../Menu.cpp) from hardcoded mod implementations and global state.

## What it is (and isn't)

- **Is:** an owner-scoped registry mirroring `HudRegistry` and `CommandRouter`. A mod registers a menu drawer delegate through `ctx.Menu()`; the registry holds the ordered list of entries; the ImGui backend iterates and renders them safely. Entries are hidden while their mod is unavailable and removed when it faults or shuts down.
- **Is host-agnostic:** `MenuRegistry.hpp` and `MenuRegistry.cpp` do **not** include DirectX or ImGui headers. The registry stores opaque `MenuDrawFn = std::function<void()>` callbacks. The actual ImGui rendering occurs in `Menu::RenderImGuiMenu()` in `Menu.cpp`.
- **Isn't:** an invasive UI framework. Mods use standard Dear ImGui widget calls (`ImGui::SliderInt`, `ImGui::Button`, `ImGui::BeginCombo`, etc.) directly inside their registered draw functions.

---

## Architecture & Threading

1. **Registration (MainThread / Initialization):**
   - During `OnInitialize`, a mod calls `c.Menu().Register(...)` on `ModContext`.
   - The registration binds the mod's pointer as the entry owner and stores the ID, title, sort order, drawer lambda, availability requirement, and window mode.
2. **Snapshot & Availability (MainThread / D3D Render Thread):**
   - ImGui rendering runs on the Direct3D 9 thread in `D3DHooks::Hook_EndScene` via `Menu::RenderImGuiMenu()`.
   - `ModRegistry` publishes an owner availability snapshot from `MainThread` to `MenuRegistry::PublishAvailability` whenever mod lifecycle states settle.
   - `MenuRegistry::GetEntries()` snapshots registered entries under an internal mutex, filtered against the published availability snapshot, and sorts them by `order asc`, then `title asc` without querying `ModRegistry` from the render thread.
3. **Execution & Fault Isolation:**
   - For non-standalone entries (`standaloneWindow = false`), `Menu.cpp` opens the unified `"RS Mods"` window and wraps each drawer in an `ImGui::CollapsingHeader(entry.title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)`.
   - For standalone entries (`standaloneWindow = true`), `Menu.cpp` wraps the drawer in `ImGui::Begin(entry.title.c_str())` and `ImGui::End()`. The drawer draws the window's contents and does not open a window itself.
   - Every drawer, overlay and font load runs in a `try / catch`. A throw faults its mod like a throwing draw callback ([draw-registry.md](draw-registry.md) §8.10): `Draw().ReportFault` hands it to MainThread, whose next tick faults the mod and drops its entries; until then the drawer may throw again and is handled the same way. Inside a frame, `Menu.cpp` also closes the windows and pops the pushes the drawer left open, so the frame still balances. A host entry (no owner) is only logged.

---

## Mod Registration API

From inside any `IMod`'s `OnInitialize(Framework::ModContext& c)`:

```cpp
c.Menu().Register(
    "unique_id",               // Unique string ID for this menu section
    "Display Title",           // Title shown in header or window
    10,                        // Sort order (lower numbers appear higher)
    [this] { DrawMenu(); },    // Drawer delegate
    Availability::Active,      // Availability requirement (Active or Initialized)
    false                      // standaloneWindow: false = collapsing header in "RS Mods", true = own window
);
```

A standalone window (`standaloneWindow = true`) shows in release builds only with `playerFacing = true`, the
last argument; everything else is a debug tool. Settings a mod declares in `Settings()` already appear in
the F9 Mod Settings window, so a window is only for UI the schema can't express.

### Overlays

Something a mod draws in game every frame, menu open or not:

```cpp
c.Menu().RegisterOverlay("tuning", 0, [this] {
    ImGui::GetBackgroundDrawList()->AddText({ 20, 20 }, IM_COL32_WHITE, label.c_str());
});
```

- Drawn while the mod is `Active` only, in `order`, inside the same ImGui frame as the menus, before the
  HUD. Exceptions are caught like a menu drawer's.
- Uses the host's ImGui context and font atlas, so it owns no device resources and needs nothing on
  device reset. For text lines, `ctx.Hud()` is still simpler and lays out with the other mods.
- Draw into a background draw list, or open a window with `ImGuiWindowFlags_NoInputs` unless it should
  take the mouse; with the menu closed, the game still gets the mouse (`input-capture.md`).
- Runs on the render thread: read mod state through atomics or a snapshot, not `Settings`.

### Fonts

The atlas starts with the host's Roboto at 20 px. A mod that wants other sizes or faces adds them once:

```cpp
c.Menu().RegisterFonts([this] {
    big = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(ttf, ttfSize, 32.0f, &cfgNotOwned);
});
// In the overlay: if (big) ImGui::PushFont(big); ... ImGui::PopFont();
```

- Runs on the render thread before the next ImGui frame, outside it, where the atlas isn't locked; the host
  then rebuilds the atlas and NewFrame re-uploads the texture. Fonts added inside a frame would assert.
- Runs once. The atlas lives as long as the game: a device reset only re-uploads its texture, so there's
  nothing to redo after Alt+Tab. Fonts stay in the atlas after a fault, so stored `ImFont*`s stay valid.
- Until it runs the pointers are null, so check before `PushFont`.
- Font bytes passed with `FontDataOwnedByAtlas = false` must outlive the atlas (keep them in the mod).
- One load per mod. Registering again before it runs replaces it; once it ran, a retried mod re-running
  `OnInitialize` adds nothing, so don't reset the stored `ImFont*`s there.

### Availability Modes
- **`Availability::Active` (Default):** The menu entry is only visible and rendered when the mod is in `ModState::Active` (`IsEnabled() == true` and winning all exclusive resources). If the mod is disabled or suppressed, the menu entry disappears from the UI.
- **`Availability::Initialized`:** The menu entry is visible as long as the mod initialized successfully, even if its runtime feature is disabled in the configuration (e.g. `MicrophoneVolumeOverrideMod`, allowing device testing without having volume sync enabled).

---

## Mod Teardown & Lifecycle Cleanup

- **Disabled or suppressed:** entries stay registered; the next published availability snapshot hides
  `Active`-gated ones, and `Initialized`-gated ones keep showing.
- **Faulted or shut down:** `ModRegistry::Unregister` calls `Framework::Menus().RemoveMod(mod)`, dropping
  every entry that mod owns. A retried mod registers them again from `OnInitialize`.

---

## Active Consumers

| Mod Owner | ID | Title | Order | Availability Gate | Window Mode | Description |
|---|---|---|---|---|---|---|
| `MidiMod` | `midi` | MIDI | 10 | `Active` | Collapsible Header | Port selection, PC/CC slider testing, and manual message dispatch. |
| `CalibrationMod` | `calibration` | Calibration | 15 | `Active` | Collapsible Header | Wwise noise floor, tone balance, and input volume calibration sliders. |
| `MicrophoneVolumeOverrideMod` | `microphones` | Microphones | 20 | `Initialized` | Collapsible Header | Active input device selector and volume test button. |
| `VoiceOverControlMod` | `voicelines` | Voicelines | 30 | `Active` | Collapsible Header | Results screen voice-over line dropdown preview and playback. |

---

## Testing

`MenuRegistry` is unit-tested in isolation in [DLL/Framework/Tests/UnitTests/Cases/MenuRegistryTests.cpp](../Tests/UnitTests/Cases/MenuRegistryTests.cpp). It verifies:
- Registration, upserting, and retrieval of multiple entries.
- Stable sort ordering (`order asc`, then `title asc`).
- Safe drawer execution.
- Owner availability gating (entries are filtered out when the owner mod is inactive).
- Owner-scoped removal on teardown.
