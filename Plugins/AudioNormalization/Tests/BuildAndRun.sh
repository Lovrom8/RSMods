#!/bin/sh
# Builds the plugin together with RSMods' real plugin host and runs its tests, with g++ or clang++ (CXX picks one).
# It needs no Windows and no game: SimulatedGame.cpp stands in for it. OUT picks another output folder, so that builds with
# different CXXFLAGS, such as -fsanitize=thread, can run side by side.

set -eu

tests="$(cd "$(dirname "$0")" && pwd)"
src="$(dirname "$tests")/src"
repo="$(cd "$tests/../../.." && pwd)"
dll="$repo/DLL"
host="$dll/Framework/Tests/UnitTests"
gtest="$repo/Deps/googletest/googletest"
out="${OUT:-$tests/bin}"
mkdir -p "$out"
rm -f "${out:?}"/*.o

CXX="${CXX:-c++}"
CXXFLAGS="-std=c++20 -O2 -pthread ${CXXFLAGS:-}"
export CXX CXXFLAGS dll src host gtest out

printf '%s\0' "$gtest/src/gtest-all.cc" "$host/Main.cpp" "$dll"/Framework/*.cpp "$src"/*.cpp "$tests"/*.cpp \
    "$dll/Lib/ImGUI/imgui.cpp" "$dll/Lib/ImGUI/imgui_draw.cpp" "$dll/Lib/ImGUI/imgui_tables.cpp" "$dll/Lib/ImGUI/imgui_widgets.cpp" \
    | xargs -0 -n 1 -P "$(getconf _NPROCESSORS_ONLN)" sh -c '
        case "$1" in */Tests/*) pch="-include $host/Pch.h" ;; *) pch="" ;; esac
        $CXX $CXXFLAGS $pch -isystem "$dll/Lib/ImGUI" -Wno-unknown-warning-option -Wno-nontrivial-memcall -I"$src" -I"$dll" -I"$dll/Plugin/include" -I"$host" -I"$gtest/include" -I"$gtest" \
            -c "$1" -o "$out/$(basename "$1").o"
    ' sh

$CXX $CXXFLAGS "$out"/*.o -o "$out/Tests"
"$out/Tests" "$@"
