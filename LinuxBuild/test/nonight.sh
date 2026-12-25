#!/bin/bash
# nonight.sh - a driver that will not build the night vision's program: the
# game starts all the same, says so in the log and shows a dark level in
# daylight. The same level is played before with the program, which has to turn
# it green, or the daylight would prove nothing.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/nonight.sh
#
# The driver is a hooks build's own: with B5_BREAK_NIGHT set it hands the real
# compiler a shader that is wrong.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A private home, as drag.sh keeps one: the level below is the first of the
# single levels there, and the log is this run's.
export XDG_DATA_HOME="${B5_NONIGHT_XDG:-/tmp/blocks5-nonight-xdg}"
B5_PRIVATE_HOME="$XDG_DATA_HOME/blocks5"
rm -rf "$XDG_DATA_HOME"
mkdir -p "$B5_PRIVATE_HOME/levels"
printf 1.2.0 > "$B5_PRIVATE_HOME/.initialized"
python3 - "$B5_PRIVATE_HOME/levels/night.xml" <<'PY'
import sys
rows = lambda f: ''.join('<Row>%s</Row>' % f(y) for y in range(25))
walls = rows(lambda y: 'M' * 40 if y in (0, 24) else 'M' + ' ' * 38 + 'M')
open(sys.argv[1], 'w', encoding='latin-1').write(
    '<?xml version="1.0" ?><Level title="!night" '
    'skin0="" skin1="" skin2="" skin3="" skin4="" skin5="" skin6="" '
    'skin7="" skin8="" skin9="" skin10="" width="40" height="25" '
    'numLayers="2" numDiamondsNeeded="0" electricityOn="0" '
    'nightVision="1" raining="0" clouds="0" snowing="0" thunderstorm="0" '
    'lightColorR="255" lightColorG="255" lightColorB="255" musicFilename="">'
    '<Layer>' + rows(lambda y: ' ' * 40) + '</Layer><Layer>' + walls + '</Layer>'
    '<Object type="Player" x="20" y="12" character="0" active="1"/></Level>')
PY

source "$B5_HERE/harness.sh"
trap b5_stop EXIT

# Plays the level and shoots it: the mean colour round Bob, who stands in his
# own light, goes to red and green.
playLevel()   # $1 the shot's name
{
	b5_start
	b5_waitForState GS_Menu
	b5_click Menu.StartGame
	b5_waitForState GS_SelectLevel
	b5_click SelectLevel.Campaigns
	b5_key End
	b5_click SelectLevel.PlayLevel
	b5_waitForState GS_Game
	sleep 2
	b5_shot "$1"
	read -r red green _ < <(ffmpeg -loglevel error -i "$B5_OUT/$1.png" -vf \
		"crop=$((B5_W / 8)):$((B5_H / 8)):$((B5_X + B5_W * 7 / 16)):$((B5_Y + B5_H * 6 / 16)),scale=1:1:flags=area" \
		-f rawvideo -pix_fmt rgb24 - | od -An -tu1)
}

playLevel night
[ "$green" -gt $((4 * red)) ] && b5_ok "the level is green in the night vision ($red red, $green green)" \
	|| b5_note "no night vision in the level: $red red, $green green"
grep -q "without the night vision" "$B5_PRIVATE_HOME/log.txt" && b5_note "log.txt says that there is no night vision"
b5_stop

export B5_BREAK_NIGHT=1
playLevel nonight
[ $((2 * red)) -gt "$green" ] && b5_ok "without its program the level is in daylight ($red red, $green green)" \
	|| b5_note "the level without the program is not in daylight: $red red, $green green"
grep "without the night vision" "$B5_PRIVATE_HOME/log.txt" | grep -q "broken" \
	&& b5_ok "log.txt has the compiler's message" \
	|| b5_note "log.txt does not say why the program failed"

b5_finish
