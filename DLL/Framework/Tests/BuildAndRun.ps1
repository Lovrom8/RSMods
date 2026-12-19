#!/usr/bin/env pwsh
# Builds and runs the Framework unit tests.
#
# Each *Tests.cpp is a standalone console program with its own main() that
# returns 0 on success and non-zero on failure. The framework is host-agnostic
# (no windows.h / stdafx), so each test compiles against only the handful of
# framework translation units it actually uses.
#
# Run locally:   pwsh DLL/Framework/Tests/BuildAndRun.ps1 [-DumpManifest [-ManifestPath <file>]]
# CI entrypoint: appveyor.yml (the `test_script` step runs this script on the develop branch).
#
# Exits non-zero if any test fails to build or reports test failures.

param (
    [switch]$DumpManifest,
    [switch]$VerifyManifest,
    # Where -DumpManifest writes. A build with external mods ships its own manifest next to the GUI exe.
    [string]$ManifestPath
)

$ErrorActionPreference = 'Stop'

$TestsDir  = $PSScriptRoot
$Framework = Split-Path $TestsDir -Parent            # ...\DLL\Framework
$OutDir    = Join-Path $TestsDir 'bin'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$candidateDlls = @(
    (Join-Path $TestsDir '..\..\Installer\Resources\xinput1_3.dll'),
    (Join-Path $TestsDir '..\..\..\Installer\Resources\xinput1_3.dll'),
    (Join-Path $TestsDir '..\..\Release\xinput1_3.dll')
)
$dll = $candidateDlls | Where-Object { Test-Path $_ } | Sort-Object { (Get-Item $_).LastWriteTimeUtc } -Descending | Select-Object -First 1

# The committed manifest describes the official build only; external mods' settings must not leak into it.
$externalMods = Join-Path $TestsDir '..\..\ExternalMods'
$externalSources = @(Get-ChildItem $externalMods -Recurse -Filter *.cpp -ErrorAction SilentlyContinue)
function Stop-IfExternalMods {
    if ($externalSources.Count -gt 0) {
        Write-Host "DLL/ExternalMods has mods in it, so the built DLL doesn't match the committed mods.manifest.json." -ForegroundColor Red
        Write-Host "Use -DumpManifest -ManifestPath <file> for this build's own manifest, or move them out and rebuild." -ForegroundColor Yellow
        exit 1
    }
}

if ($DumpManifest) {
    if ($dll -and (Test-Path $dll)) {
        if ($ManifestPath) {
            $manifestPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ManifestPath)
        }
        else {
            Stop-IfExternalMods
            $manifestPath = (Resolve-Path (Join-Path $TestsDir '..\..\..\mods.manifest.json')).Path
        }
        Write-Host "=== Dumping mods.manifest.json ===" -ForegroundColor Cyan
        & cmd /c "C:\Windows\SysWOW64\rundll32.exe `"$dll`",DumpManifest `"$manifestPath`""
        Write-Host "Manifest successfully dumped to $manifestPath" -ForegroundColor Green
        exit 0
    }
    else {
        Write-Host "xinput1_3.dll not found; build DLL before dumping manifest." -ForegroundColor Red
        exit 1
    }
}

if ($VerifyManifest) {
    if ($dll -and (Test-Path $dll)) {
        Stop-IfExternalMods
        $manifestPath = (Resolve-Path (Join-Path $TestsDir '..\..\..\mods.manifest.json')).Path
        $tempPath = [System.IO.Path]::GetTempFileName()
        try {
            Write-Host "=== Verifying mods.manifest.json currency ===" -ForegroundColor Cyan
            & cmd /c "C:\Windows\SysWOW64\rundll32.exe `"$dll`",DumpManifest `"$tempPath`""
            $committed = (Get-Content $manifestPath -Raw).Trim() -replace "`r`n", "`n"
            $dumped = (Get-Content $tempPath -Raw).Trim() -replace "`r`n", "`n"
            if ($committed -ne $dumped) {
                Write-Host "ERROR: mods.manifest.json is out of date with DLL declarations!" -ForegroundColor Red
                Write-Host "Run 'powershell DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest' to sync the committed manifest." -ForegroundColor Yellow
                exit 1
            }
            Write-Host "mods.manifest.json is up to date with DLL declarations." -ForegroundColor Green
            exit 0
        }
        finally {
            if (Test-Path $tempPath) { Remove-Item $tempPath -Force }
        }
    }
    else {
        Write-Host "xinput1_3.dll not found; build DLL before verifying manifest." -ForegroundColor Red
        exit 1
    }
}

