# Sort by tuning (#182)

When a song list is sorted by tuning, the game groups the songs by the sum of their absolute string offsets, so
tunings with the same sum share one group: Eb Standard (-1 on every string), F Standard (+1) and DADGAD
(-2 0 0 0 -2 -2) all sum to 6 and appear under one header named after whichever sorts first. The game never reads
RSMods' tuning file for this, so the file's order has no effect on its own.

`TuningSortMod` (`DLL/Mods/TuningSortMod.cpp`) changes the number the game sorts by. The keys come from
`DLL/Mods/TuningSortPolicy.hpp`, tested by `TuningSortPolicyTests.cpp`.

## What the player gets

- Always: the game's order stays, but every tuning gets its own group. The key is the game's sum in the top bits and
  a 24-bit code for the tuning below it: string by string from the low string, lower offset first, a flat string
  before its sharp twin. An offset past +/-11, or offsets that can't be read, keep the game's sum and share the last
  place in it, as before.
- With "Sort Tunings in Tuning File Order" (`TuningSortFollowsFile`, Mods page under Tuning, off by default): tunings
  listed in `<game>\RSMods\CustomMods\tuning.database.json` come first, in file order, then everything else in the
  default order. The DLL reads the file once at startup, so a new order applies after a game restart; the setting
  itself applies the next time a song list opens.
- The configurator's Custom tunings card has up and down buttons beside the Tuning dropdown that move the selected
  tuning in that file and save it straight away. "Add to game" isn't needed for the order.

## How the game sorts

`songs::GetTuningSortKey(tuning, int* sum, string* key)` (cdecl) writes the sum of the absolute string offsets and
a text key of the absolute offsets. The song-list builders call it and store both in their rows. The list's sort
registry has a row `{"tuning", "$[23010]tuning", comparator}`; the comparator orders by the sum, then
`CentOffset` (0 first), then the text key, then the title.

| | September 2022 | Learn & Play (RVA) |
|---|---|---|
| `GetTuningSortKey` (prologue `55 8B EC 83 EC 68`) | `0x56D0B0` | `0x16E860` |
| Learn a Song rows' comparator: sum at `+0x180`, `CentOffset` `+0x184`, key `+0x168` | `0x575F60` | `0x177590` |
| its slot in the sort registry | `0x11995EC` | `0xD9959C` |
| Learn a Song header check: a new header where `+0x180` changes, named from `+0x138` | `0x6590C0` | `0x259EE0` |
| Score Attack comparator: sum at `+0x160`, `CentOffset` `+0x15C`, key `+0x144` | `0x69CF70` | `0x29DAF0` |
| its slot in the sort registry | `0x1199104` | `0xD990B4` |

Score Attack has no sum-based header check: its sections are found by comparing the tuning names at `+0x12C`
(`SeekSectionTuning`), so they follow the order the comparator gives.

The hook replaces five calls to `GetTuningSortKey`; each call is byte-checked against its target, and the callee's
prologue is checked first.

| Call | September 2022 | Learn & Play (RVA) |
|---|---|---|
| song row | `0x574658` | `0x175CD1` |
| song row arrangement | `0x5752B0` | `0x1768ED` |
| Learn a Song list | `0x658134` | `0x258F53` |
| Learn a Song list, second path | `0x658330` | `0x25914F` |
| Score Attack list | `0x69EE67` | `0x29F9D2` |

The hook reads the song's signed offsets with `GameJson::ReadStringOffsets` before calling the game's function,
which releases the caller's reference to the tuning object, then replaces the sum with the key.

## Checking a build

`RSMods_debug.txt` shows `(TUNING SORT) N tunings in the tuning file` and `(TUNING SORT) Song-list tuning order`
committed for 5 sites. A `(TUNING SORT) Tuning sort key did not match` line means the executable differs and the
game's order stays.

## Limits

- The first two calls build rows with the Learn a Song layout for a list other than Learn a Song's own builder;
  which screen uses them hasn't been confirmed in the game.
- Tunings with an offset past +/-11, or whose offsets can't be read, can still share a group with each other, at the
  end of their sum, in both modes.
