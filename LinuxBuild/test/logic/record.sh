#!/bin/bash
# record.sh - writes down what the released 1.1.2 does in these levels: runs
# its blocks5.exe in Wine with record.cpp inside, a few seconds for all of them.
#
#   LinuxBuild/test/logic/record.sh                 all again, git diff then shows nothing
#   LinuxBuild/test/logic/record.sh shots 300       shots.xml for 300 ticks, into shots.txt
#
# On top of what the tests need, on Debian or Ubuntu:
#
#   sudo dpkg --add-architecture i386 && sudo apt-get update
#   sudo apt-get install wine32:i386 g++-mingw-w64-i686 innoextract curl xvfb
#
# The setup is fetched once, from the author's site, and stays in B5_OLD.
set -eu
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
B5_OLD="${B5_OLD:-$HOME/.cache/blocks5-1.1.2}"
SETUP="$B5_OLD/setup.exe"
GAME="$B5_OLD/app"

mkdir -p "$B5_OLD"
[ -f "$SETUP" ] || curl -fL -o "$SETUP" https://www.david-scherfgen.de/downloads/blocks-5-1.1.2-setup.exe
# record.cpp holds addresses in this one program, and in any other they are noise.
echo "01b1f8f93bcff5afd52e324b2d8e9abab47270aae27751a356acb72e439c959e  $SETUP" | sha256sum -c --quiet
[ -f "$GAME/blocks5.exe" ] || innoextract -s -d "$B5_OLD" "$SETUP"

# Both libraries in one file, each half unused under the other's name.
i686-w64-mingw32-g++ -O2 -Wall -shared -static -Wl,--add-stdcall-alias -o "$GAME/wininet.dll" "$HERE/record.cpp"
cp "$GAME/wininet.dll" "$GAME/OpenAL32.dll"

LEVELS=("${1:-}")
[ $# -gt 0 ] || { LEVELS=(); for f in "$HERE"/*.xml; do LEVELS+=("$(basename "$f" .xml)"); done; }
for level in "${LEVELS[@]}"; do
	printf '%s\nZ:%s.xml\nZ:%s.keys\nZ:%s.txt\n' "${2:-$(tail -n 1 "$HERE/$level.txt" | cut -d: -f1)}" \
	       "$HERE/$level" "$HERE/$level" "$HERE/$level"
done > "$B5_OLD/list"

cd "$GAME"
export WINEPREFIX="$B5_OLD/wine" WINEARCH=win32 WINEDEBUG=-all LIBGL_ALWAYS_SOFTWARE=1
export WINEDLLOVERRIDES="mscoree,mshtml=;wininet,openal32=n;msvcr120,msvcp120=b"
B5_RECORD="Z:$B5_OLD/list" timeout 300 xvfb-run -a -s "-screen 0 800x600x24" wine blocks5.exe -windowed > "$B5_OLD/log" 2>&1 ||
	{ tail -n 5 "$B5_OLD/log"; echo "FAILED, all of it in $B5_OLD/log"; exit 1; }
echo "recorded: ${LEVELS[*]}"
