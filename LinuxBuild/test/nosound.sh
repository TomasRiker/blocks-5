#!/bin/bash
# nosound.sh - a machine without a sound output: the game starts all the same,
# says so in the log, and plays, restarts and quits as ever. A start under
# -nosound, which leaves alone the output there is, comes first.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/nosound.sh
#
# Whatever keeps a sound instance across ticks gets a 0 here and has to live
# with it. So every level of the campaign is run for ten seconds of game time,
# and one is played on the screen that has what loops all at once: its switch
# slides the sounds of the belt, the elevator and the laser, it rains and
# thunders, and the bomb in the fire frees the gas.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A private home, as drag.sh keeps one: the level below has to be the first
# entry in the single-levels list, and the config.xml and the log are this
# run's.
export XDG_DATA_HOME="${B5_NOSOUND_XDG:-/tmp/blocks5-nosound-xdg}"
B5_PRIVATE_HOME="$XDG_DATA_HOME/blocks5"

source "$B5_HERE/harness.sh"
trap b5_stop EXIT

b5_freshHome()
{
	rm -rf "$XDG_DATA_HOME"
	mkdir -p "$B5_PRIVATE_HOME/levels"
	printf 1.2.0 > "$B5_PRIVATE_HOME/.initialized"
	python3 - "$B5_PRIVATE_HOME/levels/nosound.xml" <<'PY'
import sys
W, H = 40, 25
rows = lambda f: ''.join('<Row>%s</Row>' % f(y) for y in range(H))
border = lambda y: ''.join('M' if (x in (0, W - 1) or y in (0, H - 1)) else ' ' for x in range(W))
objects = ('<Object type="Player" x="10" y="10" character="0" active="1"/>'
           '<Object type="ElectricitySwitch" x="11" y="10"/>'
           '<Object type="ConveyorBelt" x="5" y="20" dir="1"/>'
           '<Object type="Elevator" x="20" y="5" dir="1"/>'
           '<Object type="Laser" x="35" y="20" dir="3"/>'
           '<Object type="ToxicWaste" x="29" y="15"/>'
           '<Object type="Fire" x="30" y="16"/>'
           '<Object type="Bomb" x="30" y="15"/>')
head = ('<?xml version="1.0" ?><Level title="!nosound" '
        'skin0="" skin1="" skin2="" skin3="" skin4="" skin5="" skin6="" '
        'skin7="" skin8="" skin9="" skin10="" width="40" height="25" '
        'numLayers="2" numDiamondsNeeded="0" electricityOn="1" '
        'nightVision="0" raining="1" clouds="1" snowing="0" thunderstorm="1" '
        'lightColorR="255" lightColorG="255" lightColorB="255" '
        'musicFilename="blocks:music1.ogg">')
open(sys.argv[1], 'w', encoding='latin-1').write(
    head + '<Layer>' + rows(lambda y: ' ' * W) + '</Layer>'
         + '<Layer>' + rows(border) + '</Layer>' + objects + '</Level>')
PY
}

b5_silent()   # $1 where
{
	b5_dump
	[ "$(b5_json "d['music'] is None")" = True ] && b5_ok "no music plays $1" \
		|| b5_note "music plays $1: $(b5_json "d['music']")"
}

b5_quits()   # $1 what was pressed
{
	local i code
	for i in $(seq 1 25); do b5_alive || break; sleep 1; done
	if b5_alive; then b5_note "$1 did not quit the game"; return; fi
	wait "$B5_GAME_PID"; code=$?
	[ "$code" = 0 ] && [ -f "$B5_PRIVATE_HOME/config.xml" ] && b5_ok "$1 quits the game" \
		|| b5_note "$1 ended the game with code $code"
	grep -q "OpenAL error" "$B5_PRIVATE_HOME/log.txt" \
		&& b5_note "log.txt has an OpenAL error: $(grep -m1 "OpenAL error" "$B5_PRIVATE_HOME/log.txt")" \
		|| b5_ok "log.txt has no OpenAL error"
}

b5_startSilent()   # $1 the reason log.txt has to give
{
	b5_freshHome
	b5_start
	b5_waitForState GS_Menu
	grep -qF -e "$1" "$B5_PRIVATE_HOME/log.txt" && grep -q "Going on without sound" "$B5_PRIVATE_HOME/log.txt" \
		&& b5_ok "the game starts, and log.txt says that it has no sound and why" \
		|| b5_note "log.txt does not say \"$1\" and that the game goes on without sound"
	b5_silent "in the menu"
}

# --- 1. An output, and the switch that leaves it alone -----------------------
export B5_ARGS=-nosound
b5_startSilent "-nosound"
b5_key Escape
b5_quits "Escape in the menu"
b5_stop

# --- 2. No output: a driver OpenAL Soft does not know leaves it none --------
unset B5_ARGS
export B5_ALSOFT_DRIVERS=none
b5_startSilent "Could not open audio device"

b5_ask "freeze 0" >/dev/null       # the menu needs none of the processor meanwhile
b5_played=0
for level in "$B5_GAME"/levels/level_*.xml; do
	b5_ask "logic 500 $(realpath "$level")" 60 > "$B5_OUT/logic.txt" || b5_hookFailed
	grep -q "^500:" "$B5_OUT/logic.txt" && b5_played=$((b5_played + 1)) \
		|| b5_note "$(basename "$level"): $(head -1 "$B5_OUT/logic.txt")"
done
b5_ask "freeze 4294967295" >/dev/null
[ "$b5_played" -gt 0 ] && b5_ok "$b5_played levels run for 500 ticks each" || b5_note "no level was run"

b5_click Menu.StartGame
b5_waitForState GS_SelectLevel
b5_click SelectLevel.Campaigns
b5_key End
b5_click SelectLevel.PlayLevel
b5_waitForState GS_Game
sleep 2
b5_silent "in a level with music of its own"
b5_clickAt 184 168; b5_clickAt 184 168       # the switch beside the character, off and on
b5_hold F5
sleep 3
b5_expectState GS_Game
b5_shot nosound
b5_key Escape
b5_click Game.MenuPane.Quit
b5_quits "Quit in the level's menu"

b5_finish
