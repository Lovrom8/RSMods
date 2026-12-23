<#
.SYNOPSIS
    Packs what a plugin author builds against into Build/Artifacts/RSModsSdk-<version>.zip.

.DESCRIPTION
    Copies the plugin headers, the SDK with the files it includes, ImGui, the probe example and Pack-Plugin.ps1, in
    the repository's own folders, so the example builds from the package as it does from the repository.

.PARAMETER VerifyBuild
    Also unpacks the zip beside it and builds the example from there, which fails when a file is missing.

.EXAMPLE
    powershell Build/Pack-Sdk.ps1 -VerifyBuild
#>
param (
    [switch]$VerifyBuild
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path $PSScriptRoot -Parent
$artifacts = Join-Path $PSScriptRoot 'Artifacts'

$files = @(
    'Build/Pack-Plugin.ps1'
    'DLL/Plugin/README.md'
    'DLL/Plugin/include/*.h'
    'DLL/Plugin/include/*.hpp'
    'DLL/Plugin/Examples/Probe/README.md'
    'DLL/Plugin/Examples/Probe/*.?pp'
    'DLL/Plugin/Examples/Probe/*.vcxproj'
    'DLL/Framework/SettingJson.hpp'
    'DLL/Framework/SettingsSchema.hpp'
    'DLL/Lib/Json/json.hpp'
    'DLL/Lib/ImGUI/LICENSE.txt'
    'DLL/Lib/ImGUI/imconfig.h'
    'DLL/Lib/ImGUI/imgui.h'
    'DLL/Lib/ImGUI/imgui_internal.h'
    'DLL/Lib/ImGUI/imstb_*.h'
    'DLL/Lib/ImGUI/imgui.cpp'
    'DLL/Lib/ImGUI/imgui_draw.cpp'
    'DLL/Lib/ImGUI/imgui_tables.cpp'
    'DLL/Lib/ImGUI/imgui_widgets.cpp'
)

$version = @(Select-Xml -Path (Join-Path $repo 'Directory.Build.props') -XPath '//Version')[0].Node.InnerText.Trim()
if ($version -notmatch '^\d+(\.\d+){1,3}$') { throw "Unexpected version '$version' in Directory.Build.props." }

New-Item -ItemType Directory -Force $artifacts | Out-Null
$package = Join-Path $artifacts "RSModsSdk-$version.zip"
if (Test-Path $package) { Remove-Item $package }

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$zip = [System.IO.Compression.ZipFile]::Open($package, 'Create')
try {
    foreach ($pattern in $files) {
        $matched = @(Get-ChildItem (Join-Path $repo $pattern) -File)
        if ($matched.Count -eq 0) { throw "Nothing matches $pattern." }

        foreach ($file in $matched) {
            $name = $file.FullName.Substring($repo.Length + 1).Replace('\', '/')
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $file.FullName, $name)
        }
    }
}
finally {
    $zip.Dispose()
}
Write-Host "Packed $package"

if (-not $VerifyBuild) { return }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'No Visual Studio install with MSBuild and the C++ toolset found.' }

# Emptied first, so a file an earlier package held can't hide one this package lacks.
$unpacked = Join-Path $artifacts 'sdk-verify'
if (Test-Path $unpacked) { Remove-Item $unpacked -Recurse -Force }
[System.IO.Compression.ZipFile]::ExtractToDirectory($package, $unpacked)

& $msbuild (Join-Path $unpacked 'DLL/Plugin/Examples/Probe/RSModsProbe.vcxproj') /m /nologo /v:minimal /p:Configuration=Release /p:Platform=Win32
if ($LASTEXITCODE -ne 0) { throw 'The example does not build from the package.' }
Write-Host 'The example builds from the package.'
