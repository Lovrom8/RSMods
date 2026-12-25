# External mods

Mods that live in their own repos and compile into RSMods' own DLL. A mod can instead ship as a plugin, a DLL of
its own that the official RSMods loads, so players don't need a custom build and you release on your own schedule.
Prefer that unless the mod needs our mesh and texture helpers, one of the configurator's built-in editors or other
internals the plugin interfaces don't offer; `../Framework/README.md`, "Plugins", compares the two.

Clone or submodule each mod into its own folder here:

```
DLL/ExternalMods/DropPedal/DropPedalMod.cpp
DLL/ExternalMods/DropPedal/Audio/AsioTap.cpp
```

Everything in this folder except this file is git-ignored. `DLL/ExternalMods.targets` compiles every
`.cpp` under a mod's folder, at any depth, except under `Tests/` folders.

## Writing one

- Don't include `stdafx.h`: it's force-included. Include framework and game headers from the `DLL` folder,
  e.g. `#include "Framework/Framework.hpp"`, `#include "MemUtil.hpp"`.
- Include your own headers from your repo's folder, e.g. `#include "Audio/AsioTap.hpp"`. The DLL folder is
  searched first, so a header named like one of the DLL's (`MemUtil.hpp`) needs its folder in the path.
- The mod is an ordinary `IMod` with a `ModRegistrar` (`Framework/README.md`, "Adding a mod"). It compiles
  against the framework source, so a breaking framework change fails in your build, not at runtime.
- Prefix setting keys with the mod's name; every mod shares one key space.
- Extra libraries: `#pragma comment(lib, "...")` in your source.
- A setup program of your own: ship it next to RSMods.exe and give a setting `.WithEditor("exe:YourSetup.exe")`. The
  mod's pane shows a button that starts it in place of the settings list; only a plain `.exe` name in that folder is
  allowed. Keep declaring the settings so the manifest holds their defaults. The configurator saves before it starts the
  program, stays locked while it runs and rereads RSMods.ini when it exits, so write only your own keys.

## Building and shipping

Build `RSMods.sln` as usual. The built DLL contains your mods, so its settings no longer match the committed
`mods.manifest.json`: write your build's own with

```
powershell DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest -ManifestPath <file>
```

and ship it as `mods.manifest.json` next to the GUI exe, which prefers it over the one built in.

The build names your mod folders in the DLL's version info ("SpecialBuild"). The official installer reads it and
asks before replacing a custom build; if the player agrees, it renames your manifest to `mods.manifest.json.bak`.
`-DumpManifest` without `-ManifestPath` and `-VerifyManifest` refuse to run while this folder has mods in it.

## Update notices

A custom build never tells players about RSMods releases, because installing one would replace the build and drop
your mods. To have the in-game notice and the configurator check your own releases instead, add
`RSModsRelease.props` at the top of your mod's folder:

```xml
<Project>
  <PropertyGroup>
    <RSModsReleaseRepo>owner/RepoName</RSModsReleaseRepo>
    <RSModsReleaseVersion>0.3.0</RSModsReleaseVersion>
  </PropertyGroup>
</Project>
```

The repo's latest GitHub release is compared with `RSModsReleaseVersion`, so raise that with every release and
put the same version in the release tag (`v0.3.0`). The notice names the repo ("RepoName"). The build writes both
values into the DLL's version info ("PrivateBuild"), where the configurator reads them. Only one mod in a build may
declare a release repo, and the build fails on a malformed repo or version.

Background: `Framework/docs/plugin-distribution.md`, and for plugins `Framework/docs/plugin-loader-plan.md`.
