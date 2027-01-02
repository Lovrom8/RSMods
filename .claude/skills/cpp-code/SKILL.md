---
name: cpp-code
description: C++ house rules for DLL/ in this repository, on top of the C++ Core Guidelines. Use when writing, reviewing or refactoring C++ in DLL/.
---

# C++ in this repository

These are the rules for `DLL/` that differ from or add to the C++ Core Guidelines. The general
guidelines are summarised in `references/core-guidelines.md`; read the relevant section there when
a change needs a specific rule.

## Where the house style differs

`AGENTS.md` is the house style and wins wherever it differs from the general guidelines. The
differences that come up most:

- **Naming.** The guidelines show `underscore_style`. This tree uses `PascalCase` for types and
  functions, `camelCase_` for private members, and `kPascalCase` for file-scope constants. Match
  the surrounding file's style, and name things after what they do, never after the game's or an engine's
  internal names; see `AGENTS.md`, "Code style".
- **Function shape.** A function does one job and reads top to bottom as a few short paragraphs
  separated by blank lines. Split it along the jobs you would name separately when explaining it,
  and don't split one idea into a chain of one-line helpers. `AGENTS.md`, "Code style", has a
  worked example.
- **Exceptions.** E.* applies to the configurator and the installer. In the DLL, code that runs on
  a game thread, inside a hook, or while other threads are suspended must not throw, allocate, log
  or take a lock; see `AGENTS.md`, "Memory patching". Report a failure through a return value and
  let the caller log it after the critical section.
- **Smart pointers.** R.* applies to code that owns its memory. A pointer into the game's address
  space is neither owned nor freed, and a gateway reachable from game code is never freed at all.
  Do not wrap one in a `unique_ptr`.
- **The DLL builds at `/W4 /WX`.** A warning is a build failure, so fix it rather than suppress it.

## Data and per-frame code

- **Prefer a table to another branch.** A new patch site, boot bundle, mod setting or mixer channel
  is a row of data, not a new `if`. `DLL/Mods/VolumeDisplayMod.hpp` is the shape to copy: a small
  `struct` and a `static constexpr std::array` where the row index carries the meaning. A table is
  reviewable at a glance and testable without the game; a branch chain is neither.
- **Settings are declared, not parsed.** A mod returns them from `Settings()` and
  `mods.manifest.json` is generated from that. Never hand-edit the manifest and never read a key
  out of the ini yourself.
- **Per-frame code pays every frame.** A `Tick` or a hook on a game thread reads a cached value; it
  does not recompute, allocate, format a string or touch the filesystem. Compute on change, read on
  the frame.
- **Per.6 is a hard rule here.** No performance claim without a measurement over repeated runs of
  both builds. "Should be faster" is not a result.
- **Do not reach for SIMD intrinsics.** This is a 32-bit x86 DLL running inside someone else's
  frame, and nothing in it is a throughput kernel. If a hot loop ever turns out to be one, it needs
  a cpuid feature check, a runtime dispatch and a scalar fallback, which is a design decision and
  not a local optimisation.

## Hand-written asm

A `__declspec(naked)` stub is the one place the compiler cannot check the work, so the rules are
mechanical. The production examples are in `DLL/MemUtil.cpp`.

- A naked function has no prologue, no epilogue and no locals. Do nothing in it but save state,
  call into ordinary C++, and restore.
- **`ret N` must equal the callee-popped argument bytes exactly.** Five pointer-sized arguments is
  `ret 14h`, six is `ret 18h`. The wrong `N` compiles, links, and passes every portable test, then
  corrupts the stack at runtime. That has already happened once here.
- Account for what you pushed when reading an argument off the stack.
  `MemUtil::JumpToVersioned` reads `[esp + 36]` because `pushfd` and `pushad` sit below it.
- Keep hook state per thread. A value shared between hooks sends one thread to another thread's
  address.
- A change to a stub or a site runs the memory protection suites, which execute the production
  stubs with stack canaries: the whole `UnitTests.exe`, or one mode per run with
  `UnitTests.exe --gtest_filter=MemoryProtection<Mode>Isolated.*` (never `MemoryProtection*`, which
  runs every mode in one process). Those suites exist because of the `ret` bug above.
- Everything else about patching, including the single-writer rule and byte-checked sites, is in
  `AGENTS.md`, "Memory patching". Read it before touching a hook.

## Comments

- Put a comment on its own line above the code it explains, never trailing at the end of a line.
- Keep it short. One line is usually enough; a paragraph above a function means the function needs splitting or naming better.
- Prefer names, types, and small functions that make the operation self-explanatory.
- Comment information the code cannot express clearly: why a choice is necessary, invariants, units, ownership and lifetime, concurrency constraints, ABI/platform traps, and non-obvious rejected alternatives.
- Do not narrate statements, repeat a function or type name, or describe an obvious control flow.
- Keep session history, dates, validation diaries, and temporary implementation status out of production source. Preserve that evidence in design documents, issues, or commits.
- Public API comments describe the contract: preconditions, postconditions, ownership, error behavior, and observable side effects. They do not walk through the implementation.
- Keep comments locally true. Update or remove them in the same change that invalidates them.
- Make `TODO` and `FIXME` notes actionable by naming the missing condition or linking the tracked work; avoid vague promises.
- If explaining the code requires a long comment, first try extracting a named function or domain type. Retain the comment when the remaining complexity is inherent.
- Reference an external specification or algorithm only when a maintainer needs it to verify behavior or preserve compatibility.

## Before finishing

- Read the diff top to bottom as a reviewer would. Each function should read as a few short
  paragraphs, not as one block.
- No line holds several statements. A short guard such as `if (!device) return false;` is fine;
  a body with more than one statement goes on its own lines.
- Naming matches the surrounding file.
- Nothing on a game thread, in a hook or under suspended threads throws, allocates, logs or locks.
- A changed patch site or stub has been through the `MemoryProtection*Isolated` suites.
