#!/bin/bash
# package.sh - the Zip for Linux: the game with the libraries it brings along.
#
#   Blocks5/pack.sh && LinuxBuild/package.sh [DIRECTORY]
#
# leaves blocks-5-<version>-linux.zip in DIRECTORY, by default
# LinuxBuild/build-package. It needs Docker, and the archives of pack.sh.
# $B5_DOCKER_ARGS go to docker run, for a network with a proxy for example.
# With B5_HOOKS=1 a build-test/ lies beside the Zip: the same game with the test
# hooks, and its libraries, for the tests in LinuxBuild/test.
#
# A program runs on every Linux whose C library is as new as the one it was
# linked with, and on no older one. So this does not build on the machine it is
# started on but in a container of an old system with a new compiler:
# manylinux_2_28, which the Python project maintains for the same purpose. It
# has the glibc 2.28 of August 2018.
#
# In lib/ come the libraries that a desktop does not have by itself or has in
# another version: sdl12-compat, SDL 2 under it, and the OpenAL Soft of the
# Windows build. The rest is any desktop's own: OpenGL belongs to the graphics
# driver, and SDL and OpenAL Soft open the libraries for X11, Wayland, ALSA and
# PulseAudio only at runtime, where they are there.
set -eu
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$HERE")"

IMAGE=quay.io/pypa/manylinux_2_28_x86_64:2026.12.26-1

if [ "${1:-}" != --in-container ]; then
    out="${1:-$HERE/build-package}"
    command -v docker >/dev/null 2>&1 || { echo "docker is missing."; exit 2; }
    for f in data.zip levels/campaigns/blocks.zip levels/skins/blocks_01.zip; do
        [ -f "$ROOT/Blocks5/$f" ] || { echo "$f is missing - run Blocks5/pack.sh first."; exit 2; }
    done
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    # The tree read-only, so that a container running as root leaves nothing of
    # its own in it.
    # shellcheck disable=SC2086
    exec docker run --rm ${B5_DOCKER_ARGS:-} -e OWNER="$(id -u):$(id -g)" -e B5_HOOKS="${B5_HOOKS:-}" \
        -v "$ROOT:/blocks-5:ro" -v "$out:/out" "$IMAGE" /blocks-5/LinuxBuild/package.sh --in-container
fi

# --- in the container ---------------------------------------------------------

# Their headers alone matter here: what is found is what SDL and OpenAL Soft
# can use later. PipeWire is missing because this system's is too old for
# OpenAL Soft, which reaches it through its PulseAudio side instead.
echo "### the system's packages ###"
dnf install -y -q --setopt=install_weak_deps=False \
    libX11-devel libXext-devel libXcursor-devel libXi-devel libXrandr-devel \
    libXfixes-devel libXScrnSaver-devel wayland-devel wayland-protocols-devel \
    libxkbcommon-devel mesa-libGL-devel mesa-libEGL-devel mesa-libGLU-devel \
    alsa-lib-devel pulseaudio-libs-devel dbus-devel systemd-devel ninja-build zip >/dev/null

PREFIX=/opt/blocks5
export PATH="$PREFIX/bin:$PATH"

# $1=repository $2=tag $3=its commit, since a tag can be moved. The rest goes
# to CMake. $ORIGIN is the folder the library itself lies in. Without
# --as-needed OpenAL Soft asks for a libatomic.so.1 that it has no use for and
# that not every desktop has.
library() {
    local name; name="$(basename "$1")"
    echo "### $name $2 ###"
    git -c advice.detachedHead=false clone -q --depth 1 -b "$2" "https://github.com/$1" "/tmp/$name"
    [ "$(git -C "/tmp/$name" rev-parse HEAD)" = "$3" ] || { echo "$1 $2 is not $3."; exit 1; }
    cmake -G Ninja -S "/tmp/$name" -B "/tmp/$name-build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DCMAKE_INSTALL_RPATH='$ORIGIN' -DCMAKE_SHARED_LINKER_FLAGS=-Wl,--as-needed "${@:4}" >"/tmp/$name.log" 2>&1 &&
    ninja -C "/tmp/$name-build" install >>"/tmp/$name.log" 2>&1 || { tail -40 "/tmp/$name.log"; exit 1; }
}
library libsdl-org/SDL release-2.32.10 5d249570393f7a37e037abf22cd6012a4cc56a71 \
    -DSDL_STATIC=OFF -DSDL_TEST=OFF
