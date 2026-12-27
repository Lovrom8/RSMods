# Song search typing gate (#271)

Mod hotkeys used to fire while the player typed into the game's song search box. The gate drops the keys the
search box takes as text while a song list's search is open.

## What is dropped

`SearchTypingGate::SwallowsKey` (`DLL/Framework/SearchTypingGate.hpp`) drops the keys the search box types, chosen
by key position. The game reads its keyboard through DirectInput, so it types `a` to `z`, the top-row digits and
Space by the key's position and ignores the layout; Backspace edits the text. `KeyEvent` carries the scan code
(lParam bits 16-23) and the gate swallows scan codes 0x02-0x0B, 0x0E, 0x10-0x19, 0x1E-0x26, 0x2C-0x32 and 0x39, with
or without Shift. That is why it works on AZERTY, where the key labelled `,` sits at the `m` position.

Never swallowed: scan code 0 (a synthetic key such as GuitarSpeak's, which the game cannot type), extended keys,
function and navigation keys, and combinations with Ctrl or Alt alone, which are deliberate chords. Ctrl and Alt
together count as typing, because that is how Windows reports AltGr.

`CommandRouter::DispatchPending` makes the one check, before any binding is looked at. `TypedKeyFilter` remembers
which presses were typed, so a letter still held when the search closes does not fire its hotkey on release.

## Where the flag comes from

The menu name does not change when the search opens (Learn a Song stays `LearnASong_Songs`), so a menu check
cannot work. The game keeps its own flag: the byte at `+0x30` of the base screen object is 1 while the search box
is open and 0 when closed. On September 2022 the search toggle flips it and the song-list input handler skips its
search action while it is set; open = 1 and closed = 0 were confirmed in the running game. On Learn & Play the
same toggle and handler code read and write `+0x30`, found statically only.

The game polls the keyboard only when that byte is set and the screen state at `+0x10C` is `0x12`, in every list that
has a search (the Learn & Play Ticks test the same two fields at the same offsets), so the gate reports the search as
open only when both hold. A stale byte on a screen that has moved on to another state does not gate.

Each song list's Tick (vtable slot 6) reports the flag through `SearchTypingGate::BeginTick` and `EndTick`. The
router ignores a report once 250 ms have passed since the Tick returned, so a screen left with its search open
cannot keep blocking keys. A report does not expire while its Tick runs, however long the list takes to rebuild.

## Hooked Ticks

| List | September 2022 slot / Tick | Learn & Play slot / Tick (RVA) | Hooked by |
|---|---|---|---|
| Learn a Song | `0x11B7308` / `0x650500` | `0xDB8B78` / `0x251310` | `EnumerationMod`'s `SongListTickHook` |
| Non-Stop Play | `0x11B9958` / `0x67CA10` | `0xDBB1D8` / `0x27D680` | `SongSearchHooks` |
| Score Attack | `0x11BBE68` / `0x69D720` | `0xDBD6E8` / `0x29E2A0` | `SongSearchHooks` |
| Shop Gear | `0x11BCAD0` / `0x6B5160` | `0xDBE348` / `0x2B5B30` | `SongSearchHooks` |
| Shop Packs | `0x11BCCD0` / `0x6BFAB0` | `0xDBE548` / `0x2C0340` | `SongSearchHooks` |
| Tone Designer song list | `0x11C0FD0` / `0x733930` | `0xDC2848` / `0x334430` | `SongSearchHooks` |

Non-Stop Play's and Tone Designer's Ticks call Learn a Song's Tick directly, which bypasses that slot's hook, so
each needs its own row. Shop Gear and Shop Packs run the same search poll from their own Ticks.
Every Tick is thiscall with no stack arguments and a plain `ret`. Each row byte-checks the Tick prologue and the
slot pointer, and a mismatch patches nothing. Any other executable gets no hooks.

The Learn & Play rows were found by matching each September 2022 Tick's first bytes, with branch targets and
absolute addresses masked, against a dump of the running Learn & Play executable. Each pattern matched one
function, and the Learn a Song one landed on the RVA already in `LnpSites`.

## Checking a build

`RSMods_debug.txt` shows `(ENUMERATION) Song-list refresh` and `(SEARCH) Song-list search hooks` committed. A
`(SEARCH) ... Tick did not match` line means the executable differs and the search gate is off for those lists.

## Limits

- The Learn a Song report lives in the song-list refresh hook, which installs only when its refresh code matches
  as well.
