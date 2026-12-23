# The RSMods plugin SDK

Everything a plugin builds against. In the RSMods repository these files are part of the source tree;
`Build/Pack-Sdk.ps1` copies them, with the same folders, into `RSModsSdk-<version>.zip`.

| Path | What it is |
|---|---|
| `DLL/Plugin/include/RSModsSdk.hpp`, `RSModsSdkMain.hpp` | The C++20 SDK. Start here |
| `DLL/Plugin/include/RSMods*.h` | The C interfaces under it, which another language can use directly |
| `DLL/Framework/`, `DLL/Lib/Json/` | What the SDK includes |
| `DLL/Lib/ImGUI/` | The ImGui a plugin that draws windows compiles in; it has to be the host's version |
| `DLL/Plugin/Examples/Probe/` | A plugin that uses all of it, with a project file to copy |
| `Build/Pack-Plugin.ps1` | Packs a built plugin into the `.rsmod` file players install |

The "Plugins" section of `DLL/Framework/README.md` in the RSMods repository is the guide.
