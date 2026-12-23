# Plugin distribution & the trust boundary

> **Status: direction, not committed.** This records how third-party mods should be allowed to ship and
> what stops replacing maintainer review as the trust boundary — and, more importantly, how to sequence
> that change so it doesn't tax a framework that is still moving. It revisits the `abi-shim` decision
> (reviewed in-tree source) in light of "if people want plugins in their own repos, let them."
>
> **Update 2026-09-26:** nobody currently needs #2. Contributors are core team working in-tree, and the one
> outside author keeps their own fork. The route for "a mod in its own repo" is #1.
>
> **Update 2026-10-09:** #1 is built. The fork's author asked for it to bring DropPedal and the audio side of
> their Audio Bridge in as mods instead of maintaining the fork; see `DLL/ExternalMods/README.md`.
>
> **Update 2026-12-16:** #2 and #3 are being built together, as the sequence below asks, with Drop Pedal as the
> first plugin and before the second-author trigger is met: [`plugin-loader-plan.md`](plugin-loader-plan.md). The
> loader, consent in the configurator and the verified badge are in; the conformance plugin is not yet.
>
> **Update 2026-12-23:** the conformance plugins are in, and a plugin ships as one `.rsmod` file that the configurator
> installs (step 13 of the plan).

## The one question is really three

"Let external devs ship plugins from their own repos" bundles three decisions with very different costs.
Keeping them separate is the whole point of this doc.

1. **Out-of-tree distribution** — a mod lives in its author's repo instead of `DLL/Mods/`.
2. **Runtime binary loading** — the host `LoadLibrary`s separate `.dll` files instead of the mod being
   compiled into `RSMods.dll`.
3. **Trust boundary** — maintainer review of source vs. user-assumed risk.

Only #2 is expensive, and #3 is not the free choice it looks like. Treat them as one ("let them have
it") and you pay #2's cost to get #1's benefit, and back into #3 without deciding it.

## #1 — Out-of-tree distribution: cheap, do it

A mod is one `.cpp` implementing `IMod` plus a `ModRegistrar`. Nothing about that requires it to live in
this repo. Authors can keep mods in their own repos and pull them into a build. This delivers most of
"their own repo" with **zero contract commitment**: the mod still compiles against the current
`IMod`/`ModContext`, so the framework stays free to change. The two seams that used to block it are gone:
settings, key bindings and GUI rendering come from the mod's own schema (`settings-schema.md`), and a mod
needs no core edits (README, "Adding a mod").

**How it works:**

- **Folder:** `DLL/ExternalMods/` is git-ignored except its README. Each mod repo is cloned or submoduled
  into its own subfolder.
