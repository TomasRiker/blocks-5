#!/bin/sh
# syntax.sh - compile every source of the game with mingw, without linking.
#
# The Windows build cannot be built under Linux, but mingw-w64 knows the Win32
# headers: with -fsyntax-only it finds everything a compiler can find at all -
# typos, wrong signatures, forgotten declarations. It is the only way to put a
# compiler over the Windows code from here, and it costs half a minute.
#
#     sh Tools/syntax.sh            all source files
#     sh Tools/syntax.sh engine.cpp only this one
#
# Output only on an error; exit code 1 as soon as one file does not go through.
# Two kinds of warning count as errors. One is a call this compiler settles
# although "ISO C++ says that these are ambiguous": MSVC refuses it. The other
# is an integer or a double handed to a float. MSVC reports that as C4244 at the project's level 3, this compiler only under
# -Wconversion, and it arrived one line per build as the files happened to
# recompile - an int vector's component given to a float vector's
# constructor every time. static_cast<Vec2f>(v) is the spelling that says it
# on purpose, static_cast<float>(n) for a single value.
#
# Three files are left out, and always have been: main.cpp, videorecorder.cpp
# and stackwalker.cpp. The last two are left out of the web build as well, see
# WebBuild/build.sh; main.cpp is compiled there. What mingw cannot parse in it
# is the __try/__except crash handler, and that sits behind
# "#if defined(_WIN32) && !defined(_DEBUG)" - true here, false under emcc.

set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
SRC="$ROOT/Blocks5/src"
LIBS="$ROOT/Blocks5/libs"

command -v i686-w64-mingw32-g++ >/dev/null 2>&1 || {
    echo "i686-w64-mingw32-g++ not found - no mingw-w64 installed."
    exit 2
}

# The game writes <Windows.h>, <Shlobj.h>, <al.h> and <alc.h>; mingw and
# OpenAL Soft file them under other names, and Linux is strict about case.
# Shellapi and VersionHelpers stand for spellings MSVC would take as well. A
# handful of forwarding headers in a throwaway directory are enough - nothing
# has to be checked in for it.
SHIM=$(mktemp -d)
trap 'rm -rf "$SHIM"' EXIT
for h in Windows:windows Shellapi:shellapi Shlobj:shlobj VersionHelpers:versionhelpers; do
    echo "#include <$(echo "$h" | cut -d: -f2).h>" > "$SHIM/$(echo "$h" | cut -d: -f1).h"
done
echo '#include <AL/al.h>'  > "$SHIM/al.h"
echo '#include <AL/alc.h>' > "$SHIM/alc.h"

INC="-I$SRC -I$SHIM
     -I$LIBS/sdl-1.2.15/include -I$LIBS/tinyxml-2.6.2
     -I$LIBS/libogg-1.3.2/include -I$LIBS/libvorbis-1.3.4/include
     -I$LIBS/stb -I$LIBS/openal-soft-1.25.2/include
     -I$LIBS/minih264 -I$LIBS/minimp4 -I$LIBS/shine/src/lib
     -I$LIBS/zlib-1.3.1 -I$LIBS/zlib-1.3.1/contrib/minizip
     -I$LIBS/sigslot -I$LIBS/mtrand-1.1"

# -Wconversion and no -Wall: the tree is ten years old and emits thousands of
# warnings under -Wall that were all there in 2015, so what is wanted here is
# errors - and, out of everything -Wconversion says, the one family above; the
# rest of its output is dropped. For a warning sweep: add -Wall -Wextra and
# compare the output against the same sweep before the change.
FLAGS="-fsyntax-only -std=c++14 -DTIXML_USE_STL -DDECLSPEC= -Wconversion"

if [ $# -gt 0 ]; then
    FILES=$*
else
    FILES=$(cd "$SRC" && ls *.cpp | grep -vE '^(main|videorecorder|stackwalker)\.cpp$')
fi

fail=0
n=0
for f in $FILES; do
    n=$((n + 1))
    out=$(cd "$SRC" && i686-w64-mingw32-g++ $FLAGS $INC "$f" 2>&1)
    rc=$?
    narrowed=$(echo "$out" | grep -E "conversion from '[^']*(char|short|int|long)[^']*' to 'float'" | grep -v 'long double')
    widened=$(echo "$out" | grep -E "conversion from 'double' to 'float'")
    ambiguous=$(echo "$out" | grep "ISO C++ says that these are ambiguous" | sort -u)
    if [ $rc -ne 0 ]; then
        # Once more with the warnings off, so that what is printed is the error.
        echo "### $f"
        (cd "$SRC" && i686-w64-mingw32-g++ $FLAGS -w $INC "$f" 2>&1)
        fail=1
    elif [ -n "$ambiguous" ]; then
        echo "### $f: an ambiguous call, which is an error in MSVC"
        echo "$ambiguous"
        fail=1
    elif [ -n "$narrowed" ]; then
        echo "### $f: an integer handed to a float, which MSVC reports as C4244"
        echo "$narrowed"
        fail=1
    elif [ -n "$widened" ]; then
        echo "### $f: a double handed to a float, which MSVC reports as C4244 too"
        echo "$widened"
        fail=1
    fi
done

if [ $fail -eq 0 ]; then
    if [ "$n" -eq 1 ]; then what="1 source file compiles"; else what="$n source files compile"; fi
    echo "$what without errors, with no ambiguous call and no integer handed to a float"
else
    echo "### ERROR ###"
fi
exit $fail
