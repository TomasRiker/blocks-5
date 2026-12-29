#!/bin/bash
# package.sh - whether the Zip of LinuxBuild/package.sh runs on other
# distributions.
#
#   LinuxBuild/test/package.sh ZIP IMAGE...
#
# for example with almalinux:8, the oldest C library it is made for, and
# archlinux:latest, about the newest there is. Each IMAGE is a container that
# gets what every desktop has, an X server and OpenGL, but neither SDL nor
# OpenAL. In it the game has to find its libraries and its files, draw its menu,
# and quit. There is no graphics card and no sound output, so this says nothing
# about either.
#
# It is the game as it ships, without the test hooks, so F11 has to do: the
# screenshots land in $B5_SHOTS (default /tmp/blocks5-package). Needs Docker,
# and takes $B5_DOCKER_ARGS as LinuxBuild/package.sh does.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ "${1:-}" != --in-container ]; then
    [ $# -ge 2 ] || { sed -n '2,/^set/{/^set/d;s/^# \{0,1\}//;p}' "$0"; exit 2; }
    zip="$(realpath "$1")"; shift
    shots="${B5_SHOTS:-/tmp/blocks5-package}"; mkdir -p "$shots"; shots="$(realpath "$shots")"
    failed=""
    for image in "$@"; do
        echo "=== $image"
        # shellcheck disable=SC2086
        docker run --rm ${B5_DOCKER_ARGS:-} -e SHOT="${image//[:\/]/-}.png" -v "$HERE/package.sh:/package.sh:ro" \
            -v "$zip:/blocks5.zip:ro" -v "$shots:/shots" "$image" bash /package.sh --in-container || failed="$failed $image"
    done
    [ -z "$failed" ] && echo "### OK ###" || { echo "### FAILED:$failed ###"; exit 1; }
    exit 0
fi

# --- in the container ---------------------------------------------------------

problems=0
ok()   { echo "  . $*"; }
note() { echo "  ! $*"; problems=$((problems + 1)); }

# xdotool and unzip are the test's own, the rest is what a desktop has.
install() {
    if command -v apt-get; then
        apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends unzip xvfb xdotool \
            libgl1 libgl1-mesa-dri libx11-6 libxext6 libxcursor1 libxi6 libxrandr2 libxss1 libxfixes3 libstdc++6
    elif command -v dnf; then
        # RHEL and its rebuilds have xdotool in EPEL alone.
        grep -q '^ID_LIKE=.*rhel' /etc/os-release && dnf install -y epel-release
        dnf install -y --setopt=install_weak_deps=False unzip xorg-x11-server-Xvfb xdotool \
            mesa-libGL mesa-dri-drivers libX11 libXext libXcursor libXi libXrandr libXScrnSaver libXfixes libstdc++ procps-ng
    elif command -v pacman; then
        pacman -Syu --noconfirm unzip xorg-server-xvfb xdotool \
            mesa libglvnd libx11 libxext libxcursor libxi libxrandr libxss libxfixes
    else
        zypper --non-interactive install --no-recommends unzip xorg-x11-server-Xvfb xdotool \
            Mesa-dri Mesa-libGL1 libX11-6 libXext6 libXcursor1 libXi6 libXrandr2 libXss1 libXfixes3 libstdc++6
    fi
}
install >/tmp/install.log 2>&1 || { tail -20 /tmp/install.log; echo "  ! the packages could not be installed"; exit 1; }
echo "  $(. /etc/os-release; echo "$PRETTY_NAME"), $(ldd --version 2>&1 | head -1)"

ldconfig -p | grep -E 'libSDL|libopenal' && note "the system has these libraries itself, so this proves less"

# A folder with a space, and not the one the game is started in.
mkdir "/opt/my games" && unzip -q /blocks5.zip -d "/opt/my games" || exit 1
folder="$(echo "/opt/my games/"*)"
[ -x "$folder/blocks5" ] && ok "$(basename "$folder")/blocks5 can be started" || note "$folder/blocks5 cannot be started"

for file in blocks5 pwencrypt lib/libSDL-1.2.so.0 lib/libSDL2-2.0.so.0 lib/libopenal.so.1; do
    missing="$(ldd "$folder/$file" 2>&1 | grep -E 'not found|not a dynamic')"
    [ -z "$missing" ] && ok "$file finds its libraries" || note "$file: $missing"
done

export HOME=/tmp/home DISPLAY=:99 LC_ALL=C ALSOFT_DRIVERS=null
own="$HOME/.local/share/blocks5"
mkdir -p "$HOME"
Xvfb :99 -screen 0 1280x1024x24 >/tmp/xvfb.log 2>&1 &
for _ in $(seq 40); do xdotool getdisplaygeometry >/dev/null 2>&1 && break; sleep 0.25; done

cd /
"$folder/blocks5" -windowed -nosplash >/tmp/run.log 2>&1 &
game=$!
window=""
for _ in $(seq 60); do
    kill -0 $game 2>/dev/null || break
    window="$(xdotool search --name "Blocks 5" 2>/dev/null | head -1)"
    [ -n "$window" ] && break
    sleep 0.5
done
if [ -z "$window" ]; then
    note "no window"; tail -20 /tmp/run.log; exit 1
fi

# Held for a few ticks of the game, as harness.sh does it.
press() { xdotool keydown "$1"; sleep 0.06; xdotool keyup "$1"; sleep "${2:-1}"; }
xdotool mousemove 640 700
# The menu is there once it takes no more than a second for a second picture of
# it: while the game still loads, F11 is not listened to.
picture=""
for _ in $(seq 30); do
    kill -0 $game 2>/dev/null || break
    press F11 2
    picture="$(ls -S "$own"/screenshots/*.png 2>/dev/null | head -1)"
    [ -n "$picture" ] && [ "$(stat -c %s "$picture")" -gt 100000 ] && break
done
if [ -n "$picture" ]; then
    size="$(stat -c %s "$picture")"
    cp "$picture" "/shots/$SHOT"; chmod a+rw "/shots/$SHOT"
    # A black or an empty one takes a few kilobytes.
    [ "$size" -gt 100000 ] && ok "it draws its menu ($SHOT, $size bytes)" || note "its picture is nearly empty: $size bytes"
else
    note "F11 took no screenshot"
fi

# A first start asks about the CRT filter, and Escape does not quit before that
# has its answer: "No, thanks", whose middle is at 452, 309 of the 640x480.
eval "$(xdotool getwindowgeometry --shell "$window")"
xdotool mousemove $((X + WIDTH * 452 / 640)) $((Y + HEIGHT * 309 / 480))
sleep 0.5; xdotool mousedown 1; sleep 0.06; xdotool mouseup 1; sleep 2
press Escape
for _ in $(seq 40); do kill -0 $game 2>/dev/null || break; sleep 0.5; done
if kill -0 $game 2>/dev/null; then
    note "Escape does not quit it"
else
    wait $game; code=$?
    [ $code = 0 ] && ok "it quits" || note "it ended with code $code"
fi
for sub in levels levels/campaigns levels/skins screenshots videos; do
    [ -s "$own/$sub/readme.txt" ] || note "$sub in the user directory has no readme.txt"
    [ ! -e "$folder/$sub/readme.txt" ] || note "$sub beside the game has a readme.txt"
done
grep -E "ERROR|FATAL" "$own/log.txt" && note "its log has errors"
[ $problems = 0 ] || { echo "--- log.txt"; tail -40 "$own/log.txt"; }
exit $((problems > 0))
