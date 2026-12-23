# LuaHost (prototype)

An RSMods plugin that runs each `.lua` file in its `scripts` folder as a mod of its own, in Lua 5.4. It needs an RSMods with
`rsmods.notes`, with song time and seeking in `rsmods.playback` for `game.time` and `game.seek`, with `rsmods.objects` for
`game.objects`, and with `rsmods.screen` for `screen`.

- **Change a script while the game runs:** save the file and it restarts within a second. A new file needs a game restart.
- **A script that fails stops,** with the file, line and reason in red on screen and in `RSMods_debug.txt`. Fix it and save.
- **To switch a script off,** move it out of the folder. File names may hold letters, digits, `-` and `_`.

## What a script can define

| Function | Runs |
|---|---|
| `on_song_enter()`, `on_song_exit()` | when a song starts and ends; a script saved mid-song also gets `on_song_enter` |
| `on_note(note)` | for every note the game judges, up to about 33 ms later |
| `on_song_tick()` | regularly during a song |
| `on_tick()` | regularly, everywhere |

`note` has `hit`, `counted` (part of the game's totals), `note_time`, `hit_time` (hits only), `string` (0 is the lowest) and
`fret` (single notes only), `chord` (chords only) and `player` (1 or 2). Times are in seconds.

## What a script can call

| Call | Does |
|---|---|
| `hud.set(id, text, { color = 0xRRGGBB, order = 50 })` | shows or changes a line at the top left; the options may be left out |
| `hud.clear(id)` | removes it |
| `game.state()` | `mode`, `paused`, `multiplayer`, `song_key`; nil while the game loads |
| `game.song()` | `song_key`, `path`, `tuning` (semitones from E Standard, low string first), `reference_hz`; nil outside a song |
| `hotkey(name, default, label, function)` | runs the function on a key press; see below |
| `store.get(key, default)`, `store.set(key, value)` | reads and keeps a number, text or true/false between games; `nil` removes it |
| `game.time()` | seconds into the song; nil outside one |
| `game.seek(seconds)` | jumps back in the song; returns false for a place ahead, or outside Learn a Song |
| `game.objects(kind)` | a group of things in the game to resize, move or recolour; see below |
| `screen.saturation(amount, in, hold, out)` | fades the picture to grey (0) or usual colours (1) and back; the last three are seconds, 60 at most together |
| `screen.color(red, green, blue, in, hold, out)` | the same for a tint: 1 is as usual, less takes that colour away, more adds it. `screen.color(1.1, 1, 1, 1, 2, 1)` is a gentle red, 1.3 a strong one |
| `log(...)`, `print(...)` | writes to `RSMods_debug.txt` |
| `request_fast_tick()` | asks for the next tick sooner, about 33 ms instead of 250 |

Lua's own `string`, `table`, `math`, `utf8` and `coroutine` are there. Files, programs, native libraries, `require` and `load`
are not. Each call may run 2 million instructions, and each script may use 16 MB.

### Things in the game

```lua
local numbers = game.objects("MeshGuitarNumber*")
numbers:resize(2)
```

`game.objects(kind)` takes the game's own name for a kind of object, or the start of one followed by `*`. The group has:

| Call | Does |
|---|---|
| `group:resize(times)` | makes them that many times bigger than the game does; 0.5 is half |
| `group:hide()` | shrinks them until they can't be seen; replaces `resize` |
| `group:move(x, y, z)` | moves them from where the game puts them; `z` is up |
| `group:rotate(x, y, z)` | turns them by that many degrees |
| `group:color(red, green, blue)`, `group:ambient_color(...)` | recolours lights; 1 is full, more is brighter |
| `group:tint(red, green, blue)` | recolours their surface, such as the fret numbers; 1 is full |
| `group:zoom(times)` | zooms a camera in; 0.5 zooms out |
| `group:restore()` | gives them back to the game |
| `group:list()` | what there is now: `kind`, `size`, `position`, `rotation`, `color`, `ambient_color`, `tint`, `field_of_view`; nil on the first call, so ask again next tick |

- **Changes last until you restore them,** and show only during a song. They also reach things that appear later. When the
  script stops, fails or is saved again, everything goes back.
- **Always relative to the game's own value:** `resize(2)` twice is still twice as big.
- **The calls return false when the game can't be changed,** and the log says why.
- **The notes, gutters and beat lines in play can only be resized or hidden.** The game draws many of them at once, in one
  shared colour.
- **`GRCameraBot` is the camera of the note highway.** `move` shifts the places the game steers it between, and `list`
  reports the far one.
- **Fades change the stage behind the highway.** The notes, the fretboard and the text keep their colours.
  A tint doesn't show while the stage is all grey.
- **A fade returns false while the last one of the same kind still runs.** It ends by itself, even when the script stops.

Kinds seen to work: `MeshGuitarNumber0` to `9` (fret numbers) and `MeshGuitarFretBar*`, both also with `tint`,
`MeshNotewayGutter`, `MeshBpm*` (beat lines) and `MeshNoteSingle*` (notes) with `resize` and `hide`,
`GRCameraBot` with `zoom` and `move`, `GRVenueActor*` and `GRVenueMesh` (the amps, the floor and the like),
`GRLoftCabinetScreen` (the amp's screen), and the lights `GRVenuePointLight`, `GRLoftSpotLight` and `GRLoftAmbientLight`, the
last with `ambient_color`. `game.objects("*"):list()` names the rest.

### Hotkeys

```lua
hotkey("toggle", "F6", "Note streak: show or hide", function() ... end)
```

Call it at the top level of the script, as early as you can: RSMods reads the hotkeys before the game is ready, when
`game.song()` is still nil. The default is `A` to `Z`, `0` to `9`, `F1` to `F10`, or `""` for none. The player can pick any
key in `RSMods.ini`, using the names RSMods uses there:

```ini
[Plugin.Lua-note_streak]
toggle = VK_F5
```

Give every hotkey a key of its own: when two share one, only one of them works.

A hotkey added while the game runs works after a restart. A changed function works as soon as the script is saved.

### Saved data

Each script has its own file, `saves\<script>.json` in the plugin's folder. It is written when a song ends, when the game
closes, and at most every 10 seconds in between. A script can keep 1,000 values, with texts up to 4 KB.

## Limits of the prototype

- No settings besides hotkeys yet.
- The configurator lists the hotkeys only of the scripts that were there when the plugin was packed.
- The instruction limit counts Lua code. One call into Lua's own functions, such as a slow `string.find` pattern, isn't cut short.

## Building

    sh test.sh                                      # tests, on macOS or Linux
    powershell Build.ps1 -RSModsDll <xinput1_3.dll>  # the plugin, on Windows; -Test runs the tests too

The DLL is one built from this checkout. CI doesn't build LuaHost yet.

`lua/` is Lua 5.4.9 from lua.org, unchanged, without its two command-line programs.