- **Project:** `DLL/ExternalMods.targets`, imported by `DLL.vcxproj`, compiles every `.cpp` under
  `ExternalMods\<repo>\` (any depth, `Tests` folders excluded) with a wildcard. The main project stays
  wildcard-free because Visual Studio rewrites wildcards in the project file it edits. It doesn't edit
  imported files, and these files arrive through git rather than the IDE, so the import should be safe.
  Verified from the command line; **check it in the IDE before relying on it there.**
- **Precompiled header:** `stdafx.h` is force-included and the `DLL` folder is on the include path, so a
  file at any depth shares the precompiled header and includes framework headers project-rooted.
- **Unlisted-file check:** the import lists the external files, so `CheckAllSourcesListed` passes.
- **Settings and GUI:** `DumpManifest` includes external mods' settings, so `BuildAndRun.ps1` refuses to
  dump or verify the committed manifest while `ExternalMods` has sources; `-ManifestPath` writes the custom
  build's own. The GUI prefers a loose `mods.manifest.json` next to its exe over the embedded one, so a
  custom build ships its manifest without rebuilding the GUI.
- **API changes:** the mod compiles against the framework as source, so a breaking `ModContext` change fails
  loudly in the mod's own build. No versioning, nothing frozen.

**Limit:** end users can't drop a mod in; someone builds a DLL that includes it. The badge idea below
still works at source level: the official build can pin a vetted set of external repos as submodules.

## #2 — Runtime binary loading: the expensive one, and the real subject of the old deferral

Loading a separate binary means `IMod`/`ModContext` can no longer be the boundary. They are full of
`std::vector<std::string_view>`, `std::function`, and `ModContext&` — C++ types that do **not** survive a
DLL boundary across different compilers, STL versions, or build flags. The result of pretending they do
is silent ABI mismatch and crashes. A real binary boundary needs a **versioned C function-table shim**,
and some things structurally cannot cross it — the raw D3D device handle, which is why owner-scoped
render callbacks stay deleted (`render-hooks.md`).

Building the shim is not the hard part. **The hard part is that a published binary contract freezes
`ModContext` while it is still being reshaped.** Recent changes make the point: RenderHooks was deleted,
`Registry().Tick` lost its `GameLoopState&`, and `Settings()`, key bindings, draw callbacks and HUD layout
areas were added. Every one of those was free and would have been a breaking-change negotiation with
strangers under a shipped ABI. The original deferral (README, `abi-shim`) was about **timing**, not principle: freeze a contract
that has stopped moving and the freeze is cheap; freeze one mid-flight and it taxes every future refactor.

## #3 — The trust boundary: for native in-process code you can't keep review as *enforcement*

This is the decision hiding inside #2. The honest constraint:

> There is no in-process sandbox for a native plugin. A DLL injected into the game — in a codebase that
> already uses Detours and raw `WriteProcessMemory` — can ignore `ModContext` entirely and do anything
> the process can: patch game code, open sockets, touch the filesystem, all with the user's account
> privileges.

The capabilities layer is decoupling-only for exactly this reason (`abi-shim`): it cannot enforce
against a binary that declines to use it. So **the moment #2 is allowed, review has already stopped being
a technical boundary**, whether or not that was decided. What review can still be is a *social* signal.
The replacement for "we audited this" is necessarily "you chose to trust this author," i.e. user-assumed
risk — the mod-loader model (SKSE, BepInEx, Nexus). That model is fine and proven; it just has to be
entered deliberately, not backed into.

One project-level note that argues against a *silent* free-for-all: this is native code injected into a
game, distributed on modding sites, running with full user privileges — not a marketplace extension with
some sandboxing. "RSMods plugins can silently be malware" is a hit to the **project's** reputation, not
just a risk to one user. That is a reason to keep a visible trust signal, not a reason to refuse #2.

## The move: review as a badge, not a gate

Keep review — stop making it a bottleneck. Concretely, once #2 exists:

- The loader shows the user **who signed** a plugin and whether it is on the project's **verified** list.
- Verified = someone read the source (the old bar), now surfaced as a *badge* instead of a merge gate.
- Default is **load-anything-behind-a-warning**: unverified plugins run, the user is told they are
  unaudited.

This gives independent repos and no maintainer merge gate (what "let them have it" is reaching for),
while not staking the project's name on unaudited native code. Review changes role; it does not disappear.

## Recommended sequence

1. **Make the *source* surface zero-core-edit — done (2026-09-26).** Settings, key bindings and the GUI
   come from the schema, and `Build/New-Mod.ps1` writes a new mod's explicit project entries. The project
   deliberately stays wildcard-free (Visual Studio rewrites wildcards); a build check fails on any `.cpp`
   missing from it. The external-repo route in #1 was built on 2026-10-09.
2. **Bake the API on real consumers.** This is where it stands: the fork's author is moving DropPedal and the
   Audio Bridge's audio side to external mods (October 2026), which added the audio input chain
   (`audio-input.md`), ImGui overlays and before-reset callbacks. Two or three real external mods is the
   signal that `ModContext` has stopped moving.
3. **Then cut #2 and #3 together**, once both hold:
   - the mod-facing headers (`ModContext`, `IMod`, the HUD/draw/menu/settings/command types) go about two
     months without a breaking change (they changed in 5 of the 8 weeks to late September 2026), and
   - at least two outside authors want to ship binaries from their own repos and can name the hooks they
     need.

   Then ship the versioned C ABI shim **and** the signed/verified loader model in the same step, because
   #2 forces #3. [`plugin-abi-sketch.md`](plugin-abi-sketch.md) sketches that shim against the current
   `ModContext`: per-subsystem interfaces, each versioned on its own, so the stable parts (mods, settings,
   commands, HUD, audio) can freeze before the rest; the settings schema as JSON; ImGui as an optional,
   version-pinned interface; draw interceptors in-tree only (`render-hooks.md`); and a committed conformance
   plugin that every host build must still load. Until then, prefer adding to the mod-facing API over
   changing it, so the eventual freeze is cheap.

## What this doesn't change

- **In-tree mods stay first-class.** Nothing here removes `DLL/Mods/`; built-ins and verified contributions
  keep compiling straight in. The ABI is an *additional* surface for people who want independence, not a
  replacement for the internal C++ API.
- **`IMod`/`ModContext` remain internal and unfrozen** until step 3. Do not treat them as an ABI before
  then (README design boundary still stands).
- **Capabilities stay decoupling-only** (planned, not built). They would organize the surface and shrink
  review diffs; they are not and cannot be a security boundary against a binary (`abi-shim`).
