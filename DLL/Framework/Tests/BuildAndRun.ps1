#!/usr/bin/env pwsh
# Builds and runs the framework unit tests: UnitTests\UnitTests.vcxproj (Google Test), Release|Win32.
#
# Run locally:   pwsh DLL/Framework/Tests/BuildAndRun.ps1 [-DumpManifest [-ManifestPath <file>] | -VerifyManifest] [-DllPath <file>]
# CI entrypoint: .github/workflows/windows.yml (the "Test mod framework" step).
#
# Exits non-zero if the tests fail to build or any test fails.

param (
    [switch]$DumpManifest,
    [switch]$VerifyManifest,
    # Where -DumpManifest writes. A build with external mods ships its own manifest next to the GUI exe.
    [string]$ManifestPath,
    # The DLL both manifest switches read. Without it they take the newest one found, which may be from an older build.
    [string]$DllPath
)

$ErrorActionPreference = 'Stop'

# Google Test reads these, so an inherited filter or shard would skip tests and still pass.
Remove-Item Env:GTEST_*, Env:TESTBRIDGE_TEST_ONLY -ErrorAction SilentlyContinue

$TestsDir  = $PSScriptRoot

if ($PSBoundParameters.ContainsKey('DllPath')) {
    if (-not ($DumpManifest -or $VerifyManifest)) { throw '-DllPath needs -DumpManifest or -VerifyManifest.' }
    if (-not $DllPath -or -not (Test-Path -LiteralPath $DllPath -PathType Leaf)) { throw "-DllPath '$DllPath' does not exist." }
}
$candidateDlls = @(
    (Join-Path $TestsDir '..\..\Installer\Resources\xinput1_3.dll'),
    (Join-Path $TestsDir '..\..\..\Installer\Resources\xinput1_3.dll'),
    (Join-Path $TestsDir '..\..\Release\xinput1_3.dll')
)
$dll = $candidateDlls | Where-Object { Test-Path $_ } | Sort-Object { (Get-Item $_).LastWriteTimeUtc } -Descending | Select-Object -First 1
if ($DllPath) { $dll = $DllPath }
if ($dll) { $dll = (Resolve-Path -LiteralPath $dll).ProviderPath }
if ($dll -and ($DumpManifest -or $VerifyManifest)) {
    $how = if ($DllPath) { 'from -DllPath' } else { 'the newest found; pass -DllPath to choose' }
    Write-Host "Reading $dll, built $((Get-Item -LiteralPath $dll).LastWriteTime) ($how)"
}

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
    if ($dll) {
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
    if ($dll) {
        Stop-IfExternalMods
        $manifestPath = (Resolve-Path (Join-Path $TestsDir '..\..\..\mods.manifest.json')).Path
        $tempPath = [System.IO.Path]::GetTempFileName()
        try {
            Write-Host "=== Verifying mods.manifest.json currency ===" -ForegroundColor Cyan
            & cmd /c "C:\Windows\SysWOW64\rundll32.exe `"$dll`",DumpManifest `"$tempPath`""
            $committed = (Get-Content $manifestPath -Raw).Trim() -replace "`r`n", "`n"
            $dumped = (Get-Content $tempPath -Raw).Trim() -replace "`r`n", "`n"
            if ($committed -cne $dumped) {
                Write-Host "ERROR: mods.manifest.json is out of date with DLL declarations!" -ForegroundColor Red
                Write-Host "Run 'powershell DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest -DllPath `"$dll`"' to sync the committed manifest." -ForegroundColor Yellow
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

# Locate MSBuild (matches the DLL's v143 toolset).
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install Visual Studio with the 'Desktop development with C++' workload." }
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw "No Visual Studio install with MSBuild and the C++ toolset found." }

$project = Join-Path $TestsDir 'UnitTests\UnitTests.vcxproj'
$exe     = Join-Path $TestsDir 'UnitTests\bin\Win32\Release\UnitTests.exe'

# Under Windows PowerShell 5.1 with ErrorActionPreference=Stop, any line a native exe writes to stderr
# becomes a terminating error, but the tests deliberately log to stderr when exercising fault paths.
Write-Host "=== Building UnitTests (Release|Win32) ===" -ForegroundColor Cyan
& { $ErrorActionPreference = 'Continue'; & $msbuild $project /m /nologo /v:minimal /p:Configuration=Release /p:Platform=Win32 }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FRAMEWORK TESTS FAILED: build" -ForegroundColor Red
    exit 1
}

Write-Host "=== Running UnitTests ===" -ForegroundColor Cyan
& { $ErrorActionPreference = 'Continue'; & $exe }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FRAMEWORK TESTS FAILED" -ForegroundColor Red
    exit 1
}
Write-Host "ALL FRAMEWORK TESTS PASSED" -ForegroundColor Green
exit 0
