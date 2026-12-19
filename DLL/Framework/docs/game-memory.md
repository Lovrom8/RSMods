# Testing game reads (`GameMemory`)

Code that follows the game's pointers reads through `Framework::GameMemory`, so the unit tests can run it
against a fake game (`FakeGameMemory`). How to write such a read and its test is in
`Tests/UnitTests/CONVERTING.md`, "Code that reads the game". This note covers what those tests can and can't
show, and when converting code is worth doing.

## What the tests show

They show how our code reacts to each state of the game we can describe: a chart with six strings, a vector
of the wrong size, a null or freed pointer, a chain that breaks halfway, a tuner whose vtable doesn't match,
a pitch outside the audible range. Most of the value is in these rejection paths. In the game they come up
only on a crash or an odd menu state, and they're almost impossible to reproduce on purpose.

They also protect a refactor. As long as the read is unchanged, its tests keep passing.

## What they can't show

- **Whether an offset is right.** The fake is laid out from the same constants the code reads, so a wrong
  offset passes. Only a game boot and `RSMods_debug.txt` show that the reads find real objects. The same
  applies to vtables, chain bases and the Learn and Play RVAs. Recorded dumps (below) narrow this for the
  layout constants in `GameReads/`, not for `Offsets`.
- **Whether our picture of the game is right.** A fake object is what we believe the game's object looks
  like. If that belief is wrong (a field moves on another code path, a vector is sometimes empty, two players
  share a component), the tests encode the mistake. A test that only lays out what the code expects and
  checks that the code finds it adds little.
- **Timing and concurrency.** The fake is still while the game isn't. The game thread can free or reuse an
  object between two steps of a chain. `LiveMemory()` turns a read of an unmapped page into a failed read,
  but memory that was freed and reused stays mapped and reads as plausible values. The checks in the reads
  (vtables, ranges, owner pointers) are what limit that, and the fake can test those checks, not the race:
  `FakeGameMemory::ChangeAfterReading` frees or rewrites an object right after a chosen read, and the last
  cases in `SongTuningReadsTests.cpp` and `SongSessionReadsTests.cpp` use it.
- **The live reader, off Windows.** `LiveMemory()` is a thin wrapper over `MemUtil::TryReadBytes`, whose SEH
  guard only exists on Windows. The `LiveMemory` cases in `MemoryProtectionTests.cpp` check it against real
  pages (committed, released, inaccessible, and a read that runs into an unmapped page), so they run in the
  MSVC build only.
- **Writes, hooks and patches.** The seam is read-only. `SongSession::ResetNoteStreak`, every patch and every
  hook still go through `MemUtil` and `PreparedPatchSet`, with their own tests
  (`BuildMemoryProtectionTests.ps1`) and the game boot.
- **Cost.** Each read is now a virtual call. Per frame that should be small next to the reads themselves,
  but it hasn't been measured, so it isn't a claim.

## Recorded dumps

A Debug build of the DLL saves the memory behind the first successful chart, tuner and true tuning read of a
run (`GameReads/RecordedReads.hpp`, saved by `SongTuning.cpp`). Committed to
`Tests/UnitTests/GameDumps/`, each one is replayed by `GameDumpReplay.CommittedDumpsReplay`, which expects
the recorded result again. A dump holds only the bytes the read touched, so a layout constant changed since
the recording sends the read off the recording and the replay fails. That is a check against the real game
without booting it, with limits:

- The parameters that come from `Offsets` (the session root, vtables, the true tuning chain) are saved in
  the dump and used as they are, so a wrong `Offsets` value still needs a game boot.
- A dump is one moment in one game version. It shows the read works there, not in every state.
- The recorded result is what the read gave, so check it against the game when committing a dump.
- Until a dump is committed, the replay test is skipped.

`GameDumps/README.md` is the recording procedure.

## Keeping the reads honest

- A header in `GameReads/` includes nothing from Windows, `MemUtil.hpp` or `Offsets.hpp`. `BuildAndRun.sh`
  builds it on macOS, which is what keeps it portable. Addresses from `Offsets` are passed in.
- Game pointers are `GameAddress` (four bytes) on every host, so a 64-bit test build reads the same layout
  as the 32-bit DLL.
- Prefer a test that states a fact about the game ("a split-screen session has two players at 0x30 and
  0x34") or a failure we've seen, over one that restates the code line by line.

## When to convert

Converting moves the read into `GameReads/` and leaves a thin wrapper in the mod. It's worth doing when:

- you're already changing the read,
- the read has a bug that's hard to reproduce in the game, or
- it has several rejection paths that are hard to reach in the game.

Code that reads one value at a fixed chain and uses it once gains little. A whole-tree conversion would
change many working reads at once with only a game boot to check them, so the tree converts one file at a
time. SongTuning and SongSession are converted; the rest of the DLL still reads through `MemUtil` directly,
and both styles are expected for a while.
