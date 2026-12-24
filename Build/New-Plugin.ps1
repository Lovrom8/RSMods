<#
.SYNOPSIS
    Creates a new plugin in a folder of its own, ready to build, from the RSMods plugin SDK.

.DESCRIPTION
    Copies DLL/Plugin/Template under the plugin's name: a small working mod, its project, its version resource and a
    GitHub workflow that builds it and publishes a release for each version tag. The SDK this script came with goes
    into the folder's RSModsSdk, which the project builds against and .gitignore leaves out.

    Run it from the unpacked SDK, RSModsSdk-<version>.zip, not from the RSMods repository.

.PARAMETER Name
    The plugin's id: its DLL's name, and its folder's in RSMods\Plugins.

.PARAMETER Repo
    The GitHub repo its releases will come from, as owner/name.

.PARAMETER Path
    The folder to create. The plugin's name in the current folder by default.

.EXAMPLE
    powershell Build/New-Plugin.ps1 -Name SongClock -Repo someone/SongClock -Path C:\src\SongClock
#>
param (
    [Parameter(Mandatory = $true)]
    [string]$Name,
    [Parameter(Mandatory = $true)]
    [string]$Repo,
    [string]$Path = (Join-Path (Get-Location) $Name)
)

$ErrorActionPreference = 'Stop'

if ($Name -cnotmatch '^[A-Z][A-Za-z0-9]{0,63}$') {
    throw 'Name must be PascalCase letters and digits, up to 64, e.g. SongClock.'
}
if ($Repo -notmatch '^[A-Za-z0-9-]+/[A-Za-z0-9._-]+$') {
    throw "Repo must be a GitHub repo as owner/name, not '$Repo'."
}

$sdk = Split-Path $PSScriptRoot -Parent
$rsmods = Join-Path $sdk 'RSMods\xinput1_3.dll'
if (-not (Test-Path $rsmods)) {
    throw "$sdk isn't the unpacked plugin SDK. Build/Pack-Sdk.ps1 makes it, and RSMods' releases carry it."
}

$Path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
if (Test-Path $Path) { throw "$Path already exists." }

$info = (Get-Item $rsmods).VersionInfo
$version = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart

# In this order: the repo's placeholder holds the plugin's.
$replacements = [ordered]@{
    'PluginAuthor/StarterPlugin' = $Repo
    'PluginAuthor' = ($Repo -split '/')[0]
    'StarterPlugin' = $Name
    'Starter Plugin' = $Name -creplace '(?<=[a-z0-9])(?=[A-Z])', ' '
    '00000000-0000-0000-0000-000000000000' = [guid]::NewGuid().ToString().ToUpperInvariant()
    'RSMODS_VERSION: 0.0.0.0' = "RSMODS_VERSION: $version"
}
$utf8 = New-Object System.Text.UTF8Encoding($false)

$template = Join-Path $sdk 'DLL\Plugin\Template'
foreach ($file in Get-ChildItem $template -Recurse -File -Force) {
    $relative = $file.FullName.Substring($template.Length + 1).Replace('StarterPlugin', $Name)
    $target = Join-Path $Path $relative
    New-Item -ItemType Directory -Force (Split-Path $target -Parent) | Out-Null

    $text = [System.IO.File]::ReadAllText($file.FullName)
    foreach ($replacement in $replacements.GetEnumerator()) {
        $text = $text.Replace($replacement.Key, $replacement.Value)
    }
    [System.IO.File]::WriteAllText($target, $text, $utf8)
}

$ownSdk = Join-Path $Path 'RSModsSdk'
New-Item -ItemType Directory $ownSdk | Out-Null
foreach ($folder in 'Build', 'DLL', 'RSMods') {
    Copy-Item (Join-Path $sdk $folder) $ownSdk -Recurse
}

Write-Host "Created $Path. Its README.md says how to build and release it."
