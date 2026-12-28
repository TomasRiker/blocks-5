#!/bin/bash
# repeat.sh - is a frame reproducible from a seed? frames.sh photographs its
# scenes twice, and every picture has to come out the same, byte for byte.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/repeat.sh [scene ...]
#
# A scene that differs from one run to the next draws something that hangs on
# the machine rather than on the tick: a random number drawn while rendering, or
# a clock. frames.sh can then no longer tell whether a change moved a pixel.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${B5_SHOTS:-/tmp/blocks5-repeat}"
rm -rf "$OUT"; mkdir -p "$OUT"

for run in first second; do
	B5_SHOTS="$OUT/$run-run" "$B5_HERE/frames.sh" "$OUT/$run" "$@" || exit 1
done

problems=0
for picture in "$OUT"/first/*.png; do
	name="$(basename "$picture")"
	cmp -s "$picture" "$OUT/second/$name" || { echo "  ! $name differs"; problems=$((problems + 1)); }
done
count="$(ls "$OUT"/first/*.png | wc -l)"
[ $problems = 0 ] || { echo "$problems of $count scenes are not reproducible (both runs in $OUT)"; exit 1; }
echo "OK, all $count scenes came out the same twice"
