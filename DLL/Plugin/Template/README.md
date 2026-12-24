# StarterPlugin

A plugin for [RSMods](https://github.com/Lovrom8/RSMods). It shows how far into the song you are; F7 hides that.

## Install

Download `StarterPlugin.rsmod` from the releases and double-click it, or choose "Install from file" on the Plugins page
of the RSMods configurator. Then switch it on there.

## Build

Needs Visual Studio 2022 with "Desktop development with C++", and the RSMods plugin SDK unpacked into `RSModsSdk`, where
`New-Plugin.ps1` has put it. After cloning this repo elsewhere, unpack `RSModsSdk-<version>.zip` from an RSMods release.

```
msbuild StarterPlugin.vcxproj /p:Configuration=Release /p:Platform=Win32
powershell RSModsSdk\Build\Pack-Plugin.ps1 -Dll bin\Release\StarterPlugin\StarterPlugin.dll -RSMods RSModsSdk\RSMods\xinput1_3.dll
```

This writes `bin\Release\StarterPlugin.rsmod`.

## Release

1. Raise the version in `StarterPlugin.rc` and commit it.
2. Push a tag with that version, such as `v1.1.0`.

GitHub then builds the plugin and publishes it, and players who have it are offered the update in the configurator.
