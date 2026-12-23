#!/bin/sh
# Builds the script host with RSMods' own plugin host and runs the tests.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
rsmods="$(cd "$here/../.." && pwd)"
out="$here/${OUT:-build}"
mkdir -p "$out"
export rsmods here out
flags="-std=c++20 -O1 -g -pthread ${CXXFLAGS:-}"
export flags

# Lua is compiled as C++, as in the plugin.
printf '%s\0' "$here"/lua/*.c "$here"/src/Script.cpp "$here"/src/SavedData.cpp "$here"/src/LuaMod.cpp "$here"/src/Plugin.cpp "$here"/tests/Tests.cpp \
    "$rsmods"/DLL/Framework/*.cpp | xargs -0 -n 1 -P "$(getconf _NPROCESSORS_ONLN)" sh -c '
    warn="-Wall -Wextra"
    case "$1" in */lua/*|*/Framework/*) warn="-w" ;; esac
    c++ $flags $warn -x c++ -I"$here/lua" -I"$here/src" -I"$rsmods/DLL" -I"$rsmods/DLL/Plugin/include" -c "$1" \
        -o "$out/$(basename "$1").o"' sh
c++ $flags "$out"/*.o -o "$out/tests"
"$out/tests" "$here/scripts"
