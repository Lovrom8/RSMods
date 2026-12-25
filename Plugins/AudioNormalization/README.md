# Audio Normalization

Plays quiet and loud songs at the same volume, song list previews included, without changing the guitar's.

The mod is SimpForShrimp's, proposed with its source in [issue 282](https://github.com/Lovrom8/RSMods/issues/282). This
is that mod rewritten as an RSMods plugin: the behaviour, the settings and the numbers behind them are theirs.

> Not yet run in the game. Everything below is tested against a simulated game only.

## Using it

Songs are measured while they play and start at the right level from the next time on. A song counts as measured once 90%
of it has been heard, over any number of visits.

| Key | In a song |
| --- | --- |
| `K` | 1 dB louder; also "yes" when asked about a reset |
| `J` | 1 dB quieter; also "no" |
| `H` | Forget this song's volume and measure it from the start, after asking |

A volume set with `K` or `J` stays for that song. The keys and the rest are in the configurator. The in-game menu has a
window with a graph of the original and the adjusted volume, which can also stay on screen.

The default target, -16 LUFS, is about as loud as a YouTube video. The game's own songs are nearer -20.

What it has learned is in `AudioNormalization_Cache.txt` in the plugin's folder, one line per song. The file of the
original mod works too: move it there from the Rocksmith folder. An update keeps the file, but removing the plugin deletes
it.

## How it works

- **A song** is measured before the game's mixer, where it is still apart from the guitar, and its gain is applied there
  as well (`PlaybackNormalizer`, `rsmods.playback`'s `music`). How much the mixer adds comes from comparing the last second
  there and in the final mix (`MixerGain`).
- **A preview** is measured and adjusted in the final mix (`mix`), since nothing else is playing. It is the stream that
  starts when the game names another song.
- **Loudness** follows ITU-R BS.1770-4 (`LoudnessMeter.hpp`). A song is averaged by hundredths of its timeline, so repeating
  a part in Riff Repeater doesn't count twice, and one with a loud finale goes by its loud parts.
- **A gain belongs to its stream.** It glides to every new value, stays while the game fades a song out into a menu, and
  carries over a jump in Riff Repeater. Only a stream's very beginning takes it without a glide.
- **Switching the mod off** fades the gain out: RSMods goes on calling the audio code for the 1.2 seconds it asks for in
  `FadeOutMs`.
- **Threads:** the two audio threads and the drawing thread get everything through `Latest`, which takes no locks.
  Everything else runs in the mod's hooks, except writing the file, which has a thread of its own.

## Changes from the original

- It hooks nothing itself. RSMods feeds it the music and the mix, and pauses and restarts the song for it.
- It knows a preview by its stream, not by a list of menu names, so menu music is left alone.
- In a song it adjusts only the longest stream; venue ambience through the same decoder keeps its volume.
- Switching it off or leaving a song no longer makes the volume jump, and a pause doesn't disturb the measurement.
- `Max Cut` below 4 dB limits an unmeasured preview too. The original's limits crossed over there.
- Files from before its cache v4 aren't converted. They are renamed to `.old`.

## Limits

- Ambience that lasts longer than the song would be taken for the song. `RSMods_debug.txt` has a line for each song with the
  stream it went by and the longest other one, and one with the length of the song's chart.
- A song that is paused while the mod is switched off goes on at its own volume without a fade.
- A boost rounds off peaks above -1 dBFS, as the original does. A song that is loud at its peaks and quiet otherwise can sound
  rough with a high `Max Boost`.
- A guitar louder than the song for most of its first 20 seconds makes the song seem louder, so it ends up too quiet. `H`
  measures it again.
- Without a key change there is no new preview: the song that was selected when the plugin is switched on is adjusted
  only once another has been selected.

## Building

```
msbuild AudioNormalization.vcxproj /p:Configuration=Release /p:Platform=Win32
powershell ..\..\Build\Pack-Plugin.ps1 -Dll bin\Release\AudioNormalization\AudioNormalization.dll -RSMods <RSMods>\xinput1_3.dll
```

This writes `bin\Release\AudioNormalization.rsmod`, the file players install on the configurator's Plugins page. The project
builds against this checkout; `/p:RSModsSdk=<folder>\` points it at an unpacked plugin SDK instead.

`sh Tests/BuildAndRun.sh` builds the plugin with RSMods' real plugin host and plays it songs and previews. It needs neither
Windows nor the game. The meter is checked against the test signals of EBU Tech 3341 and the filters printed in
ITU-R BS.1770-4.
