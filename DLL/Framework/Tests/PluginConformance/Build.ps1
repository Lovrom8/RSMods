#!/usr/bin/env pwsh
# Rebuilds the committed conformance plugins in Binaries\, with MSVC and with clang-cl, both 32-bit. Run it only when
# the frozen v1 ABI is meant to change: the point of the binaries is that later hosts load them as they are.
# Needs the Visual Studio C++ toolset and its "C++ Clang tools for Windows" component. For a new plugin, -Plugin builds
# only that one, and -MsvcOnly leaves clang-cl out until a machine that has it builds the rest. BuiltWith.txt names the
# compilers of the last build with both.
param (
    [string[]]$Plugin = @('ConformancePlugin.c', 'ConformanceFuture.c', 'ConformanceGame.c', 'ConformanceSdk.cpp'),
    [switch]$MsvcOnly
)
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "No Visual Studio install with the C++ toolset found." }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars32.bat'
$clang = Join-Path $vsPath 'VC\Tools\Llvm\x64\bin\clang-cl.exe'
if (-not $MsvcOnly -and -not (Test-Path $clang)) { throw "clang-cl not found at $clang; add the C++ Clang tools component." }

$binaries = Join-Path $PSScriptRoot 'Binaries'
$scratch = Join-Path $PSScriptRoot '..\bin\PluginConformance\objects'
New-Item -ItemType Directory -Force -Path $scratch | Out-Null

# /MT keeps each plugin free of runtime DLLs, and /Brepro makes a rebuild with the same toolset byte-identical.
$common = '/nologo /W4 /WX /O1 /MT /LD /Brepro'
$languages = @{ '.c' = '/std:c11'; '.cpp' = '/std:c++20 /EHsc' }
$compilers = @(@{ Folder = 'msvc'; Command = 'cl' })
if (-not $MsvcOnly) {
    $compilers += @{ Folder = 'clang'; Command = "`"$clang`" -m32" }
}

# The toolset the DLL itself is built with.
$commands = @("call `"$vcvars`" -vcvars_ver=14.44 >nul 2>nul")
foreach ($compiler in $compilers) {
    $out = Join-Path $binaries $compiler.Folder
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    foreach ($source in $Plugin) {
        $name = [IO.Path]::GetFileNameWithoutExtension($source)
        $language = $languages[[IO.Path]::GetExtension($source)]
        $path = Join-Path $PSScriptRoot $source
        $commands += "$($compiler.Command) $common $language `"$path`" /Fo:`"$scratch/`" /Fe:`"$out\$name.dll`" /link /Brepro /NOIMPLIB /NOEXP"
    }
}
if (-not $MsvcOnly) {
    $commands += "cl 2>&1 | findstr /b Microsoft > `"$binaries\BuiltWith.txt`""
    $commands += "`"$clang`" --version | findstr version >> `"$binaries\BuiltWith.txt`""
}

& { $ErrorActionPreference = 'Continue'; & cmd /c ($commands -join ' && ') }
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# cl and clang-cl end their version lines differently; rewriting the file gives it one line ending.
$builtWith = Join-Path $binaries 'BuiltWith.txt'
Set-Content $builtWith (Get-Content $builtWith)
Get-ChildItem $binaries -Recurse -Filter *.dll | ForEach-Object { "{0}  {1}" -f (Get-FileHash $_.FullName).Hash, $_.FullName }
