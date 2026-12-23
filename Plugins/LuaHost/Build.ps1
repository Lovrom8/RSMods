<#
.SYNOPSIS
    Builds LuaHost.dll (32-bit) into out\LuaHost with the example scripts, and packs it when -RSModsDll is given.
.PARAMETER RSModsDll
    An xinput1_3.dll built from this checkout, for Build\Pack-Plugin.ps1.
.PARAMETER VcVars
    vcvars32.bat, when vswhere doesn't find Visual Studio.
.PARAMETER Test
    Also builds the tests as a 32-bit program and runs them.
#>
param ([string]$RSModsDll, [string]$VcVars, [switch]$Test)

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$RSMods = (Resolve-Path "$here\..\..").Path
if (-not $VcVars) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VcVars = Join-Path (& $vswhere -latest -products * -property installationPath) 'VC\Auxiliary\Build\vcvars32.bat'
}

$plugin = "$here\out\LuaHost"
$include = "/I`"$here\lua`" /I`"$here\src`" /I`"$RSMods\DLL`" /I`"$RSMods\DLL\Plugin\include`""
# Lua as C++ (/TP), so its errors unwind like exceptions. /MT needs no runtime DLLs.
$common = "/nologo /std:c++20 /EHsc /utf-8 /MT /O2 /MP2 /DNOMINMAX $include"

function Invoke-Cl([string]$objects, [string]$arguments) {
    New-Item -ItemType Directory -Force $objects | Out-Null
    & { $ErrorActionPreference = 'Continue'; cmd /c "call `"$VcVars`" >nul 2>nul && cl $common /Fo`"$objects/`" $arguments" 2>&1 | ForEach-Object { "$_" } }
    if ($LASTEXITCODE -ne 0) { throw "The build failed in $objects" }
}

New-Item -ItemType Directory -Force "$plugin\scripts" | Out-Null
Copy-Item "$here\scripts\*.lua" "$plugin\scripts"
Copy-Item "$here\lua\LICENSE.txt" "$plugin\Lua-LICENSE.txt"
Invoke-Cl "$here\out\lua" "/c /TP /w `"$here\lua\*.c`""
Invoke-Cl "$here\out\plugin" "/W4 /WX /LD `"$here\src\*.cpp`" `"$here\out\lua\*.obj`" /Fe`"$plugin\LuaHost.dll`" /link /NOIMPLIB /NOEXP"

if ($Test) {
    Invoke-Cl "$here\out\tests" ("`"$here\src\Script.cpp`" `"$here\src\SavedData.cpp`" `"$here\src\LuaMod.cpp`" `"$here\src\Plugin.cpp`" `"$here\tests\Tests.cpp`" " +
        "`"$RSMods\DLL\Framework\*.cpp`" `"$here\out\lua\*.obj`" /Fe`"$here\out\tests.exe`" /link /NOIMPLIB /NOEXP")
    & "$here\out\tests.exe" "$here\scripts"
    if ($LASTEXITCODE -ne 0) { throw 'The tests failed' }
}

if ($RSModsDll) {
    & "$RSMods\Build\Pack-Plugin.ps1" -Dll "$plugin\LuaHost.dll" -RSMods $RSModsDll
}
