<#
.SYNOPSIS
    Packs a built plugin into the one .rsmod file players install from the configurator's Plugins page.

.DESCRIPTION
    Writes the plugin's <Id>.manifest.json and <Id>.requires.json with RSMods' DumpPluginManifest, then zips
    everything beside the DLL, except the linker's own files, as <Id>/... into <Id>.rsmod next to that folder.
    The id is the DLL's name.

.PARAMETER Dll
    The plugin's built DLL, in a folder that holds only what ships with it.

.PARAMETER RSMods
    An RSMods xinput1_3.dll of the version the plugin targets.

.EXAMPLE
    powershell Build/Pack-Plugin.ps1 -Dll C:\DropPedal\Release\DropPedal.dll -RSMods C:\Rocksmith2014\xinput1_3.dll
    Writes C:\DropPedal\DropPedal.rsmod.
#>
param (
    [Parameter(Mandatory = $true)]
    [string]$Dll,
    [Parameter(Mandatory = $true)]
    [string]$RSMods
)

$ErrorActionPreference = 'Stop'

$Dll = (Resolve-Path $Dll).Path
$RSMods = (Resolve-Path $RSMods).Path
$id = [System.IO.Path]::GetFileNameWithoutExtension($Dll)
$folder = Split-Path $Dll -Parent
if ($id -notmatch '^[A-Za-z0-9_-]{1,64}$') {
    throw "$id can't be a plugin id: use up to 64 letters, digits, - and _."
}

# Deleted first, so a dump that fails can't leave an older build's files to be packed.
$manifest = Join-Path $folder "$id.manifest.json"
$requires = Join-Path $folder "$id.requires.json"
foreach ($path in $manifest, $requires) {
    if (Test-Path $path) { Remove-Item $path }
}

& cmd /c "$env:WINDIR\SysWOW64\rundll32.exe `"$RSMods`",DumpPluginManifest `"$Dll`""
foreach ($path in $manifest, $requires) {
    if (-not (Test-Path $path)) {
        throw "DumpPluginManifest didn't write $path. The plugin has to load and accept this RSMods; see RSMods_debug.txt."
    }
}

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$linkerFiles = '.pdb', '.lib', '.exp', '.ilk'
$files = Get-ChildItem $folder -Recurse -File | Where-Object { $linkerFiles -notcontains $_.Extension }

$package = Join-Path (Split-Path $folder -Parent) "$id.rsmod"
if (Test-Path $package) { Remove-Item $package }
$zip = [System.IO.Compression.ZipFile]::Open($package, 'Create')
try {
    foreach ($file in $files) {
        $name = $id + '/' + $file.FullName.Substring($folder.Length + 1).Replace('\', '/')
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $file.FullName, $name)
    }
}
finally {
    $zip.Dispose()
}

Write-Host "Packed $($files.Count) files into $package"
