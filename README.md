# The Rocksmith Mods that nobody asked for

[![Windows build](https://github.com/Lovrom8/RSMods/actions/workflows/windows.yml/badge.svg?branch=develop)](https://github.com/Lovrom8/RSMods/actions/workflows/windows.yml)

## RSMods 2.0
2.0 is the biggest update we've ever made: a brand new configurator, a pile of new mods, and a rewrite of nearly everything under the hood. See [the changelog](CHANGELOG.md) for the whole list.

RSMods works on both the regular Steam build of Rocksmith 2014 Remastered and the Learn & Play edition. If it doesn't recognise your game's executable, it stays out of the way instead of patching the wrong thing.

## Features:

Every mod is switched on and off in the configurator (`RSMods.exe`, in the `RSMods` folder inside your game folder). While you're playing, press **F9** to change most settings without leaving the game.

### Startup and profiles

* **Ultrafast Load** - **On by default**
  * Starts the game and adds your songs much faster, most of all with a big song library. The intro is skipped, our song scan overlaps the game's own loading, and new songs are picked up without rescanning everything. If you see problems at startup or with your song list, switch it off.

* **Load Profile Automatically** - **On by default**
  * Skips the Uplay sign-in (which doesn't work anymore anyway) and the profile screen, and drops you straight into your profile. Pick which one in the configurator, or leave it empty to load the profile you picked last. This replaces the old Fork-in-the-toaster mod, which got you there by spamming Enter. If signing in gives you trouble, set Uplay Login to Ask to get the game's own login back.

* **Fast Profile Load/Save** - **On by default**
  * Big profiles can freeze Rocksmith for minutes when it loads them, and crash it when it saves them. This mod loads and saves them in pieces instead, so the game keeps running. Because it changes how your profile is saved, it needs Backup Profile on, and only runs once your profiles have been backed up.

* **Backup Profile** - **On by default**
  * Every time you play Rocksmith there is an extremely small chance your save gets corrupted, and most of the time there's no way back. RSMods backs up your profiles every time you open the configurator, and every 10 minutes while the game runs (only when your save changed). Backups go in the `Profile_AutoBackups` folder next to the game: the last hour, 6 hourly, 4 quarter-daily and 30 daily backups are kept.

* **Force ReEnumeration**
  * Normally after adding a new song to your collection, you would have had to either restart the game, or enter the in-game Shop in order for the game to recognize the new songs.
  * **Options**
  1. Automatic - watches your dlc folder and adds new songs as they arrive (even while a song is playing!). Songs you remove are noticed too, a song that's still being copied waits until it's finished, and the song list you have open refreshes on its own.
  2. By hotkey - press a hotkey to force the game to enumerate your songs.

* **Custom Song List Titles**
  * Normally those are not customizable in-game and simply listed as SONG LIST 1 to SONG LIST 6. Now you can customize those, making for example, a song list for only B Standard songs, only Exercise songs, etc.
  * Extra song lists (up to 20, added in the configurator under Profiles) can be filled with the in-game Song List Editor, used as a filter in Learn a Song and Song Arcade, and picked in Non-Stop Play. Without RSMods, Non-Stop Play only offers the first 6.

* **Release Dates for Songs** - **On by default**
  * Makes the DATE ADDED sort work for songs the game has no date for. Official DLC uses its US release date; any other song falls back to the date its file was last modified. Songs from the last 14 days (you can change that) stay at the top as NEW.

* **Group Custom Songs by Author** - **On by default**
  * The SOURCE sort groups your custom songs by their author, with a heading for each. Official songs are grouped by where they came from (RS:R DLC, RS:R, RS1 DLC, RS1).

* **Group Songs by Album**
  * The ARTIST sort in Learn a Song groups each artist's songs by album, with a heading for each album instead of each letter. Songs in an album are listed by title.

* **Sort by Tuning**
  * Sorting a song list by tuning gives every tuning its own group, instead of grouping different tunings together such as Eb Standard and F Standard. Nothing to switch on.
  * Turn on **Sort Tunings in Tuning File Order** to follow the order of your custom tunings list instead. Tunings that aren't in the list come after it. A changed order needs a game restart.

* **CDLC Badge on Custom Songs** - **On by default**
  * Shows a "CDLC" badge on custom songs in Learn a Song, Nonstop Play and Tone Designer, the way RS1 songs show "RS1". A song counts as custom when its package was made with the custom song tools.

* **Screenshot Scores**
  * If keeping track of your improvements is your jam, you may want to use this option which will tell Steam to take a screenshot of your latest playthrough for you. It uses the default key bind in Steam of F12, to take a screenshot when the post song results screen is displayed.

### Practice

* **Metronome**
  * Plays a click on every beat of the song, with a different sound on the first beat of each measure. It stays quiet during the count-in and cuts through the song mix. Use your own WAV files if you don't like ours, set the volume up to 300% for loud songs, and nudge the timing if the clicks don't line up. Toggle it in game with **M**. Untested on the Learn & Play edition.

* **Linear Riff Repeater**
  * By default, the speed for Riff Repeater is not linear - In standard Rocksmith 2014: 68% speed in Riff Repeater = 50% real speed. With this mod: 68% speed in Riff Repeater = 68% real speed.

* **Allow Riff Repeater Speed Above 100**
  * For whatever reason TTFAF is not fast enough for you, you can now play it in Riff Repeater with speeds over 100% (up to 400%, as far as the game's audio engine goes). :)
  * **Options**
 Riff Repeater Speed Increment - we suggest you use 2 as the minimum value here. This means every key press will increase the speed of the track by 2%. This gives you the most flexibility on how fast you want the song to be.

* **Enable looping**
  * Allows you to loop sections of songs. This differs from Riff Repeater as we let you pick sections by the amount of time using specialized keybindings to set the loop beginning and the loop end. You can also mute the song on every other loop, to hear yourself play without it.

* **Allow rewinding**
  * If you mess up a section and want to retry it, you can go back in time for a set amount of seconds.

* **Custom Non-Stop Play timer**
  * The timer between songs in Non-stop play is 10.9 seconds by default and a lot of people find this timer to be too long. With this mod, you can change the amount of time between each song (down to 2 seconds due to technical limitations).

* **Score Attack Speed Integrity** - **On by default**
  * Change the song speed during a run and that run doesn't save a Score Attack high score, post to the leaderboard or update Learn a Song mastery, even if you set it back to 100%. Badges and some stats can still change. Steam build only for now.

### Audio

* **Volume Control**
  * In case you are playing a song which is unusually low in volume, or is ear-piercingly loud, by invoking the functions of AudioKinetic audio engine used by the game, you can now change the volume on the fly, without going in to the mixer. Every mixer channel has its own key (song, both players, microphone, voice-over and SFX), plus a hidden Master Volume. You can also set separate volume down keys, and keys that mute any of these channels.

* **Remove song previews**
  * In case you don't like hearing song previews while scrolling through your song list, they can also be disabled.

* **Play audio in background**
  * Allows you to listen to Rocksmith with the game in the background (alt-tabbed out of the game), without Alt+Tab pausing your song.

* **Prevent Pause Mid Song** - **On by default**
  * Keeps a song playing when the game window loses focus, instead of pausing it.

* **Alternative sample rates for sound output**
  * Rocksmith normally needs sample rate of 48kHz, but this mod tells the game to look for a sample rate that you set. Doing this enables you to use headphones/speakers that don't support 48kHz (eg. some Bluetooth headphones). This won't save you from latency, but at least BT headphones will work in the game.

* **Override input volume**
  * Now you can turn your guitar or bass up to 11! Rocksmith sets what volume it wants to listen to your cable at, but this mod allows you to bypass that restriction by changing it to whatever you set.

* **Measured Input Calibration** - **Opt-in**
  * Steers the input gain from the live detector level and saves a measured noise floor, with its own calibration panel and offset for each player in multiplayer.
  * Its sibling, **Fix Clamped Input Gain**, restores the default input gain at startup if calibration stored the maximum.

### On-screen info

* **Show Current Note**
  * While we still don't have a way of forcing the game to show the pause menu tuner while you are playing, you can enable this budget version to see which note you are currently hitting, so that you can finally hit 100% instead of missing those pesky bends due to _bad note detection_.

* **Show Song Timer**
  * Show a timestamp of your current position in a song.

* **Display Current Accuracy**
  * Shows your current note-hit accuracy percentage on screen while playing.

* **Show FPS Counter**
  * Frame rate in the corner of your choice, with optional readouts for frame time, the longest frame, boot time and time since launch.

* **Missed Note Dots**
  * Puts a white dot under the skyline at each note you miss, so you can see where in the song the misses were.

### Highway and scenery

* **Toggle Loft**
  * If you are a streamer, this one may especially come in handy. The background behind the noteway (be it a crowd in the venue or just a plain wall), can now be removed on the fly and replaced with a dark background. It is suggested that you also turn off "Venue Mode" in the game settings as this will help with performance a little as well as make sure you don't have the colored showlights being displayed. The all black background can then be "keyed out" in OBS using a Luma key set for black (luma key works better than chroma key for this), effectively giving you the ability to make the note highway "float" over whatever background you use. To you while playing, or recording game footage locally, it will just appear as an all black background.
  * **Options** - loft can be automatically toggled off as soon as the game is started or only when in a song, or by pressing the hotkey that you define.

* **Greenscreen Wall**
  * Similar to Toggle Loft, but only applied to the background wall. This keeps the amps visible and a few of the other UI elements that are removed with Toggle Loft.

* **Removal of certain visual game elements**
  * Again something which may come in handy if you are a streamer (or just prefer your screen to be as uncluttered as possible), you can now remove certain elements from the screen
  * **Options**
  1. Headstock
  2. Skyline (Dynamic Difficulty bars at the top)
  3. Frets
  4. Inlays
  5. Lane Markers
  6. Lyrics
  7. Fingerprints

* **Ultrawide**
  * Rocksmith uses the full width of 21:9 and 32:9 displays instead of assuming 16:9. There's no switch: it simply applies when your window is wider than 16:9.

### Colors

* **Extended Range Mode**
  * Rocksmith by default doesn't officialy support 7 (or more) string guitars or 5 string bass, even though a few low-tuned songs have been released as official DLC.
    Hence with the power of DX9, GDI+ and some smart reverse engineering, when it detects that a song is in a tuning lower than the set threshold, the color scheme    will change accordingly. What that means is that no more will your brain be confused because the lowest string is colored red (usually indicating the low E string), while you actually need to play the low B! So effectively all the strings will be shifted one place down.
   * **Options**
   1. ZZ's color set - this mode will replicate the default color of high B string (the teal / green used in colorblind mode) and make it match the color of the low B string (7-th string) - [See the ER mode in action](https://www.youtube.com/watch?v=FPjFwt-Dpdo). Note this video is from an older mod method, but the way it displays in game is the same, the enabling of it is now just all done automatically based on tuning, rather than enabling "Colorblind" mode.
   2. Custom color set - defined by you as the colorblind color set in the settings, it will be used only in extended range mode songs, while regular songs will use the normal colors
   ** Known bugs: Some highlights for accented open strings or HO / PO notations, flicker between the default colors and the modified ER mode colors.
                  The string pegs shown in the tuner are not changed correctly. The colors change when the song starts, not in the tuner, meaning on first ER use, default colors will be shown in the tuner. It also means that if you last played an ER song, then go back to a standard tuned song - the pegs in the tuner will still show in ER colors.

* **Custom String Colors**
  * It doesn't all have to be fun and games, so instead of a rainbow, your strings can also be permanently changed in your own color set. Turn on Use Exact Colors to have them shaded the way the game shades its own, instead of the lighter look.

* **Custom Highway Colors**
  * Change the colors of the noteway, its sides and the fret numbers. Can be useful for streamers who want to make the noteway invisible.

* **Rainbow Strings** and **Rainbow Notes**
  * A fun mod which will continously hue-shift the colors of your strings (or your notes), making them look like a rainbow!

### Tuning

* **Auto tune your pedal**
  * If you own a Digitech Whammy DT, Whammy 4, Whammy 5 or Bass Whammy and have a device capable of sending MIDI program controls, such as a simple USB-to-MIDI cable or a MIDI output port on an interface, you may find this useful - automatically change the tuning of your guitar to the tuning of the current song without touching the pedal (works even with odd tunings like A443 or similar). Anything else that listens to MIDI can be set up as a Software Pedal.
  * Connect your MIDI cable to the MIDI IN port of the pedal and select the MIDI device in the configurator. Then either let it tune on its own in the tuner, or bind the Tune MIDI Pedal key and press it in the tuner. This assumes your guitar is in E Standard or Drop D when setting the amount of steps the pedal needs to shift, be that pitching up or down; if it isn't, set your tuning offset (also changeable in game). You'll see the lights on the pedal turn on when the mod is activated and it will auto de-activate when on the post song results screen.

  * For multiplayer, enable Player 2 on the MIDI page and select their output, pedal, tuning offset and timing. Player 1 keeps the original settings. Either player can use Auto Tune alone. Set each offset for the physical tuning of that player's instrument.
  * Two pedals can use separate MIDI outputs. If both players share an output, configure the receiving devices or software to listen on different channels. A single pitch shifter acting on both instruments cannot apply two different shifts.
  * For example, set Player 1's Software Pedal to Program Change on channel 1 and Player 2's to Control Change on channel 2, controller 15. Give each player a trigger for each shift they use and a value to restore when the song ends. The Software Pedal editor numbers channels from 1 to 16. The INI and the Player 2 hardware channel setting use 0 to 15. If the two setups share a port and channel, RSMods skips Player 2 to protect Player 1's tuning.

* **Extended note detection**
  * Rocksmith ignores anything below C1, so a bass tuned more than four semitones down could never be heard. RSMods lowers that to F#0. Nothing to switch on.

### Game and window

* **In-game settings window** - **On by default**
  * Press **F9** in game to change mod settings without leaving Rocksmith. Changes are saved like changes made in the configurator. Most apply right away; a few, like Fix Broken Tones, take effect the next time you start the game.

* **Update Notice** - **On by default**
  * The main menu tells you when a newer RSMods or RS_ASIO is out, and where to get it. Nothing is downloaded or installed for you.

* **GuitarSpeak**
  * What hides behind this mysterious name is an exciting feature that will let you control the game by playing certain notes on your guitar (fully customizable!). Forget your keyboard and mouse, guitar is where it's at! There is an option to continue to use it while in the tuner - it is off by default as it can cause issues, but if you're happy to continue using it there - hit that button. It is OFF while in a song, tuning menus, and calibration menus by default.

* **Start RS on secondary monitor**
  * Makes Rocksmith run on your second monitor. Though, make sure to pay attention to the tooltips!

* **Menu Speed**
  * Runs menus, tuners, camera moves and fades up to 10 times faster (3x by default), and optionally the animations during songs (2x by default). Song audio and note detection are not affected.
  * Off by default. It speeds up the game's clocks, so time the game counts in menus may run faster too.

* **Both Players Disconnected**
  * Lets multiplayer start when both profiles have Disconnected selected. Restart the game after switching it on.

* **Bypass 2+ RealToneCable popups**
  * Allows you to have two Real Tone Cables plugged in while playing singleplayer. Without the mod Rocksmith will stop you from doing this.

* **Oculus / Meta headset crash fix**
  * When you try to open Rocksmith with an Oculus / Meta headset connected to your PC, it typically crashes. RSMods now avoids that crash, and others caused by faulty Plug and Play devices, on its own. Nothing to switch on.

* **Fix Broken Tones** - **On by default**
  * When playing some songs, the tone system may just give up and constantly play the clean tone, no matter the currently enabled tone. To fix this, you normally have to restart your game to get tones working again, but this mod may just help the game recover without restarts.

* **Twitch and Crowd Control**
  * Let your viewers mess with your game: Twitch channel rewards and Crowd Control effects can trigger effects in your game while you stream. Set them up under Twitch in the configurator.

### GUI-only mods

These change the game's files instead of running in the DLL, so removing the DLL does not undo them. Use Restore original files in the configurator, or verify your game files in Steam, to get back to stock.

* **Fast Load**
  * If you are running the game from an SSD or especially an NVMe SSD drive, you will enjoy this one - it skips the intro screens and lets you load the game in a matter of seconds. It checks your drive first: HDDs and unknown drives ask for confirmation, and NVMe drives can opt into the fastest variant.

* **Custom Tunings**
  * By default, the game has a fairly limited set of tunings it can recongnize and in cases where it doesn't find in the list, it will just display CUSTOM TUNING. And that isn't of much help, is it? But don't worry, you can now make the game know that a B Standard song is actually B Standard, and not just _Custom Tuning_ :(
  Together with the list we include, you can add your own tunings if you find some which aren't included in the list. The up and down arrows change the order of the list, which **Sort Tunings in Tuning File Order** can follow.

* **EXIT GAME in the menu**
  * As useful of a device your mouse is, it is not really the most convenient option when you want to exit the game. And until now, you had to use the said mouse to do that, but fret no more. It took only six and a half years, but now you can exit the game by pressing EXIT GAME in the menu (which replaces the UPLAY button, and let's be honest, no-one used that).

* **Enable Direct Connect Mode** - https://youtu.be/H6nAB5ogfeU
  * This mod enables a hidden input mode that UbiSoft made - but for unknown reasons disabled for release. It is basically Microphone Mode - but with the tone simulations enabled.
  ** Known issues; Some interfaces report the guitar input channel as one that the game isn't expecting, in this case - Direct Connected mode may not work for you particularly well. If you want to test before applying - go into Microphone Mode and see if your interface lets you have some note detection. If it does - then DC mode should work for you once enabled.

* **Turn it up to eleven**
  * Makes the whole game louder by installing a Wwise init bank with the volume turned up.

* **More than five arrangements**
  * Songs with more than five arrangements become playable: Learn a Song and Score Attack show them four at a time, with a scroll bar.

* **Change Default tones**
  * Add your favorite tones to slot number 1 on the tone stick. This is the default tone that is applied when the game loads up. There is a separate one saved for Lead, Rhythm and Bass. You need to have a tone saved in your profile. It does not need to be assigned to a "tone stick" slot for the configurator to be able to load it and then set it as the new default.

  * Note: While the ability to change the tone of the Emulated Bass is available and can be added easily, we do not want to edit this tone nor do we condone anyone editing this tone. The Emulated Bass tone has a unique characteristic where it's always the same tone either in song, or in the menus. For this reason we believe that the default tone is most likely the best option to pick for the extensive range of songs / genres it can be used in.

* **Change Default Guitarcade tones**
  * If you just can't stand the sound of the tones in a Guitarcade game, you can change them here.

* **Sound packs**
  * Import, export and repack sound packs for the game's audio. Converting your own audio (FLAC works too) needs Wwise 2019-2023 installed.

### The configurator

* Search every mod, setting and hotkey from the top bar (**Ctrl+F**).
* Every mod on one page, grouped by category. Changes save as you make them.
* A Home page with your playing stats, and a Hotkeys page with a keyboard that shows which keys are taken (and by what).
* One switch to turn off all mods at once, and reset buttons for settings and colors.
* Report an issue straight to GitHub, already filled in with your setup.
* Light and dark themes, your own accent color, and Reduce motion if the animations aren't for you.

## Installation:
* There's two options as how this mod can be installed:
1. Download `RS2014-Mod-Installer.exe` from the [Releases page](https://github.com/Lovrom8/RSMods/releases) and run it. It finds Rocksmith in any of your Steam library folders (or asks you to point it to the right one), puts the mod in the game folder as `xinput1_3.dll`, the configurator in the `RSMods` folder next to it, and adds a desktop shortcut. If another program's `xinput1_3.dll` is already there, it asks before replacing it, and a failed upgrade rolls back instead of leaving a half-installed mod behind.
2. Manually build the DLL and copy `xinput1_3.dll` to the root folder of Rocksmith 2014 RM. Run the configurator once to write `RSMods.ini` with every default, or create it yourself with the options [shown below](https://github.com/Lovrom8/RSMods#settings-rsmodsini).
   If it is installed in the most common folder (C drive, Program Files/Steam/Steamapps), VS will attempt to copy the DLL to the folder for your convenience.

### Running under Wine / Proton
Install RSMods into the Rocksmith 2014 wineprefix using protontricks, then add this to the Rocksmith 2014 launch options in Steam:

```
WINEDLLOVERRIDES="xinput1_3=n,b" %command%
```

## Requirements:
* Latest Steam version of Rocksmith 2014 Remastered on Windows, or its Learn & Play edition, https://store.steampowered.com/app/221680/Rocksmith_2014_Edition__Remastered/
* MS Visual C++ 2015-2022 Redistributable for the DLL. The configurator and installer are self-contained; no separate .NET runtime is required.
* Windows x64. Sorry Mac users, RS on Mac is its own beast altogether, so we only support the Windows version.
  
## Dependencies:
* DLL: DirectX 9 SDK, ImGUI, GDI+, Detours, RtMidi, SimpleIni and nlohmann/json - all of which are included in the project folder and should require no additional installations to compile and use the project
* Setup as C++20 / VS2022 project
* Configurator and installer: .NET 10 and Avalonia, with [DLC Builder](https://github.com/iminashi/Rocksmith2014.NET)'s libraries (in `Deps/`) for reading and writing the game's files
* Contributing a mod? Start with [`AGENTS.md`](AGENTS.md) and [`DLL/Framework/README.md`](DLL/Framework/README.md), and see [`DLL/ExternalMods/README.md`](DLL/ExternalMods/README.md) for keeping a mod in its own repo

## Settings (`RSMods.ini`)

The DLL (`DLL/Settings.cpp`) and GUI both read/write the same `RSMods.ini` in the Rocksmith install folder. Prefer the GUI, but you can edit by hand. Each mod declares its own keys and defaults in its `Settings()` schema (exported to `mods.manifest.json`); the DLL loads them in `Settings::ReadModSettings`, and the GUI writes any missing default on first run.

Format is standard INI: `[Section]` then `Key = Value` (spaces around `=` are fine).

### `[SongListTitles]`
| Key | Default | Values | Info |
| --- | ------- | ------ | ---- |
| `SongListTitle_1` … `SongListTitle_20` | `SONG LIST` (GUI first-run uses `Define Song List N Here`) | string | Custom names for the 6 stock song lists plus 14 extra lists (profile-modified). Keep under ~25 characters. |

### `[Keybinds]`
All keybinds use [Virtual-Key names](https://docs.microsoft.com/en-us/windows/win32/inputdev/virtual-key-codes) (include the `VK_` prefix), e.g. `VK_F3`, `VK_MEDIA_PLAY_PAUSE`. Leave empty to disable. DLL fallbacks if a key is missing are shown in parentheses.

| Key | DLL fallback | Info |
| --- | ------------ | ---- |
| `ToggleLoftKey` | `T` | Toggle loft / black background. Requires `ToggleLoft = on`. |
| `ShowSongTimerKey` | `I` | Toggle song timer. Requires `ShowSongTimer = on`. |
| `ForceReEnumerationKey` | `F` | Force DLC re-enumeration. Requires ForceReEnumeration not `off`. |
| `RainbowStringsKey` | `V` | Toggle rainbow strings. Requires `RainbowStrings = on`. |
| `RainbowNotesKey` | `N` | Toggle rainbow notes. Requires `RainbowNotes = on`. |
| `RemoveLyricsKey` | `L` | Toggle lyrics. Requires `Lyrics = on`. |
| `RRSpeedKey` | `R` | Adjust RR speed by `RRSpeedInterval` (hold Shift to decrease). Requires `RRSpeedAboveOneHundred = on`. |
| `TuningOffsetKey` | `O` | Change MIDI auto-tune offset in-game. |
| `ToggleExtendedRangeKey` | `E` | Toggle Extended Range mode on/off. |
| `LoopStartKey` | `Y` | Mark loop start. Requires `AllowLooping = on`. |
| `LoopEndKey` | `U` | Mark loop end. Requires `AllowLooping = on`. |
| `RewindKey` | `Z` | Rewind by `RewindBy` ms. Requires `AllowRewind = on`. |
| `MetronomeToggleKey` | `M` | Toggle the metronome clicks. Requires `MetronomeEnabled = on`. |
| `ToggleSettingsMenuKey` | `VK_F9` | Open / close the in-game settings window. Requires `SettingsMenuEnabled = on`. |
| `ReloadSettingsKey` | _(empty)_ | Ctrl + this key reloads `RSMods.ini` in game. |
| `ManualMidiAutoTuneKey` | _(empty)_ | Tune the MIDI pedal now, in the tuner. Requires `AutoTuneForSongWhen = manual`. |

Visual key reference: ![Virtual keys](https://i.imgur.com/lpNv3yG.png). Stream Deck users often use `VK_F13`–`VK_F24`.

### `[Audio Keybindings]`
Same VKey format. Mixer and volume adjustment keys require `VolumeControl = on`. Use Control with the key to decrease volume, or give the channel its own volume down key. Step size is `VolumeControlInterval`.

Assign player mute keys under Hotkeys > Audio Keybindings, even if you had them set in an earlier version. The old bindings are ignored. A popup shows each change.

| Key | DLL fallback | Info |
| --- | ------------ | ---- |
| `MasterVolumeKey` | `5` | Master volume (not shown in in-game mixer). |
| `SongVolumeKey` | `6` | Song / music volume. |
| `Player1VolumeKey` | `7` | Player 1 instrument volume. |
| `Player2VolumeKey` | `8` | Player 2 instrument volume. |
| `MicrophoneVolumeKey` | `9` | Microphone volume. |
| `VoiceOverVolumeKey` | `0` | Voice-over volume. |
| `SFXVolumeKey` | `S` | SFX volume. |
| `MasterVolumeDownKey`, `SongVolumeDownKey`, `Player1VolumeDownKey`, `Player2VolumeDownKey`, `MicrophoneVolumeDownKey`, `VoiceOverVolumeDownKey`, `SFXVolumeDownKey` | Unbound | Turn that channel down without holding Control. |
| `DisplayMixerKey` | `P` | Show selected volume / mixer display. |
| `MuteMasterKey` | Unbound | Mute / unmute everything while Volume Control is on. |
| `MuteSongKey` | Unbound | Mute / unmute the song while Volume Control is on. |
| `MutePlayer1Key` | Unbound | Mute / unmute player 1 during a song while Volume Control is on. |
| `MutePlayer2Key` | Unbound | Mute / unmute player 2 during a song while Volume Control is on. |
| `MuteMicrophoneKey` | Unbound | Mute / unmute the microphone while Volume Control is on. |
| `MuteVoiceOverKey` | Unbound | Mute / unmute the voice-over while Volume Control is on. |
| `MuteSFXKey` | Unbound | Mute / unmute the sound effects while Volume Control is on. |
| `ChangedSelectedVolumeKey` | `B` | Cycle which volume the volume keys adjust. |

### `[Toggle Switches]`
| Key | Default | Values | Info |
| --- | ------- | ------ | ---- |
| `ToggleLoft` | `off` | on/off | Black out venue loft / background. |
| `VolumeControl` | `off` | on/off | Enable mixer and volume adjustment keys. |
| `ShowSongTimer` | `off` | on/off | Enable song timer. |
| `ForceReEnumeration` | `off` | `off` / `manual` / `automatic` | Re-scan DLC for new songs. |
| `RainbowStrings` | `off` | on/off | Rainbow string colors. |
| `RainbowNotes` | `off` | on/off | Rainbow note colors. |
| `ExtendedRange` | `off` | on/off | ER color remap for low tunings. |
| `ExtendedRangeDropTuning` | `off` | on/off | Also trigger ER on drop tunings. |
| `ExtendedRangeFixBassTuning` | `off` | on/off | Fix bad bass string 4/5 tuning on some charts. |
| `CustomStringColors` | `0` | `0` / `1` / `2` | `0` = stock colors, `1` = ZZ set, `2` = `[String Colors]`. |
| `SeparateNoteColors` | `off` | on/off | Use separate note colors (see `SeparateNoteColorsMode`). |
| `Headstock` | `off` | on/off | Remove headstock. |
| `Skyline` | `off` | on/off | Remove DD skyline bars. |
| `GreenScreenWall` | `off` | on/off | Remove back wall only (keep amps). |
| `Fretless` | `off` | on/off | Remove fret wire. |
| `Inlays` | `off` | on/off | Remove inlays (stock dots only). |
| `RemoveFingerprints` | `off` | on/off | Remove fingerprint / hand indicators. |
| `FastProfileLoadAndSave` | `on` | on/off | Load and save big profiles in pieces, so the game doesn't freeze or crash on them. |
| `ToggleLoftWhen` | `manual` | `startup` / `song` / `manual` | When loft toggles. |
| `ToggleSkylineWhen` | `song` | `startup` / `song` | When skyline is removed. |
| `LaneMarkers` | `off` | on/off | Remove unused lane markers. |
| `Lyrics` | `off` | on/off | Remove lyrics. |
| `RemoveLyricsWhen` | `manual` | `startup` / `manual` | When lyrics are removed. |
| `GuitarSpeak` | `off` | on/off | Guitar notes as key presses (see Guitar Speak). |
| `RemoveHeadstockWhen` | `song` | `startup` / `song` | When headstock is removed. |
| `ScreenShotScores` | `off` | on/off | Steam screenshot on song end (Steam screenshot key = F12). |
| `RRSpeedAboveOneHundred` | `off` | on/off | Allow Riff Repeater speed above 100%. |
| `MidiSongSpeed` | `off` | on/off | Set the song speed from control change messages on `MidiInDevice`. Requires `RRSpeedAboveOneHundred = on`. |
| `AutoTuneForSong` | `off` | on/off | MIDI auto-tune for supported pedals. |
| `AutoTuneForSongP2` | `off` | on/off | Enable Player 2 MIDI auto-tune in multiplayer. Append `P2` to the corresponding device, timing, pedal, offset, chords and software mapping keys in their usual sections. |
| `AutoTuneForSongDevice` | _(empty)_ | string | MIDI out device name. |
| `MidiInDevice` | _(empty)_ | string | MIDI in device name. |
| `AutoTuneForSongWhen` | `manual` | `manual` / `tuner` | When auto-tune fires. |
| `AutoTuneForSoftwareSemitoneSettings` | _(empty)_ | string | Software pedal drop-tune config. Format: `OffChannel, PC\|CC, CC Channel`. |
| `AutoTuneForSoftwareSemitoneTriggers` | _(empty)_ | string | Semitone ↔ PC/CC map, e.g. `0 66, 1 77, -2 22`. |
| `AutoTuneForSoftwareTrueTuningSettings` | _(empty)_ | string | Software pedal true-tuning config. |
| `AutoTuneForSoftwareTrueTuningTriggers` | _(empty)_ | string | True tuning ↔ PC/CC map, e.g. `432 32, 455 2`. |
| `ChordsMode` | `off` | on/off | Pedal chords mode (with AutoTuneForSong). |
| `ShowCurrentNoteOnScreen` | `off` | on/off | Show current note name (single notes only). |
| `OnScreenFont` | `Arial` | font name | Font for on-screen text. |
| `ProfileToLoad` | _(empty)_ | profile name | Profile for `ProfileAutoLoad`. Empty loads the profile you picked last. |
| `ShowSongTimerWhen` | `manual` | `automatic` / `manual` | When song timer is shown. |
| `SecondaryMonitor` | `off` | on/off | Launch Rocksmith on secondary monitor. |
| `SongPreviews` | `off` | on/off | Disable song previews in the song list. |
| `OverrideInputVolumeEnabled` | `off` | on/off | Override RealTone / input volume. |
| `OverrideInputVolumeDevice` | _(empty)_ | device name | Input device for volume override. |
| `AllowAudioInBackground` | `off` | on/off | Keep audio when alt-tabbed. |
| `BypassTwoRTCMessageBox` | `off` | on/off | Allow two RTCs in singleplayer without popup. |
| `LinearRiffRepeater` | `off` | on/off | Linear RR speed (68% UI = 68% real). |
| `AltOutputSampleRate` | `off` | on/off | Use non-48 kHz output sample rate. |
| `AllowLooping` | `off` | on/off | Custom loop markers (LoopStart/End keys). |
| `LoopingAlternateMute` | `off` | on/off | Mute the song on every other pass of a custom loop. Requires `AllowLooping = on`. |
| `AllowRewind` | `off` | on/off | Rewind key. |
| `UseCustomNSPTimer` | `off` | on/off | Custom Non-stop Play inter-song timer. |
| `DisplayCurrentAccuracy` | `off` | on/off | Show current accuracy on screen. |
| `MissedNoteDotsEnabled` | `off` | on/off | White dot under the skyline at each missed note. |
| `AddAuthorSort` | `on` | on/off | Group custom songs by author in the SOURCE sort. Needs a game restart. |
| `CustomSongBadge` | `on` | on/off | Show a CDLC badge on custom songs in the song lists. |
| `GroupArtistSortByAlbum` | `off` | on/off | Group songs by album in Learn a Song's ARTIST sort. |
| `TuningSortFollowsFile` | `off` | on/off | Sort tunings in the order of your custom tunings list. A changed order needs a game restart. |
| `SongDatesEnabled` | `on` | on/off | Release dates for the DATE ADDED sort. Needs a game restart. |
| `MetronomeEnabled` | `off` | on/off | Metronome clicks on every beat. Needs a game restart. |
| `FpsCounterEnabled` | `off` | on/off | Show the FPS counter. |
| `FpsCounterFrameTime` | `off` | on/off | FPS counter: average frame time (ms). |
| `FpsCounterLongestFrame` | `on` | on/off | FPS counter: longest frame of the last second (ms). |
| `FpsCounterBootTime` | `off` | on/off | FPS counter: seconds from launch to the main menu. |
| `FpsCounterUptime` | `off` | on/off | FPS counter: seconds since the game started. |
| `FpsCounterCorner` | `top left` | `top left` / `top right` / `bottom left` / `bottom right` | Corner for the FPS counter. |
| `SettingsMenuEnabled` | `on` | on/off | In-game settings window (`ToggleSettingsMenuKey`). |
| `UpdateNoticeEnabled` | `on` | on/off | Main menu notice when a newer RSMods or RS_ASIO is out. |
| `UseExactColors` | `off` | on/off | Shade custom string / note colors the way the game shades its own. |
| `ScoreAttackSpeedIntegrity` | `on` | on/off | No Score Attack high score, leaderboard post or Learn a Song mastery after a speed change. Steam build only. |
| `BothPlayersDisconnectedEnabled` | `off` | on/off | Allow multiplayer with Disconnected selected on both profiles. Needs a game restart. |

### `[String Colors]`
Hex colors without `#` (e.g. `FF4F5A`). Indices `0`–`5` = low E … high E. `_N` = normal songs; `_CB` = Extended Range / colorblind palette (DLL defaults below).

| Key | Default (N) | Default (CB / ER, DLL) |
| --- | ----------- | ---------------------- |
| `string0_N` / `string0_CB` | `FF4F5A` | `C12A2A` |
| `string1_N` / `string1_CB` | `E2C102` | `A3F400` |
| `string2_N` / `string2_CB` | `1DACF9` | `1DACF9` |
| `string3_N` / `string3_CB` | `FF9216` | `DB7F41` |
| `string4_N` / `string4_CB` | `3FCC0C` | `00C68E` |
| `string5_N` / `string5_CB` | `C825ED` | `7648A8` |
| `note0_N` … `note5_N` | same as strings_N | |
| `note0_CB` … `note5_CB` | same as strings_CB | |

### `[Mod Settings]`
Numeric values used by the DLL (`customSettings`). Times are **milliseconds** unless noted.

| Key | Default | Values / range | Info |
| --- | ------- | -------------- | ---- |
| `ExtendedRangeModeAt` | `-5` | `-12` … `-2` | Semitones below E Standard when ER triggers (`-2` = D, `-5` = B, `-12` = octave down). |
| `CheckForNewSongsInterval` | `5000` | ms | Poll interval for automatic re-enumeration. |
| `RRSpeedInterval` | `2` | e.g. `-50` … `50` | % change per RRSpeedKey press. |
| `TuningPedal` | `0` | `0`–`5` | `0` = none, `1` = Whammy DT, `2` = Bass Whammy, `3` = Whammy 5, `4` = software pedal, `5` = Whammy 4. |
| `TuningOffset` | `0` | `-3` … `12` | MIDI auto-tune offset from E Standard (not ER threshold). |
| `VolumeControlInterval` | `5` | e.g. `1`–`100` | % step for volume keys. |
| `SecondaryMonitorXPosition` | `0` | int | Virtual desktop X of secondary monitor top-left. |
| `SecondaryMonitorYPosition` | `0` | int | Virtual desktop Y of secondary monitor top-left. |
| `MenuSpeedEnabled` | `off` | on/off | Run menus, tuners, camera moves and fades faster. |
| `MenuSpeedMultiplier` | `3` | 1-10 | How many times faster outside of songs. |
| `MenuSpeedInSongs` | `off` | on/off | Also speed up animations while you play a song. |
| `MenuSpeedSongMultiplier` | `2` | 1-10 | How many times faster animations run during a song. |
| `SeparateNoteColorsMode` | `0` | `0` / `1` / `2` | `0` = same as strings, `1` = stock note colors, `2` = custom note colors. |
| `OverrideInputVolume` | `17` | `0`–`100` | Input volume override (Rocksmith’s stock “default” is 17). |
| `AlternativeOutputSampleRate` | `48000` | e.g. `44100`, `48000` | Used when `AltOutputSampleRate = on`. |
| `LoopingLeadUp` | `0` | ms | Lead-in before custom loops. |
| `RewindBy` | `5000` | ms | How far rewind jumps. |
| `RewindLeadup` | `2000` | ms | Grey note / lead-up adjust after rewind. |
| `CustomNSPTimeLimit` | `10000` | ms | Non-stop Play wait between songs (UI min ~2 s). |
| `OnScreenFontSize` | `24` | e.g. `8`–`80` | On-screen text size. |
| `UltrafastLoad` | `on` | on/off | Faster startup and song scans. Needs a game restart. |
| `UplayLogin` | `skip` | `skip` / `ask` | Skip the Uplay sign-in, or show the game's own login. |
| `ProfileAutoLoad` | `on` | on/off | Load a profile at startup without the profile screen (see `ProfileToLoad`). Replaces `ForceProfileLoad`, which is no longer read. |
| `AutoProfile` | _(empty)_ | profile name | Written for you: the profile you picked last. |
| `SongDatesNewDays` | `14` | `0`–`365` | Days a song shows as NEW. `0` dates every song instead. |
| `MetronomeAccentVolume` | `100` | `0`–`300` | Volume of the first click in each measure. |
| `MetronomeBeatVolume` | `100` | `0`–`300` | Volume of the other clicks. |
| `MetronomeAccentSound` | _(empty)_ | WAV path | Empty uses the built-in click. |
| `MetronomeBeatSound` | _(empty)_ | WAV path | Empty uses the built-in click. |
| `MetronomeOffsetMs` | `0` | `-500`–`500` | Moves every click later (positive) or earlier (negative). |
| `FixClampedInputGain` | `off` | on/off | Restore the default input gain at startup if calibration stored the maximum. |
| `CalibrationModEnabled` | `off` | on/off | Measured input calibration. |
| `CalibrationNoiseFloorOffsetDb` | `0` | `-12`–`12` | Moves the saved noise floor, in dB. |
| `CalibrationNoiseFloorOffsetDbP2` | `0` | `-12`–`12` | Player 2's noise floor offset, in dB. |
| `CalibrationShowResults` | `on` | on/off | Show the results summary after calibration. |
| `FixBrokenTones` | `on` | on/off | Try to recover dead tone system. |
| `PreventMidSongPause` | `on` | on/off | Prevent accidental mid-song pause. |

### `[Platform]`
| Key | Default | Values | Info |
| --- | ------- | ------ | ---- |
| `DetectedHost` | _(empty)_ | | Written by RSMods at startup; for support only. |
| `HostOverride` | `auto` | `auto` / `windows` / `wine` | Leave on `auto`. Set to `wine` if RSMods misdetects Wine, Proton or CrossOver. |

### `[Guitar Speak]`
MIDI note numbers `0`–`96` (C-1 … C7). Example: low E 12th fret (E3) ≈ `52`.

| Key | Default | Info |
| --- | ------- | ---- |
| `GuitarSpeakDeleteWhen` | `0` (off) | Delete |
| `GuitarSpeakSpaceWhen` | `0` | Space |
| `GuitarSpeakEnterWhen` | `0` | Enter |
| `GuitarSpeakTabWhen` | `0` | Tab |
| `GuitarSpeakPGUPWhen` | `0` | Page Up |
| `GuitarSpeakPGDNWhen` | `0` | Page Down |
| `GuitarSpeakUPWhen` | `0` | Up arrow |
| `GuitarSpeakDNWhen` | `0` | Down arrow |
| `GuitarSpeakESCWhen` | `0` | Escape |
| `GuitarSpeakCloseWhen` | `0` | Stop GuitarSpeak |
| `GuitarSpeakOBracketWhen` | `0` | `[` |
| `GuitarSpeakCBracketWhen` | `0` | `]` |
| `GuitarSpeakTildeaWhen` | `0` | `~` |
| `GuitarSpeakForSlashWhen` | `0` | `/` |
| `GuitarSpeakAltWhen` | `0` | Alt |
| `GuitarSpeakWhileTuning` | `off` | on/off - **advanced only**; wrong notes can block tuning |

### `[Highway Colors]`
| Key | Default | Values | Info |
| --- | ------- | ------ | ---- |
| `CustomHighwayColors` | `off` | on/off | Enable custom noteway colors. |
| `CustomHighwayNumbered` | _(empty)_ | hex | Numbered frets. |
| `CustomHighwayUnNumbered` | _(empty)_ | hex | Unnumbered frets. |
| `CustomHighwayGutter` | _(empty)_ | hex | Highway sides. |
| `CustomFretNubmers` | _(empty)_ | hex | Fret number text (**spelling is intentional** - matches DLL key). |

### `[GUI Settings]`
Mostly GUI-only; the game DLL reads only `BackupProfile`.

| Key | Default | Values | Info |
| --- | ------- | ------ | ---- |
| `AppThemeVariant` | `System` | `System` / `Light` / `Dark` | GUI theme. |
| `AppAccentColor` | _(empty)_ | hex | GUI accent color; empty uses the theme's default. |
| `ReduceMotion` | `off` | on/off | Turn off the configurator's animations. |
| `ShowIcons` | `on` | on/off | Icons in the sidebar and on settings. |
| `AnimatedBackground` | `on` | on/off | The animated background behind the pages. |
| `UprightBackgroundGlyphs` | `off` | on/off | Draw the background's glyphs upright instead of mirrored. |
| `BackupProfile` | `on` | on/off | Profile backups: the configurator's when it opens, the DLL's every 10 minutes in game. |
| `NumberOfBackups` | `50` | int | How many of the configurator's backups (`Profile_AutoBackups\<account>\Before GUI`) to keep. |

### Notes
* Prefer saving from the GUI so key names and defaults stay consistent with the DLL.

## FAQ

* Q: How do I setup my stream so it is transparent / black / etc?
* A: 

  0. Download RSMods from the releases page, run the installer, and click the button to install the mods.
  1. Open RSMods and go to the Mods page (or just search for "Toggle Loft").
  2. Under Highway & Scenery, switch "Toggle Loft" on.
  3. Set its "When" to "At startup". This will make your game have a black background ALWAYS (after you get into the game, not counting the profile screen / login screens / etc).
  4. In your OBS / SLOBS you need to setup a key. In OBS it is a Luma Key and in SLOBS it's a Color key. You can close RSMods if you don't want to mess with any other mods.

  OBS:
  1. Right click on your capture, and click "Filters".
  2. Click the "+" button and pick "Luma Key" and hit "Okay".
  3. Leave everything at 0.00, except for "Luma Max" which should be at 1.00
  4. Hit close to save your changes.
  5. Add a background so it's not just black by default. For me, I just drew a quick image and put it under the game.
  * Result: https://i.imgur.com/MX5GQNU.png

  SLOBS:
  1. Right click on your capture, and click "Filters".
  2. Click the "+" button and pick "Color Key", name it whatever you want, and click "Done".
  3. In "Key Color Type" pick "Custom Color", click the new "Key Color" box and drag it to the bottom-left hand corner. It should say "#00000000" if done correctly.
  4. Set "Similarity" to 1.
  5. Set "Smoothness" to 150, leave everything else default, and click "Done".
  6. Add a background so it's not just black by default. For me, I just drew a quick image and put it under the game.
  * Result: https://cdn.discordapp.com/attachments/758715497352396860/822917699088154664/unknown.png

* Q: What pedals can be automatically tuned with MIDI?
* A: The current pedals that support drop tuning automatically are the Digitech Whammy DT, Digitech Whammy 5, Digitech Whammy 4 and the Digitech Bass Whammy. Thank PoizenJam for the work they did getting the Whammy 5 and Bass Whammy to work as intended. Anything else that takes MIDI program or control changes can be set up as a Software Pedal.

* Q: I want something added to the mod, like I want to remove XYZ from the game!!!
* A: Post a request in the [Issues tab of this Github repo](https://github.com/Lovrom8/RSMods/issues) with the name "DLL - FR - XYZ". Please follow this format so we know what we are doing, either fixing something or adding a new feature. Note: Just because you post a request for us to do something doesn't mean we can do it and/ or we will do it. Please don't keep begging us to do your request, we will get to it if we think it's worth our time spent.


* Q: I found a bug / somethings not working as it should! How do I get this fixed?
* A: The easiest way is the Report an issue button at the top of the configurator: it opens a GitHub issue already filled in with your setup. Otherwise post an issue in the [Issues tab of this Github repo](https://github.com/Lovrom8/RSMods/issues) with the name "DLL - Bug - XYZ" if the bug is in Rocksmith or "GUI - Bug - XYZ" if the bug is in the tool to mod your game. Either way, attach the ZIP from Collect logs in the configurator, which hides your personal details (check it before you share it). If the configurator won't open, attach `RSMods_debug.txt` from your game folder instead (RSMods writes a fresh one every time the game starts). Please try to be descriptive in this, as posting "It don't work" doesn't help us. Screenshots and/ or videos can help, but steps on what you did to get it to break would be greatly appreciated. Sometimes bugs are where we get our best features :)


* Q: Who made these mods, and how can I thank you guys?
* A: Thank you for showing interest in the project. We've been working on this project since May 2020, trying to flesh it out so people would enjoy using it. (This line used to say "over ten months", and stayed that way for almost six years.) The developers are mainly: LovroM8 (Lovro), Ffio1 (Ffio) and L0fka, with a lot of help from ZagatoZee (ZZ) and Kokolihapihvi (Koko). 2.0 also got help from outside the team: AlanElPlatano (the Metronome), craftycorvid (ultrawide support and Wine / Proton), jolaquai (no more audio exclusivity warnings), ctrlinsert (Missed Note Dots), Cheesewizard, whose RSModsPlus showed us a few tricks, and iminashi, whose DLC Builder libraries the configurator now uses for the game's files. All we ask for is a quick thank you, and those can either be sent by starring this project on Github, telling your Rocksmith friends, or just coming into the Discord and saying "Thank You". I know it sounds like it's not much, but it really makes our day(s). 

* If you have any questions, feel free to reach us in the [r/Rocksmith Discord](https://rocksmith.rocks/discord) in the #rsmods channel.
