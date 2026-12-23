#!/bin/sh
# Builds and runs the framework unit tests (UnitTests/) with g++ or clang++, proving the core builds without MSVC or
# Windows. BuildAndRun.ps1 is the MSVC counterpart. Needs a C++20 compiler with std::format (g++ 13, Xcode 15).
# Cases guarded by _WIN32 or _M_IX86 compile out here.
#
# Run locally:   sh DLL/Framework/Tests/BuildAndRun.sh     (CXX=clang++ picks the compiler)

set -u

tests="$(cd "$(dirname "$0")" && pwd)"
unit="$tests/UnitTests"
framework="$(dirname "$tests")"
dll="$(dirname "$framework")"
gtest="$(dirname "$dll")/Deps/googletest/googletest"
out="$unit/bin/portable"
mkdir -p "$out/obj"
rm -f "$out"/obj/*.o "$out/UnitTests"

CXX="${CXX:-c++}"
CXXFLAGS="-std=c++20 -pthread ${CXXFLAGS:-}"
export CXX CXXFLAGS dll gtest unit out

jobs="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"

# The same sources as GTest.vcxproj, FrameworkLib.vcxproj and UnitTests.vcxproj. Test sources get Pch.h forced in,
# as MSVC's /FI does; the library sources don't.
compile() {
    printf '%s\0' "$@" | xargs -0 -n 1 -P "$jobs" sh -c '
        src="$1"
        dir="$(basename "$(dirname "$src")")"
        obj="$out/obj/$dir-$(basename "$src" | sed "s/\.[a-z]*$//").o"
        pch=""
        case "$dir" in UnitTests|Cases) pch=1 ;; esac
        echo "$(basename "$src")"
        $CXX $CXXFLAGS -I"$dll" -I"$gtest/include" -I"$gtest" ${pch:+-include "$unit/Pch.h"} -c "$src" -o "$obj" \
            || { echo "BUILD FAILED: $src"; exit 1; }
    ' sh
}

echo "=== Building the unit tests with $CXX ==="
if ! compile "$gtest/src/gtest-all.cc" "$framework"/*.cpp \
    "$dll/Mods/MetronomeSongClock.cpp" "$dll/Mods/MetronomeClickMixer.cpp" \
    "$dll/Mods/MetronomeCountIn.cpp" "$dll/Mods/MetronomeWav.cpp" "$dll/Mods/CollectColors.cpp" \
    "$unit/Main.cpp" "$unit"/Cases/*.cpp; then
    echo "FRAMEWORK TESTS FAILED: build"
    exit 1
fi

# The plugin headers have to build as C, and a Win32 compile checks every struct offset plugins rely on.
layout="$dll/Plugin/Tests/AbiLayoutTests.c"
echo "=== Building the plugin ABI layout check as C ==="
if ! ${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsyntax-only "$layout"; then
    echo "FRAMEWORK TESTS FAILED: plugin ABI layout (C)"
    exit 1
fi
if command -v clang >/dev/null 2>&1; then
    if ! clang -target i686-pc-windows-msvc -ffreestanding -std=c11 -fsyntax-only "$layout"; then
        echo "FRAMEWORK TESTS FAILED: plugin ABI layout (Win32)"
        exit 1
    fi
else
    echo "  Win32 offsets not checked: no clang"
fi

if ! $CXX $CXXFLAGS "$out"/obj/*.o -o "$out/UnitTests"; then
    echo "FRAMEWORK TESTS FAILED: link"
    exit 1
fi

echo "=== Running the unit tests ==="
if ! "$out/UnitTests"; then
    echo "FRAMEWORK TESTS FAILED"
    exit 1
fi
echo "ALL FRAMEWORK TESTS PASSED"
