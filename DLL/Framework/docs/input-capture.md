# Input capture

> **Status: built and active.** Pure filters in `InputCapture.hpp`, unit-tested in
> `Tests/UnitTests/Cases/InputCaptureTests.cpp`; dinput8 glue in `DLL/DirectInputCapture.cpp`. Ported from the
> RSModsPlus fork's `OverlayInputCapture`.

## The problem

Rocksmith reads the mouse only through DirectInput 8: no raw input, no `GetCursorPos`, no WM_ mouse
messages. So when the ImGui menu is open, a click or wheel scroll on a panel also clicks or scrolls the
game behind it. Swallowing messages in `WndProc` can't stop that.

## How it works

- **Framework side** (`Framework::Input()`): one atomic "mouse captured" flag and two filters. The
  flag is on while the menu is open **and** ImGui wants the mouse (`io.WantCaptureMouse`), so gameplay
  input stays live whenever the cursor is outside a panel.
  - `FilterDeviceState` blanks a `DIMOUSESTATE`/`DIMOUSESTATE2` (axes, wheel, buttons).
  - `FilterDeviceData` drops every buffered event, so a press and its release never split between the
    overlay and the game.
- **Host side** (`DirectInputCapture`): the game creates its DirectInput interface before we load, so
  hooking `DirectInput8Create` never fires. Instead, `Install()` creates a throwaway mouse device and
  patches `GetDeviceState` (slot 9) and `GetDeviceData` (slot 10) in dinput8's device vtables (one
  each for A and W). Every device shares them, the game's too. The keyboard and joysticks share those
  vtables as well, so each hook asks the device for its type (`GetCapabilities`, cached per device)
  and only filters mice.

`Install()` runs once from `Menu::Init`, on the render thread, not in `DllMain`, because creating a DirectInput
object under the loader lock can deadlock. The vtable bookkeeping (originals per vtable and slot, lookup from
inside the hook, restore) is `MemUtil::VTablePatcher`. `EndScene` sets the flag after rendering the ImGui frame, and
`DLL_PROCESS_DETACH` restores the original vtable slots.

**Keyboard, hotkeys:** `WndProc` handles these. While the menu is open and an ImGui widget is active
(a text field being typed into, a slider being dragged), key messages stop there, so they can't also
fire mod hotkeys. The test is `ImGui::IsAnyItemActive()`, not `io.WantCaptureKeyboard`: keyboard nav
is on, which makes the latter true whenever the menu has focus, and that would swallow the F9
that closes the menu.

**Keyboard, the game:** Rocksmith reads it through DirectInput too. While a text field is typed into on the
calibration instrument panel or in an overlay that claimed the input, `FilterKeyboardDeviceState` and
`FilterKeyboardDeviceData` blank the game's reads as well. `UpdateKeyboardCapture` holds that until every key is up,
since the Enter or Escape that closed the field is still down. The F9 menu's own text fields don't do this.

## Overlays that take input

A menu drawer needs nothing: with the menu open ImGui already gets the input. An overlay is drawn with the menu closed
too, when ImGui gets neither clicks nor new keys. One with a window to click or type in calls
`Framework::Input().ClaimForOverlay()` from its draw, in every frame that window is up; a plugin calls `claimInput` of
`rsmods.imgui`. `Menu::InputWanted()` is then true, and `WndProc` and `EndScene` treat the frame as if the menu were
open.

The claim lasts one frame. `Menu.cpp` clears it before the overlays draw and publishes it after, so an overlay that
closes, or whose mod faults or is switched off, gives the input back without having to say so. A claim alone keeps
nothing from the game: the mouse is captured only over an ImGui window, the keyboard only while typing.
