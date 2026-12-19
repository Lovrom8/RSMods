# Converting a test to Google Test

The framework tests are moving from one console program per `XxxTests.cpp` into one Google Test executable,
`UnitTests.exe`. Converted so far: `TuningLabelPolicyTests`, `SettingsSchemaTests`, `HeadlessHostTests` and
`Win32/CacheStoreTests`. Leave the old file and its `BuildAndRun.ps1` entry in place; the old runner keeps
working until every test is converted and parity has been checked.

## Layout

| Path | What |
| --- | --- |
| `Deps/googletest` | Google Test v1.18.0, unchanged (`googletest/include`, `googletest/src`, `LICENSE`) |
| `GTest.vcxproj` | static lib from `gtest-all.cc` |
| `FrameworkLib.vcxproj` | static lib of every `DLL/Framework/*.cpp` plus the four host-agnostic `Mods/Metronome*.cpp`, by path |
| `UnitTests.vcxproj` | the test exe; `Main.cpp`, the precompiled `Pch.h`, and every `Cases\*.cpp` by wildcard |
| `UnitTests.Common.props` | Win32, v143, C++20, `/W4 /WX`, `/MP`, `/MT(d)`; output only under `bin\` and `obj\` here |

Build and run:

```sh
msbuild DLL/Framework/Tests/UnitTests/UnitTests.vcxproj /m /p:Configuration=Debug /p:Platform=Win32
DLL/Framework/Tests/UnitTests/bin/Win32/Debug/UnitTests.exe            # everything
DLL/Framework/Tests/UnitTests/bin/Win32/Debug/UnitTests.exe --gtest_filter=SettingsSchema.*
```

## The recipe

1. Create `Cases/XxxTests.cpp` (same file name). Don't edit any `.vcxproj`: the wildcard picks it up. Don't
   add it through Visual Studio's "Add" dialog either, which rewrites the wildcard into a list.
2. Includes are relative to `DLL/`: `"Framework/SettingsSchema.hpp"`, `"TuningLabelPolicy.hpp"`,
   `"Mods/CacheStore.hpp"`. `Pch.h` (gtest, `json.hpp`, the common STL headers) is forced in; don't include it.
3. Delete `main()`, the `g_failures` counter and the `Check()` printers. Keep every other helper, in an
   anonymous namespace.
4. Each block of `main()` becomes one `TEST(Suite, Case)`, one per logical case. The suite is the old
   file's name without `Tests` (`SettingsSchema`), the case a CamelCase name for the block
   (`DuplicateKeyRejection`). A test that is one long list of unrelated checks may be split into a few
   logical groups; don't make one `TEST` per check.
5. Every check stays, with the same inputs and the same expectation, and its old printed name becomes the
   assertion's message, verbatim:
   - `Check("name", cond);` becomes `EXPECT_TRUE(cond) << "name";`
   - a `Check(name, actual, expected)` helper becomes a helper returning `testing::AssertionResult`
     (see `Cases/TuningLabelPolicyTests.cpp`), used as `EXPECT_TRUE(Is(actual, expected)) << "name";`
   - `assert(x)` becomes `EXPECT_TRUE(x)` (or `ASSERT_TRUE` where the next line would crash). The Release
     build defines `NDEBUG`, so a leftover `assert` tests nothing.
   - keep `if (ptr) { ... }` guards as they are; switching to `ASSERT_*` would skip later checks the old
     test still ran.
   - wrap a condition holding a braced list in parentheses: `EXPECT_TRUE((v == Keys{ "a", "b" }))`, or the
     macro splits it at the comma.
6. Check parity, then build at `/W4 /WX` and run:

   ```sh
   python.exe DLL/Framework/Tests/UnitTests/CheckParity.py DLL/Framework/Tests/XxxTests.cpp DLL/Framework/Tests/UnitTests/Cases/XxxTests.cpp
   ```

   It fails if any string literal from the old `Check...()` calls is missing from the new file, and prints
   the old check count next to the new assertion count, which should match.

## Sources, linkage and paths

- Framework sources come from `FrameworkLib`; nothing to add. A test that needs another production `.cpp`
  that is host-agnostic: add it to `FrameworkLib.vcxproj` (the one project edit allowed, one line).
- Every converted file shares one link. Types and functions at namespace scope must be in an anonymous
  namespace, or two cases defining `struct Mesh` differently break the ODR silently. A shared test type
  goes in a header next to the cases.
- A case that `#include`s a production `.cpp` textually owns those symbols: no other case or `FrameworkLib`
  may define them too. Say so in a comment at the include.
- `__FILE__`-relative paths change depth. Use `TestPaths.h`: `TestPaths::DllDir()`,
  `TestPaths::RepoRoot()` (holds `mods.manifest.json`).
- Temp files and folders get the process id in their name, as `CacheStoreTests` does.
- The old runner built x64; this one is x86. Watch for pointer-size assumptions.

## Process-wide state

One process runs every case, in file and definition order. The framework's singletons (`Registry()`,
`SettingsSchema()`, `SettingValues()`, `Commands()`, `Inbox()`, `Hud()`, `Menus()`, `Ledger()`) live for the
whole run.

- **Reset in a fixture** when the singleton has an API for it: `SettingsSchema().Clear()`,
  `SettingValues().LoadDefaults()`, `Registry().Shutdown()`, `RemoveMod(owner)` on Commands, Hud, Menus,
  Draw and AudioInput, `Commands().SetKeyResolver(...)`. Put it in `SetUp`/`TearDown` (or
  `SetUpTestSuite`/`TearDownTestSuite`).
- **Isolate** what can't be reset: name the suite with the suffix `Isolated` (`HeadlessHostIsolated`). A plain
  run of `UnitTests.exe` runs every other suite in-process, then starts itself once per isolated suite with
  `--gtest_filter=<Suite>.*`, and fails if any child fails.
- **`ModRegistrar`** must not be a file-scope static: it registers at start-up in every process and joins
  every other suite's `InstantiatePending()`. Make it a function-local static in a function the isolated
  suite calls first (`RegisterHostedMods()` in `Cases/HeadlessHostTests.cpp`).
- Steps that build on each other may be separate `TEST_F`s of one suite: gtest runs a suite's tests in the
  order they are written. Say so in the fixture's comment; such a suite can't run one step on its own.

## Windows-only cases (`Win32/` suites)

They go in the same executable. Guard the whole file so it compiles out on other hosts, and the x86 inline
assembly separately:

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
apply (the old scripts used `/std:c++latest` and no `UNICODE`). `detours.lib` and `advapi32.lib` are
already linked.

These suites patch the test process's own code and suspend threads:

- If a check needs a fresh process (a detection cached in a function-local static, a once-only
  resolution, or a mode the old exe took from `argv`), give each mode a death test, which gtest runs in a
  child process (a sketch; `RunMode` stands for the old `main(argc, argv)` body):

  ```cpp
  TEST(MemoryProtectionDeathTest, WineExportMode) {
      EXPECT_EXIT({ RunMode("--wine-export"); std::exit(Failures() == 0 ? 0 : 1); },
                  testing::ExitedWithCode(0), "");
  }
  ```

  Or put that mode's suite under the `Isolated` suffix.
- Cases that count or suspend threads must run while no other case has a thread alive: join every thread
  a case starts before it returns.
- Restore every page protection and patched byte in `TearDown`, so the next case starts from clean code.
