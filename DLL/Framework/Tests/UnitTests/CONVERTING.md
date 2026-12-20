# Adding a framework test

The framework tests are one Google Test executable, `UnitTests.exe`, with one file per area in `Cases/`.

## Layout

| Path | What |
| --- | --- |
| `Deps/googletest` | Google Test v1.18.0, unchanged (`googletest/include`, `googletest/src`, `LICENSE`) |
| `GTest.vcxproj` | static lib from `gtest-all.cc` |
| `FrameworkLib.vcxproj` | static lib of every `DLL/Framework/*.cpp` plus the four host-agnostic `Mods/Metronome*.cpp`, by path |
| `UnitTests.vcxproj` | the test exe; `Main.cpp`, the precompiled `Pch.h`, and every `Cases\*.cpp`, each listed |
| `UnitTests.Common.props` | Win32, v143, C++20, `/W4 /WX`, `/MP`, `/MT(d)`; output only under `bin\` and `obj\` here |

Build and run:

```sh
pwsh DLL/Framework/Tests/BuildAndRun.ps1        # MSVC, Release|Win32, then runs everything
sh DLL/Framework/Tests/BuildAndRun.sh           # g++ or clang++; the Windows-only cases compile out
DLL/Framework/Tests/UnitTests/bin/Win32/Release/UnitTests.exe --gtest_filter=SettingsSchema.*
```

## Writing a case

1. Create `Cases/XxxTests.cpp` with Visual Studio's Add > New Item on the `UnitTests` project, which lists it in
   `UnitTests.vcxproj`. A `.cpp` in `Cases/` that the project doesn't list fails the build. `BuildAndRun.sh`
   compiles every `Cases/*.cpp` on its own.
2. Includes are relative to `DLL/`: `"Framework/SettingsSchema.hpp"`, `"TuningLabelPolicy.hpp"`,
   `"Mods/CacheStore.hpp"`. `Pch.h` (gtest, `json.hpp`, the common STL headers) is forced in; don't include it.
3. The suite is the file's name without `Tests` (`SettingsSchema`), each case a CamelCase name for what it
   checks (`DuplicateKeyRejection`). One `TEST` per logical case, not one per check.
4. Give an assertion a message that says what it checks: `EXPECT_TRUE(cond) << "duplicate key is rejected";`.
   A check with an expected value can be a helper returning `testing::AssertionResult` (see
   `Cases/TuningLabelPolicyTests.cpp`). Don't use `assert`: the Release build defines `NDEBUG`. Wrap a condition
   holding a braced list in parentheses, `EXPECT_TRUE((v == Keys{ "a", "b" }))`, or the macro splits it at the comma.

## Sources, linkage and paths

- Framework sources come from `FrameworkLib`; nothing to add. A test that needs another production `.cpp`
  that is host-agnostic: add it to `FrameworkLib.vcxproj` and to the source list in `BuildAndRun.sh`.
- Every case shares one link. Types and functions at namespace scope must be in an anonymous namespace, or two
  cases defining `struct Mesh` differently break the ODR silently. A shared test type goes in a header next to
  the cases (`TestDrawTypes.h`).
- A case that `#include`s a production `.cpp` textually owns those symbols: no other case or `FrameworkLib`
  may define them too. Say so in a comment at the include.
- Find checkout folders with `TestPaths.h`: `TestPaths::DllDir()`, `TestPaths::RepoRoot()` (holds
  `mods.manifest.json`), never relative to the current directory.
- Temp files and folders get the process id in their name, as `CacheStoreTests` does.
- The MSVC build is x86. Watch for pointer-size assumptions.

## Process-wide state

One process runs every case, in file and definition order. The framework's singletons (`Registry()`,
`SettingsSchema()`, `SettingValues()`, `Commands()`, `Inbox()`, `Hud()`, `Menus()`, `Ledger()`) live for the
whole run.

- **Reset in a fixture** when the singleton has an API for it: `SettingsSchema().Clear()`,
  `SettingValues().LoadDefaults()`, `Registry().Shutdown()`, `RemoveMod(owner)` on Commands, Hud, Menus,
  Draw and AudioInput, `Commands().SetKeyResolver(...)`. Put it in `SetUp`/`TearDown` (or
  `SetUpTestSuite`/`TearDownTestSuite`).
- **Isolate** what can't be reset: name the suite with the suffix `Isolated` (`HeadlessHostIsolated`). A plain
  run of `UnitTests.exe` runs every other suite in-process and starts itself once per isolated suite, side by
  side, with `--gtest_filter=<Suite>.*`, and fails if any child fails. An explicit filter runs what it names in
  one process, so filter on one isolated suite at a time.
- **`ModRegistrar`** must not be a file-scope static: it registers at start-up in every process and joins
  every other suite's `InstantiatePending()`. Make it a function-local static in a function the isolated
  suite calls first (`RegisterHostedMods()` in `Cases/HeadlessHostTests.cpp`).
- Steps that build on each other may be separate `TEST_F`s of one suite: gtest runs a suite's tests in the
  order they are written. Say so in the fixture's comment; such a suite can't run one step on its own.

## Code that reads the game

Code that follows the game's pointers and checks what it finds can run here against a fake game. Write it as
a header in `DLL/GameReads/` whose functions take a `const Framework::GameMemory&`
(`Framework/GameMemory.hpp`): `Read<T>` for a value, `ReadPointer` for a pointer (anything below 64 KB counts
as null), `FollowChain` for a Cheat Engine chain. The DLL passes `MemUtil::LiveMemory()`.

- A header in `GameReads/` includes nothing from Windows, `MemUtil.hpp` or `Offsets.hpp`, so it builds with
  `BuildAndRun.sh`. Addresses that come from `Offsets` are parameters, as `SongSessionReads::SessionLayout` is.
- A case lays out the objects in a `FakeGameMemory` (`FakeGameMemory.h`): `Put`, `PutPointer`, `PutChain`,
  and `Erase` for a freed object. Only placed bytes can be read, so anything else fails as an unmapped page
  does.
- Game pointers are four bytes on every host: read them as `Framework::GameAddress`, never `uintptr_t`.
- The fake is laid out from the same offsets the code uses, so these cases show how the code reacts to each
  state of the game, not that an offset is right. Only a game boot shows that.

`Cases/SongTuningReadsTests.cpp` and `Cases/SongSessionReadsTests.cpp` are the examples. What these tests
can't show, and when converting a read is worth it, is in `DLL/Framework/docs/game-memory.md`.

## Windows-only cases

They go in the same executable, and `BuildAndRun.sh` compiles every case with g++ or clang++. Guard the whole
file so it compiles out on other hosts, and x86 inline assembly separately:

```cpp
#if defined(_WIN32)
#define NOMINMAX
#include <Windows.h>
...
#if defined(_M_IX86)
static __declspec(naked) void Thunk() { __asm { ret } }
TEST(MemoryProtection, ProductionStubKeepsRegisters) { ... }
#endif
...
#endif
```

`<Windows.h>` is not in `Pch.h`; include it in the case. The project's `/W4 /WX` and `CharacterSet=Unicode`
apply. `detours.lib` and `advapi32.lib` are already linked.

These suites patch the test process's own code and suspend threads:

- A check that needs a fresh process (a detection cached in a function-local static, a once-only resolution,
  a mode chosen at start-up) goes in a suite of its own with the `Isolated` suffix, one suite per mode, as the
  `MemoryProtection<Mode>Isolated` suites do.
- Cases that count or suspend threads must run while no other case has a thread alive: join every thread
  a case starts before it returns.
- Restore every page protection and patched byte in `TearDown`, so the next case starts from clean code.
