# Agent guidelines

## Project layout

- `DLL/` - the native mod DLL injected into Rocksmith 2014 (C++20, Win32). Mods live in `DLL/Mods/` and register
  through the framework in `DLL/Framework/`; read `DLL/Framework/README.md` before changing either.
- `GUI.Core/` + `GUI.Avalonia/` - the configurator (RSMods.exe), .NET 10, Avalonia UI. `GUI.Core` holds the logic
  and is tested by `GUI.Core.Tests/`.
- `Installer.Core/` + `Installer/` - the installer, tested by `Installer.Core.Tests/`.
- `mods.manifest.json` - the DLL's settings schema, which the GUI renders its settings and keybinding pages from.
- `Build/` - publish and scaffolding scripts; `.github/workflows/windows.yml` is the CI pipeline and the reference for the full build.
- `docs/` and `DLL/Framework/docs/` - design notes and migration plans.
- `docs/gui-performance.md` - performance rules every configurator change follows (15% CPU budget).

The product version is set once, in `Directory.Build.props`.

## Building and testing

```sh
dotnet test GUI.Core.Tests/GUI.Core.Tests.csproj
dotnet test Installer.Core.Tests/Installer.Core.Tests.csproj
sh DLL/Framework/Tests/BuildAndRun.sh            # framework unit tests with g++/clang++
pwsh DLL/Framework/Tests/BuildAndRun.ps1         # framework unit tests with MSVC, Windows only
```

The tests are part of the build, not a later step: CI runs every suite inside its build script, so a
build with a failing test is a failed build. The framework tests are one Google Test executable,
`DLL/Framework/Tests/UnitTests/UnitTests.vcxproj` (Win32); both scripts build and run all of it.
`DLL/Framework/Tests/UnitTests/CONVERTING.md` explains how to add a test. Code that follows the game's pointers
goes in `DLL/GameReads/` and reads through `Framework::GameMemory`, so a case can run it against a fake game;
see "Code that reads the game" there.

The memory protection suites execute the production stubs with stack canaries. Any change to
`MemUtil`, a patch site or a hook runs them before the change is considered done: run the whole
`UnitTests.exe`, or one mode at a time with
`UnitTests.exe --gtest_filter=MemoryProtection<Mode>Isolated.*`. Never filter on `MemoryProtection*`,
which runs every mode in one process.

The repo is developed on both Windows and macOS. On macOS the configurator builds for plain `net10.0` without the
Windows-only parts, and the native DLL itself cannot be built. The `DLL (Windows)` GitHub workflow builds it, runs
the unit tests and uploads the regenerated `mods.manifest.json` as an artifact to commit from macOS. Keep code that only works on Windows behind
`[WindowsFact]`/`[WindowsTheory]` in tests (not an early `return`, which reports a pass that never ran). In the
framework tests, `BuildAndRun.sh` builds every `UnitTests/Cases/*.cpp` with g++ or clang++, so a Windows-only case
wraps its whole file in `#if defined(_WIN32)`, and x86 inline assembly in `#if defined(_M_IX86)`.

The DLL builds at `/W4 /WX`; fix warnings instead of silencing them. In path literals write `\\`: `"\*"` compiles
to `"*"` with only warning C4129.

After a build, `DLL.vcxproj` copies the DLL into the default Steam game folder if it exists, replacing the
installed one. Add `/p:PostBuildEventUseInBuild=false` to build without installing.

When a build or test run fails, read `.claude/skills/cpp-build/SKILL.md` first. It is the procedure for fixing
one: MSBuild, MSVC and linker errors for the DLL, `dotnet` for the managed projects, and the manifest rebuild.

Every build command in a doc or a printed hint is the one that does not install, with build-and-install as a
separate, named choice.

### Tests and checks

- A check that cannot read or find its input fails and says so. It never skips it and passes.
- A test script clears inherited settings that can skip tests, such as `GTEST_FILTER`.
- A check that picks a file by itself prints which one it read and takes a path to choose another.
- A reviewed exception belongs to one exact item, so that a new item cannot inherit it.

## Mods and the manifest

- Scaffold a new mod with `Build/New-Mod.ps1 -Name <Name>`; it also lists the files in `DLL.vcxproj` and
  `.filters`, which use explicit entries, not wildcards.
- Declare a mod's settings and keybinds in its `Settings()`. Don't edit `ModManager`, `Settings.*`, `dllmain.cpp`
  or the GUI to add one.
- Mod hooks run on `MainThread` and must never block or sleep.
- Never edit `mods.manifest.json` by hand. Only the DLL writes it: regenerate it with
  `pwsh DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest` after changing any setting declaration. The pre-commit
  hook in `.githooks/` and CI both check it.
