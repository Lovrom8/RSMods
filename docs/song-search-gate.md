# Song search typing gate (#271)

Mod hotkeys used to fire while the player typed into the game's song search box. The gate drops the keys the
search box takes as text while a song list's search is open.

## What is dropped

`SearchTypingGate::SwallowsKey` (`DLL/Framework/SearchTypingGate.hpp`) drops letters, digits, keypad digits and
punctuation, with or without Shift. Function keys, navigation keys and anything with Ctrl or Alt still dispatch.
`CommandRouter::DispatchPending` makes the one check, before any binding is looked at.

## Where the flag comes from

The menu name does not change when the search opens (Learn a Song stays `LearnASong_Songs`), so a menu check
cannot work. The game keeps its own flag: the byte at `+0x30` of the base screen object is 1 while the search box
is open and 0 when closed. On September 2022 the search toggle flips it and the song-list input handler skips its
search action while it is set; open = 1 and closed = 0 were confirmed in the running game. On Learn & Play the
same toggle and handler code read and write `+0x30`, found statically only.

Each song list's Tick (vtable slot 6) reports the flag with a timestamp through `SearchTypingGate::Report`. The
router ignores a report older than 250 ms, so a screen left with its search open cannot keep blocking keys.

## Hooked Ticks

| List | September 2022 slot / Tick | Learn & Play slot / Tick (RVA) | Hooked by |
|---|---|---|---|
| Learn a Song | `0x11B7308` / `0x650500` | `0xDB8B78` / `0x251310` | `EnumerationMod`'s `SongListTickHook` |
| Non-Stop Play | `0x11B9958` / `0x67CA10` | `0xDBB1D8` / `0x27D680` | `SongSearchHooks` |
| Score Attack | `0x11BBE68` / `0x69D720` | `0xDBD6E8` / `0x29E2A0` | `SongSearchHooks` |

Non-Stop Play's Tick calls Learn a Song's Tick directly, which bypasses that slot's hook, so it needs its own row.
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
- Three other screens with a search handler are not mapped (September 2022 vtables `0x11C0FB8`, `0x11BCAB8`,
  `0x11BCCB8`; possibly the shop). Hotkeys still fire while typing there. To add one, find its vtable's slot 6 Tick
  and add a row to `SongSearchHooks`.
