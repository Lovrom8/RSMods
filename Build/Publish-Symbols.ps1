<#
.SYNOPSIS
    Uploads the native mod's DLL and PDB for one commit to the version's symbols release on GitHub.

.DESCRIPTION
    CI artifacts expire, but a crash dump can arrive months after the build it came from. Every DLL
    records its commit in its PDB path (rsmods\<commit>\xinput1_3.pdb), so the crash bot finds the
    matching files as the assets xinput1_3-<commit>.pdb and xinput1_3-<commit>.dll on the pre-release
    tagged RSModsSymbols-v<version>. A pre-release is never what the configurator offers as an update.

    The first build of a commit keeps its assets: a rebuild links a new PDB, which would no longer
    match the DLL testers already downloaded.

    Needs the gh CLI, signed in or given GH_TOKEN and GH_REPO.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Version,
    [Parameter(Mandatory)] [string] $Commit,
    [Parameter(Mandatory)] [string] $BuildDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$tag = "RSModsSymbols-v$Version"

$existing = @(gh release view $tag --json assets --jq '.assets[].name' 2>$null)
if ($LASTEXITCODE -ne 0) {
    Write-Host "Creating the $tag pre-release."
    gh release create $tag --prerelease --target $Commit --title "RSMods $Version debug symbols" `
        --notes "Debug symbols for every develop build of $Version, for reading crash dumps. Not an installer."
    if ($LASTEXITCODE -ne 0) {
        throw "Could not create the $tag release."
    }
    $existing = @()
}

$staging = Join-Path ([System.IO.Path]::GetTempPath()) "rsmods-symbols-$Commit"
New-Item -ItemType Directory -Force -Path $staging | Out-Null

$uploads = @()
foreach ($extension in 'pdb', 'dll') {
    $file = Join-Path $BuildDir "xinput1_3.$extension"
    $assetName = "xinput1_3-$Commit.$extension"
    if (-not (Test-Path $file -PathType Leaf)) {
        throw "Built file not found at '$file'."
    }

    if ($existing -contains $assetName) {
        Write-Host "$assetName is already on $tag; keeping the first build's copy."
        continue
    }

    $staged = Join-Path $staging $assetName
    Copy-Item $file $staged
    $uploads += $staged
}

if ($uploads.Count -gt 0) {
    gh release upload $tag @uploads
    if ($LASTEXITCODE -ne 0) {
        throw "Could not upload the symbols to $tag."
    }
}

Write-Host "Symbols publish OK: $tag" -ForegroundColor Green