# Extra framework translation units each test must link against (besides its own .cpp).
$Tests = @(
    @{ Name = 'ConflictResolverTests';  Sources = @() },  # header-only resolver
    @{ Name = 'ResourceLedgerTests';    Sources = @('ResourceLedger.cpp') },
    @{ Name = 'HookWatchdogTests';      Sources = @('HookWatchdog.cpp') },
    @{ Name = 'StallMonitorTests';      Sources = @('StallMonitor.cpp') },
    @{ Name = 'RenderThreadLogTests';   Sources = @('RenderThreadLog.cpp') },
    @{ Name = 'AspectRatioTests';      Sources = @() },  # header-only aspect math
    @{ Name = 'InputCaptureTests';      Sources = @() },  # header-only mouse filters
    @{ Name = 'CompositeGamepadPolicyTests'; Sources = @() },
    @{ Name = 'CrowdControlStartupTests'; Sources = @() },
    @{ Name = 'ControlServerWaitTests'; Sources = @() },
    @{ Name = 'CommandRouterTests';     Sources = @('CommandRouter.cpp', 'CommandCollisionDiagnostics.cpp', 'StallMonitor.cpp') },
    @{ Name = 'MainThreadInboxTests';   Sources = @('MainThreadInbox.cpp') },
    @{ Name = 'HudRegistryTests';       Sources = @('HudRegistry.cpp') },
    @{ Name = 'MenuRegistryTests';      Sources = @('MenuRegistry.cpp') },
    @{ Name = 'DrawRegistryTests';      Sources = @('DrawRegistry.cpp') },
    @{ Name = 'AudioInputTests';        Sources = @('AudioInput.cpp') },
    @{ Name = 'SettingsSchemaTests';    Sources = @('SettingsSchema.cpp') },
    @{ Name = 'SettingsStoreTests';     Sources = @('SettingsStore.cpp', 'SettingsSchema.cpp', 'KeyNames.cpp', 'ModContext.cpp') },
    @{ Name = 'SettingsManifestTests';  Sources = @('SettingsManifest.cpp', 'SettingsSchema.cpp', 'SettingsStore.cpp') },
    @{ Name = 'HeadlessHostTests';      Sources = @('ModRegistry.cpp', 'ModContext.cpp', 'SettingsStore.cpp', 'KeyNames.cpp', 'ResourceLedger.cpp', 'HookWatchdog.cpp', 'StallMonitor.cpp', 'CommandRouter.cpp', 'MainThreadInbox.cpp', 'CommandCollisionDiagnostics.cpp', 'HudRegistry.cpp', 'MenuRegistry.cpp', 'DrawRegistry.cpp', 'AudioInput.cpp', 'SettingsSchema.cpp') },
    @{ Name = 'FpsCounterReadoutTests'; Sources = @() },  # header-only timing and formatting logic
    @{ Name = 'MetronomeTests';         Sources = @('..\Mods\MetronomeSongClock.cpp', '..\Mods\MetronomeClickMixer.cpp', '..\Mods\MetronomeCountIn.cpp', '..\Mods\MetronomeWav.cpp') },  # host-agnostic metronome logic
    @{ Name = 'CacheFileTests';         Sources = @() },  # header-only cache file sections
    @{ Name = 'ShaderScanTests'; Sources = @() },
    @{ Name = 'TitleFadeBytesTests'; Sources = @() },
    @{ Name = 'GameVersionTests';       Sources = @('GameVersion.cpp') },
    @{ Name = 'ProxyLazyLoadTests';     Sources = @(); Dir = 'Win32' },  # Windows-only, kept out of the portable glob
    @{ Name = 'InstructionPatchTests'; Sources = @() },
    @{ Name = 'MemoryPatchTransactionTests'; Sources = @(); Dir = 'Win32' },
    @{ Name = 'ThreadExecutionPolicyTests'; Sources = @() },
    @{ Name = 'TrampolinePolicyTests'; Sources = @() },
    @{ Name = 'BootPatchBundlePolicyTests'; Sources = @() },
    @{ Name = 'ProfilePatchPolicyTests'; Sources = @() },
    @{ Name = 'LnpSitesTests';          Sources = @() },
    @{ Name = 'IniPatchTests';          Sources = @() },  # header-only DLL/IniPatch.hpp
    @{ Name = 'SongKeyPolicyTests';     Sources = @() },  # header-only DLL/SongKeyPolicy.hpp
    @{ Name = 'TuningLabelPolicyTests'; Sources = @() },  # header-only DLL/TuningLabelPolicy.hpp
    @{ Name = 'TuningPromptPolicyTests'; Sources = @() },  # header-only DLL/TuningPromptPolicy.hpp
    @{ Name = 'ScoreAttackSpeedPolicyTests'; Sources = @() },
    @{ Name = 'GameFolderPathTests';    Sources = @() },  # scans DLL sources for .ini names
    @{ Name = 'InputGainPolicyTests';   Sources = @() },  # header-only DLL/InputGainPolicy.hpp
    @{ Name = 'AudioOutputPolicyTests'; Sources = @() },  # header-only DLL/AudioOutputPolicy.hpp
    @{ Name = 'RsAsioInstalledTests'; Sources = @() },  # header-only DLL/RsAsioFiles.hpp
    @{ Name = 'ExtendedRangePolicyTests'; Sources = @() },  # header-only DLL/ExtendedRangePolicy.hpp
    @{ Name = 'CalibrationPolicyTests'; Sources = @() },
    @{ Name = 'InputTrimPolicyTests'; Sources = @() },
    @{ Name = 'InstrumentPolicyTests'; Sources = @() },
    @{ Name = 'EnumerationWatchPolicyTests'; Sources = @() },
    @{ Name = 'UpdateNoticeTests';      Sources = @() },  # header-only version compare and message text
    @{ Name = 'StateMachineTests';      Sources = @('ModRegistry.cpp', 'ResourceLedger.cpp', 'HookWatchdog.cpp', 'StallMonitor.cpp', 'CommandRouter.cpp', 'MainThreadInbox.cpp', 'CommandCollisionDiagnostics.cpp', 'HudRegistry.cpp', 'MenuRegistry.cpp', 'DrawRegistry.cpp', 'AudioInput.cpp', 'SettingsSchema.cpp') }
)