library libsdl-org/sdl12-compat release-1.2.78 07043bdcfd0d16ea8f14fe2a375089d00566a5e9 \
    -DSDL12TESTS=OFF
# The version of the headers in Blocks5/libs, as the DLL of the Windows build.
library kcat/openal-soft 1.25.2 b2c48f7718ef3fcf67921a8b6534c4914e328970 \
    -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_INSTALL_CONFIG=OFF \
    -DALSOFT_REQUIRE_PULSEAUDIO=ON -DALSOFT_REQUIRE_ALSA=ON

echo "### the game ###"
# In a copy, as build.sh writes beside itself.
mkdir /tmp/tree
tar -c -C /blocks-5 --exclude=LinuxBuild/build --exclude='LinuxBuild/build-*' \
    Blocks5 LinuxBuild PWEncrypt LICENSE.txt | tar -x -C /tmp/tree
cd /tmp/tree
LDFLAGS='-Wl,-rpath,$ORIGIN/lib' LinuxBuild/build.sh
g++ -O2 PWEncrypt/main.cpp -o pwencrypt

# What Blocks5/stage.bat puts into the Windows Zip, less what is for Windows
# alone.
version="$(sed -n 's/.*p_localVersion = "\([^"]*\)".*/\1/p' Blocks5/src/main.cpp)"
name="blocks-5-$version-linux"
stage="/tmp/stage/$name"
mkdir -p "$stage/lib" "$stage/licenses" "$stage/levels/campaigns" "$stage/levels/skins" "$stage/screenshots" "$stage/videos"
cp LinuxBuild/build/blocks5 pwencrypt LICENSE.txt "$stage"
cd Blocks5
cp data.zip readme-*.txt changelog-*.txt legal-*.html "$stage"
cp levels/example01.xml levels/example02.xml levels/readme.txt "$stage/levels"
cp levels/campaigns/blocks.zip levels/campaigns/readme.txt "$stage/levels/campaigns"
cp levels/skins/blocks_0[1-4].zip levels/skins/space.zip levels/skins/readme.txt "$stage/levels/skins"
cp screenshots/readme.txt "$stage/screenshots"
cp videos/readme.txt "$stage/videos"
cp licenses/bsd.txt "$stage/licenses"
cp libs/shine/COPYING "$stage/licenses/shine.txt"
cp /tmp/SDL/LICENSE.txt "$stage/licenses/SDL 2.txt"
cp /tmp/sdl12-compat/LICENSE.txt "$stage/licenses/sdl12-compat.txt"
cat libs/openal-soft-1.25.2/COPYING /tmp/openal-soft/BSD-3Clause /tmp/openal-soft/LICENSE-pffft > "$stage/licenses/OpenAL Soft.txt"
# Under the names they are looked for by, which are links to the files.
for f in libSDL-1.2.so.0 libSDL2-2.0.so.0 libopenal.so.1; do cp -L "$PREFIX/lib/$f" "$stage/lib"; done
chmod -R u=rwX,go=rX "$stage"

# A library beyond these would be missing on some desktop, and the game would
# not start there.
needed="$(objdump -p "$stage/blocks5" "$stage/pwencrypt" "$stage"/lib/* | awk '/NEEDED/ {print $2}' | sort -u)"
unexpected="$(echo "$needed" | grep -vxE 'lib(SDL-1\.2|openal|GL|X11|stdc\+\+|gcc_s|c|m|dl|rt|pthread)\.so\.[0-9]+|ld-linux-x86-64\.so\.2' || true)"
[ -z "$unexpected" ] || { echo "Needed from the system, but not on every one:"; echo "$unexpected"; exit 1; }

rm -f "/out/$name.zip"
( cd /tmp/stage && zip -q -9 -r -X "/out/$name.zip" "$name" )
chown "$OWNER" "/out/$name.zip"

if [ -n "$B5_HOOKS" ]; then
    cd /tmp/tree
    LDFLAGS='-Wl,-rpath,$ORIGIN/lib' LinuxBuild/build.sh hooks
    rm -rf /out/build-test
    mkdir /out/build-test
    cp LinuxBuild/build-test/blocks5 /out/build-test
    cp -r "$stage/lib" /out/build-test
    chown -R "$OWNER" /out/build-test
fi
echo "### OK -> $name.zip ($(du -h "/out/$name.zip" | cut -f1)) ###"
