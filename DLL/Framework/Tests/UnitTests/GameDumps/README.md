# Game memory dumps

Each `.txt` file here is the game memory one read saw in the running game, plus the facts it was called with
and the result it gave. `GameDumpReplay.CommittedDumpsReplay` runs the same read against every file and
expects the same result, so a change to a layout constant in `DLL/GameReads/` that no longer matches the real
game fails without a game boot. Values that come from `Offsets` are stored in the dump, so a wrong `Offsets`
value is not caught here. `DLL/Framework/docs/game-memory.md` has the rest of the limits.

## Recording

1. Build the DLL in Debug and start the game with it.
2. Play into the state you want: a song (`chart-tuning`, `true-tuning`), or the single-player tuner
   (`tuner-tuning`).
3. The first successful read of each kind in a run saves `<state>.txt` in `RSMods_GameDumps` next to
   `Rocksmith2014.exe`, and logs the path in `RSMods_debug.txt`.
4. Check that the dump's `result` is what the game showed, for example the tuning on screen.
5. Copy the file here under a name that says what it shows, such as `chart-tuning-drop-d.txt`.

These files are the one exception to keeping game files out of the repository: plain text, and only the few
hundred bytes the read touched, never an asset or a whole page.