# Locate the MSVC developer environment (matches the DLL's v143 toolset).
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install Visual Studio with the 'Desktop development with C++' workload." }
$vsPath = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "No Visual Studio install with the C++ toolset found." }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

$failed = @()
foreach ($t in $Tests) {
    $name = $t.Name
    $exe  = Join-Path $OutDir "$name.exe"
    $testDir = if ($t.Dir) { Join-Path $TestsDir $t.Dir } else { $TestsDir }
    $srcs = @((Join-Path $testDir "$name.cpp")) +($t.Sources | ForEach-Object { Join-Path $Framework $_ })
    $srcArgs = ($srcs | ForEach-Object { "`"$_`"" }) -join ' '

    Write-Host "=== Building $name ===" -ForegroundColor Cyan
    # Keep intermediate objects in the output directory.
    # Under Windows PowerShell 5.1 with ErrorActionPreference=Stop, any line a native exe
    # writes to stderr is turned into a terminating error, but the tests deliberately log to
    # stderr (LOG_ERROR) when exercising fault paths, so keep Stop scoped to cmdlets only.
    # vcvars is silenced on both streams (>nul 2>nul): on some machines it emits a stray
    # "vswhere.exe is not recognized" to stderr while still setting up the toolset correctly.
    # cl runs as a separate `&&` command, so its diagnostics are unaffected; a genuine vcvars
    # failure still surfaces as a missing `cl` and a non-zero exit below.
    $build = "call `"$vcvars`" >nul 2>nul && cl /Fo:`"$OutDir/`" /nologo /std:c++20 /EHsc /W3 $srcArgs /Fe:`"$exe`""
    & { $ErrorActionPreference = 'Continue'; & cmd /c $build }
    if ($LASTEXITCODE -ne 0) { Write-Host "BUILD FAILED: $name" -ForegroundColor Red; $failed += "$name (build)"; continue }

    Write-Host "=== Running $name ===" -ForegroundColor Cyan
    & { $ErrorActionPreference = 'Continue'; & $exe }
    if ($LASTEXITCODE -ne 0) { Write-Host "TESTS FAILED: $name" -ForegroundColor Red; $failed += "$name (run)" }
}

Write-Host "=== Building and running CacheStoreTests (Win32) ===" -ForegroundColor Cyan
& { $ErrorActionPreference = 'Continue'; & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $TestsDir 'Win32\BuildCacheStoreTests.ps1') }
if ($LASTEXITCODE -ne 0) { Write-Host "TESTS FAILED: CacheStoreTests" -ForegroundColor Red; $failed += "CacheStoreTests" }

# Inline assembly tests require a separate Win32 build.
Write-Host "=== Building and running EnumerationPackageTests (Win32) ===" -ForegroundColor Cyan
& { $ErrorActionPreference = 'Continue'; & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $TestsDir 'Win32\BuildEnumerationTests.ps1') }
if ($LASTEXITCODE -ne 0) { Write-Host "TESTS FAILED: EnumerationPackageTests" -ForegroundColor Red; $failed += "EnumerationPackageTests" }

Write-Host ""
if ($failed.Count -gt 0) {
    Write-Host "FRAMEWORK TESTS FAILED: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}
& { $ErrorActionPreference = 'Continue'; & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $TestsDir 'Win32\BuildMemoryProtectionTests.ps1') }
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "ALL FRAMEWORK TESTS PASSED" -ForegroundColor Green
exit 0
