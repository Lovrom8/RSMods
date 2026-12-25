# Audio Normalization Mod for RSMods (Rocksmith 2014)

Automatically evens out volume across official songs, CDLCs, and song previews so quiet and loud tracks play at a consistent level—without touching your in-game guitar or bass volume.

---

## Features

- **Post-mixer loudness accuracy:** Measures each song's real playback loudness (including per-song Wwise `.bnk` volume differences) while applying gain directly at Wwise's Vorbis decoder so guitar/bass tones remain unaffected.
- **Whole-song 0-100% learning:** Tracks 100 unique timeline slices per song so Riff Repeater loops or restarted intros never inflate confidence. Saves partial progress on early exits and locks at 100% once a song is played through.
- **Climax-safe anchoring:** Uses BS.1770-4 gated loudness anchored against the song's loudest sustained sections (92nd percentile) so songs with quiet intros and loud endings stay balanced without blowing out your ears.
- **Song preview normalization & caching:** Levels song previews post-mixer (avoiding distortion on quiet previews), remembers each preview's loudness across hovers using high-water mark tracking, and applies cached levels before beat 1.
- **Manual per-song overrides:** Nudge any song louder (`K`) or quieter (`J`) in 1 dB steps to lock in a custom level, or press `H` to reset and re-measure just that song.
- **Live F9 status & volume graph:** Includes a standalone `Audio Normalization Status` window in `F9` with a real-time Original vs. Normalized loudness graph, Cut/Boost meter, soft-limiter indicator, and an optional always-on overlay.
- **Audio-thread safe:** Zero allocations in audio callbacks, lock-free atomics, SEH bypass fallback on faults, and background-thread disk saving.

---

## Developer Integration Notes

This mod is built as a self-contained `Framework::IMod` using `Framework::ModRegistrar<AudioNormalizationMod>`.

### Included Files
- `DLL\ExternalMods\AudioNormalization\AudioNormalizationMod.hpp`
- `DLL\ExternalMods\AudioNormalization\AudioNormalizationMod.cpp`
- `DLL\ExternalMods\AudioNormalization\AudioNormalizationHook.hpp`
- `DLL\ExternalMods\AudioNormalization\AudioNormalizationHook.cpp`
- `DLL\ExternalMods\AudioNormalization\LoudnessMeter.hpp`

### How to Add to RSMods
1. Copy `DLL\ExternalMods\AudioNormalization\` into the repository at `DLL\ExternalMods\AudioNormalization\`.
2. Add the five `.hpp` / `.cpp` files above to `DLL\DLL.vcxproj` and `DLL\DLL.vcxproj.filters` (if not auto-included).
3. Build `DLL` (`Release | Win32`).
4. Regenerate `mods.manifest.json` using the manifest dump script so the new settings and keybinds appear in `RSMods.exe` and `F9`.

### Hooks & Engine Touchpoints Used
- `Wwise::Exports::func_Wwise_Sound_RegisterCodec` — hooks the Vorbis file-source decoder output (full-song metering & gain, preview duration detection).
- `Offsets::func_wwiseOutputCallback` — read-only post-mixer loudness comparison during songs; post-mixer metering & gain during song-list previews.
- `Wwise::Exports::func_Wwise_Sound_PostEvent_Char` — detects `Play_<songKey>_Preview` events for zero-delay cached preview lookup.
- `GameState::GetSongKey()`, `GameState::currentMenu`, `SongTimer::SetGreyNoteTimer(0.0f)` — song identification, menu detection, and `H` recalibration restart.

### Maintainer Note on Default Target Volume
- `AudioNormalizationTargetLufs` currently defaults to `-16` (matches YouTube / external DAW setups).
- For players using Rocksmith's built-in guitar tones, official songs sit around `-20` LUFS—feel free to change the default in `AudioNormalizationMod.cpp` to `-20` if you prefer matching official Rocksmith levels out of the box.

---

## Player Guide

### Default Hotkeys (Rebindable in `RSMods.exe` -> Audio Keybindings)
| Key | Action |
| :--- | :--- |
| `K` | Make current song **+1 dB louder** (locks your manual setting) / **Confirm** reset popup |
| `J` | Make current song **-1 dB quieter** (locks your manual setting) / **Cancel** reset popup |
| `H` | Open confirmation popup to **reset & re-measure** the current song from the start |
| `F9` | Open in-game settings and the **Audio Normalization Status** live graph window |

### Settings Overview
| Setting | Default | Description |
| :--- | :--- | :--- |
| **Audio Normalization** | On | Master toggle for automatic volume leveling. |
| **Target Volume** | `-16` (range `-30` to `-8`) | Overall loudness target. `-20` matches official Rocksmith songs; `-16` matches typical YouTube / DAW levels. |
| **Max Boost (dB)** | `12` (range `0` to `18`) | Maximum upward boost for quiet songs (built-in soft limiter prevents clipping). |
| **Max Cut (dB)** | `18` (range `0` to `24`) | Maximum downward reduction for overly loud songs. |
| **Normalize Song Previews** | On | Levels and caches song previews while browsing song lists. |
| **Preview Volume Offset (dB)** | `-12` (range `-24` to `0`) | Sets preview loudness relative to full songs. `0` matches full songs; `-12` matches default Rocksmith previews. |
| **Show Status On Screen** | On | Briefly displays volume adjustments in the bottom-right corner. |
| **Always Show Live Volume Graph** | Off | Keeps a compact Original vs. Normalized graph in the bottom-right corner even when `F9` is closed. |

### Saved Cache File
Learned song and preview measurements are stored in `AudioNormalization_Cache.txt` inside your `Rocksmith2014` folder. You can back up this file to keep your learned library, or delete a single song's line to re-measure it.
