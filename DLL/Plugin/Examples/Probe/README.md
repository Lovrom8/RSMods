# The probe

A plugin that uses every interface of the plugin ABI once and says what worked. Run it before a release that touches
the plugin host, and on both editions of the game. It is also an example of a plugin that uses the whole SDK.

## Build it

```
msbuild RSModsProbe.vcxproj /p:Configuration=Release /p:Platform=Win32
powershell ..\..\..\..\Build\Pack-Plugin.ps1 -Dll bin\Release\RSModsProbe\RSModsProbe.dll -RSMods <RSMods>\xinput1_3.dll
```

This writes `bin\Release\RSModsProbe.rsmod`. Install it with "Install from file" on the configurator's Plugins page and
switch it on there.

## Run it

1. Connect a guitar; in Disconnected mode the guitar input, the heard notes and chords, the judged and shown notes and the detection shift stay open. Then start the game. The probe's window shows each check and what it still waits for; F8 hides and shows it.
2. Click the text field and type `probe`. The game shouldn't react to the keys.
3. Open a menu or two.
4. Play a song in Learn a Song that has chords, best one you haven't mastered, until you have hit ten of them. The window
   closes by itself. The fret numbers double in
   size for three seconds, the picture fades to grey and back, the song stops for a second, then it jumps back five seconds.
   At the end your guitar goes quiet for three seconds.
5. Leave the song and answer the four questions in the window.

The probe crashes a mod of its own, `RSModsProbeCrash`, on the audio thread to see that only that one is switched off. The log
shows errors about it, and one about a call from the wrong thread; both are part of the test.

Every result goes to `RSMods_debug.txt` as it comes in, and all of them to `report.txt` in the probe's folder.

The patch check is skipped while "Bypass Two Real Tone Cables Warning" is on, since that mod changes the same bytes. Switch
the probe off afterwards, or it does all this again in the next session.