- Every key is a keybind declared in `Settings()` that the user can rebind; no fixed keys, and debug-only code is
  compiled out of Release. Don't default to keys Windows, Steam or the game already use: F11, F12, Enter, Escape,
  Space, Delete, PageUp, PageDown. The one fixed key is Alt+Enter, which forwards to the game's own F11 fullscreen
  toggle.

## Memory patching

- Look for a helper in `MemUtil` before doing anything with the game's memory by hand: reading, checking bytes, finding
  a pattern, patching, hooking or replacing a vtable slot. Write your own only when none fits, and add it there.
- Never use raw `VirtualProtect`. It does not work on the Learn & Play December 2024 build. Always use the helpers in
  `MemUtil::`; the DLL build fails on `VirtualProtect` or `WriteProcessMemory` anywhere else.
- All code writes go through `MemUtil::PreparedPatchSet`. No raw `memcpy` into game code.
- Every patch byte-checks its whole site and does nothing on a mismatch. An unknown game executable gets no patches.
- Learn & Play is relocated: its addresses are RVAs in `LnpSites`, expanded from the live module base, never a fixed
  image base.
- The game is already running when `DllMain` runs; keep loader-lock work out of it.
- Nothing allocates, logs, throws or takes a lock while other threads are suspended: prepare first, report after the
  resume. Pausing threads is opt-in (`RequireThreadExclusion()`), not the default.
- Never free a hook gateway the game can still call, even after the original bytes are restored.
- A green build and test run do not show that a patch works. Check a game boot's `RSMods_debug.txt` for the
  committed groups and for mismatch lines.

## Threads, settings and evidence

- State shared between a worker thread and `MainThread` needs synchronisation or a hand-off through
  `MainThreadInbox`; a flag plus a container read on both sides is a race.
- When a setting is renamed with `migratesFrom`, check that an old "off" cannot override the new default and
  silently disable a feature.
- Fixes are on by default. Add a toggle only when users really need the choice, never as a hotkey or environment
  variable gate.
- Resolve files relative to the game executable, not the current directory.
- A timing or race claim needs repeated alternating runs of the old and new build; one clean launch is not proof.
- Build the smallest design the current behaviour needs: no extra switches, caches or frameworks for a future use.
- Never commit binaries, logs, local profiles, game files or machine-specific paths. Keep each file's existing line
  endings. The one exception is the text memory dumps in `DLL/Framework/Tests/UnitTests/GameDumps/`, which hold only
  the bytes one read touched.

## Code style

Do not add addresses or disassembly notes to source code comments. When a comment is useful,
explain the behavior or why the code is needed.

Name things after what they do, in plain words a player or a new contributor understands: `kPauseFreezeFlagSetter`,
"tuning check before a song". This covers patch sites, hooks, offsets, fields, log and error text, tests, comments,
commit messages and pull requests. Don't use the internal class, function or field names of the game or its engine
anywhere in this repository; publicly documented names, such as Direct3D calls, are fine. When you touch code that
still has an internal one, rename it in its own commit that changes nothing else.

Write code for a human reader who follows it from top to bottom.

- Write a function as a few short paragraphs, one per step, with a blank line between them.
  If you can't say in a few words what a paragraph does, it is doing too much.
- Put a blank line after a loop, `if` or other block before the code that follows it, including a final
  `return`. Related short checks can stay together, and so can a `return` and the line that works out its value.
- Don't put several statements on one line, including inside a one-line `if`, loop or function body.
  A short guard such as `if (!device) return false;` is fine.
- When a condition combines several checks, name the parts with local `bool`s rather than writing
  one long `||` chain.
- Split a function when it does jobs you would name separately, such as finding something, reading
  it and deciding about it. Each helper should be a step you'd mention when explaining the function
  out loud.
- Don't split one idea into a chain of one-line helpers that the reader has to jump between.
- A mod's `.cpp` holds one job. When a change would add a second, such as drawing, game hooks or saved data, put it
  in its own file as part of that change. Group state that several functions share in a named struct, not loose
  globals. The metronome (`DLL/Mods/Metronome*`) is the example to copy.
- Match the surrounding code's naming and layout, but not its density. Some older code is written as
  solid blocks, and new code should not copy that.
- In C++, own memory with `std::unique_ptr` or a container, not raw `new`/`delete`. Pointers into the game's memory
  are not owned, so leave them raw. Use `std::shared_ptr` only when ownership is really shared, such as a snapshot
  another thread may still be reading, and never on the audio thread.
