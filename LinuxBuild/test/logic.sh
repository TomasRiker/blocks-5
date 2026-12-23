#!/bin/bash
# logic.sh - does the game still run its levels like 1.1.2, to the tick?
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/logic.sh
#   LinuxBuild/test/logic.sh cannons rails        only these levels
#
# Players build machines that are timed to the tick, so a cleanup that moves
# anything by one tick can break somebody's level. The levels in logic/ run by
# themselves or by the keys beside them, the hook writes down whatever changes
# in each tick, and every line has to be what the released 1.1.2 wrote for the
# same level. logic/README.md says what each level is there for.
#
# A tick that differs is a bug in the change, not in the record: it is never
# the record that gets adjusted, unless the change is meant to play differently.
set -u
B5_SHOTS="${B5_SHOTS:-/tmp/blocks5-logic}"
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A private home like undo.sh's, so that no skin of the developer's gets into it.
export XDG_DATA_HOME="${B5_LOGIC_XDG:-/tmp/blocks5-logic-xdg}"
rm -rf "$XDG_DATA_HOME"
mkdir -p "$XDG_DATA_HOME/blocks5"
printf 1.2.0 > "$XDG_DATA_HOME/blocks5/.initialized"

source "$B5_HERE/harness.sh"

LEVELS=("$@")
[ $# -gt 0 ] || for f in "$B5_HERE"/logic/*.txt; do LEVELS+=("$(basename "$f" .txt)"); done

trap b5_stop EXIT
b5_start
b5_waitForState GS_Menu
b5_ask "freeze 0" >/dev/null       # the menu needs none of the processor meanwhile

for level in "${LEVELS[@]}"; do
	record="$B5_HERE/logic/$level.txt"
	played="$B5_OUT/$level.txt"
	[ -f "$record" ] || { b5_note "$level: there is no $record"; continue; }
	# The record's last line is the tick it stops at.
	ticks="$(tail -n 1 "$record" | cut -d: -f1)"
	b5_ask "logic $ticks $B5_HERE/logic/$level.xml" 60 > "$played" || { b5_note "$level: no answer"; continue; }
	if cmp -s "$record" "$played"; then b5_ok "$level: $ticks ticks as in 1.1.2"
	else b5_note "$level: $(python3 "$B5_HERE/logic/differ.py" "$record" "$played")"; fi
done

b5_finish