- Keep comments short and about the code: no investigation history, tester names or timings.
- Put a comment above the code it explains, on its own line, not trailing at the end of one.

A check that enumerates devices, reads each one and decides about it reads best as those steps,
each in its own function, rather than as one block with the buffer handling and usage comparison
inline:

```cpp
// A real device path is a few hundred bytes; anything far larger is a broken reply.
constexpr DWORD kMaxInterfaceDetailBytes = 64 * 1024;

std::optional<std::wstring> InterfacePath(HDEVINFO devices, SP_DEVICE_INTERFACE_DATA& entry) {
	DWORD required = 0;
	const bool sized = !SetupDiGetDeviceInterfaceDetailW(devices, &entry, nullptr, 0, &required, nullptr)
		&& GetLastError() == ERROR_INSUFFICIENT_BUFFER;
	const bool plausible = required >= sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)
		&& required <= kMaxInterfaceDetailBytes;
	if (!sized || !plausible)
		return std::nullopt;

	const auto buffer = std::make_unique<unsigned char[]>(required);
	auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.get());
	detail->cbSize = sizeof(*detail);
	if (!SetupDiGetDeviceInterfaceDetailW(devices, &entry, detail, required, nullptr, nullptr))
		return std::nullopt;

	const size_t capacity = (required - offsetof(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath)) / sizeof(wchar_t);
	const size_t length = wcsnlen_s(detail->DevicePath, capacity);
	if (length == capacity)
		return std::nullopt;

	return std::wstring(detail->DevicePath, length);
}

std::vector<std::wstring> PresentHidPaths() {
	GUID hidClass{};
	HidD_GetHidGuid(&hidClass);
	DeviceInfoSet devices;
	devices.value = SetupDiGetClassDevsW(&hidClass, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devices.value == INVALID_HANDLE_VALUE)
		return {};

	std::vector<std::wstring> paths;
	SP_DEVICE_INTERFACE_DATA entry{};
	entry.cbSize = sizeof(entry);
	for (DWORD index = 0; SetupDiEnumDeviceInterfaces(devices.value, nullptr, &hidClass, index, &entry); ++index) {
		if (auto path = InterfacePath(devices.value, entry))
			paths.push_back(std::move(*path));
	}

	return paths;
}

bool IsKeyboardOrMouse(const Collection& device) {
	return device.usageKnown && device.usagePage == 1 && (device.usage == 6 || device.usage == 2);
}

bool HasKeyboardOrMouseSibling(const Collection& device) {
	for (const auto& path : PresentHidPaths()) {
		if (!Sibling(device.path, path))
			continue;

		Collection sibling{ path };
		sibling.usageKnown = ReadUsage(path.c_str(), sibling.usagePage, sibling.usage);
		if (IsKeyboardOrMouse(sibling))
			return true;
	}

	return false;
}
```

Each function is one step: `InterfacePath` handles the SetupAPI buffer dance for one entry,
`PresentHidPaths` lists the devices, and `HasKeyboardOrMouseSibling` is the decision, readable
without opening the others.

`.claude/skills/cpp-code/SKILL.md` holds the C++ house rules for `DLL/`: naming, exceptions, ownership,
per-frame code, hand-written asm and comments. Read it before the first line of C++ work, not after a
problem. Its `references/core-guidelines.md` summarises the general C++ Core Guidelines for looking up a specific
rule. The rules in this file win if they ever disagree.

`AGENTS.md` is the only instruction file for agents. Don't add another tool's copy, such as `CLAUDE.md`.

## Commits

Write the subject as a short imperative sentence describing the behaviour change, without a type prefix
(e.g. "Defer the DLC installed checks at startup"). Branch off `develop`, the main branch.

Most commits need no body. Add one only for what a reader of the diff cannot see: why the change is shaped
this way, a limitation that survives it, or a compatibility trap. Keep it to a few plain sentences.

A commit message is not a report. Keep research notes, evidence, validation diaries, review requests and
pending work out of it: those belong in `docs/`, a pull request or an issue, where they can be corrected
after the fact. Do not format a body with markdown headings, bullet lists or backticks.

## Finishing a change

This repository is public and has several contributors. Every push to `develop` also replaces the development
build that users download, and a new version in `Directory.Build.props` creates a pre-release. Commit locally
and push only when the person you work for asks for that push.

Before a push to `develop`:

- The framework, `GUI.Core` and `Installer.Core` tests pass.
- The DLL builds in Release, and `BuildAndRun.ps1 -VerifyManifest -DllPath <the built DLL>` passes.
- A change to a hook, patch or game read has been seen working in a game boot, or the hand-off says it hasn't.
