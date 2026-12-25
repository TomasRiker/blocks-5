#!/bin/bash
# lostsound.sh - the sound output goes away while a level is played, and then
# there is one again, or another becomes the default while it is still there:
# the game goes on, and so do its sounds and its music.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/lostsound.sh
#
# What a headset unplugged is to OpenAL, a PulseAudio server killed under the
# game is as well. It is the script's own, as in record.sh, with a null sink
# for its one output, where the script listens. The music is turned down, so
# that all that arrives there is the level's looping sounds, and whether the
# music plays is read off the dump. Needs pulseaudio, pactl and pacat.
#
# What a headset plugged in is, a second null sink made the default is. OpenAL
# Soft tells the game about that from 1.24 on, and with an older one that part
# is left out: LD_LIBRARY_PATH can name the folder of a newer one.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

for tool in pulseaudio pactl pacat; do
	command -v "$tool" >/dev/null 2>&1 || { echo "lostsound.sh needs $tool"; exit 2; }
done

# A private home, as drag.sh keeps one: the level below has to be the first
# entry in the single-levels list, and the volumes and the log are this run's.
export XDG_DATA_HOME="${B5_LOSTSOUND_XDG:-/tmp/blocks5-lostsound-xdg}"
B5_PRIVATE_HOME="$XDG_DATA_HOME/blocks5"
rm -rf "$XDG_DATA_HOME"
mkdir -p "$B5_PRIVATE_HOME/levels"
printf 1.2.0 > "$B5_PRIVATE_HOME/.initialized"
cat > "$B5_PRIVATE_HOME/config.xml" <<'XML'
<?xml version="1.0" ?>
<Config>
    <SoundVolume>1.000000</SoundVolume>
    <MusicVolume>0.000000</MusicVolume>
    <MenuMusicVolume>0.000000</MenuMusicVolume>
</Config>
XML

# A laser and an elevator, whose sounds loop and are slid down and up by the
# switch beside the character.
python3 - "$B5_PRIVATE_HOME/levels/lostsound.xml" <<'PY'
import sys
W, H = 40, 25
rows = lambda f: ''.join('<Row>%s</Row>' % f(y) for y in range(H))
border = lambda y: ''.join('M' if (x in (0, W - 1) or y in (0, H - 1)) else ' ' for x in range(W))
objects = ('<Object type="Player" x="10" y="10" character="0" active="1"/>'
           '<Object type="ElectricitySwitch" x="11" y="10"/>'
           '<Object type="Elevator" x="20" y="5" dir="1"/>'
           '<Object type="Laser" x="35" y="20" dir="3"/>')
head = ('<?xml version="1.0" ?><Level title="!lostsound" '
        'skin0="" skin1="" skin2="" skin3="" skin4="" skin5="" skin6="" '
        'skin7="" skin8="" skin9="" skin10="" width="40" height="25" '
        'numLayers="2" numDiamondsNeeded="0" electricityOn="1" '
        'nightVision="0" raining="0" clouds="0" snowing="0" thunderstorm="0" '
        'lightColorR="255" lightColorG="255" lightColorB="255" '
        'musicFilename="blocks:music1.ogg">')
open(sys.argv[1], 'w', encoding='latin-1').write(
    head + '<Layer>' + rows(lambda y: ' ' * W) + '</Layer>'
         + '<Layer>' + rows(border) + '</Layer>' + objects + '</Level>')
PY

PULSE_DIR="${B5_LOSTSOUND_PULSE:-/tmp/blocks5-lostsound-pulse}"
rm -rf "$PULSE_DIR"
mkdir -p "$PULSE_DIR"
export PULSE_SERVER="unix:$PULSE_DIR/native"

# PulseAudio would move the game's sound to a new default by itself, which
# Windows does not.
export ALSOFT_CONF="$PULSE_DIR/alsoft.conf"
printf '[pulse]\nallow-moves = false\n' > "$ALSOFT_CONF"

# Daemonized and not started with &, for the reason record.sh gives.
b5_startSound()
{
	local i
	XDG_RUNTIME_DIR="$PULSE_DIR" pulseaudio -D -n --exit-idle-time=-1 --disallow-exit \
		--log-target=file:"$PULSE_DIR/server.log" \
		--load="module-native-protocol-unix socket=$PULSE_DIR/native auth-anonymous=1" \
		--load="module-null-sink sink_name=b5lost rate=48000" >/dev/null 2>&1
	for i in $(seq 1 20); do pactl info >/dev/null 2>&1 && return; sleep 0.25; done
	echo "FAILED: no PulseAudio server - see $PULSE_DIR/server.log"
	exit 2
}

b5_killSound()
{
	[ -f "$PULSE_DIR/pulse/pid" ] && kill -9 "$(cat "$PULSE_DIR/pulse/pid")" 2>/dev/null
	rm -f "$PULSE_DIR/pulse/pid"
}

source "$B5_HERE/harness.sh"
trap 'b5_stop; b5_killSound' EXIT

# A second of what a sink plays, as an RMS. Silence is 0.
b5_heard()   # $1 what should be heard, $2 the sink, the server's one if not given
{
	local level
	timeout 1.3 pacat --record -d "${2:-b5lost}.monitor" --raw --rate=48000 --channels=1 --format=s16le \
		--latency-msec=20 > "$PULSE_DIR/heard.raw" 2>/dev/null
	level=$(python3 - "$PULSE_DIR/heard.raw" <<'PY'
import array, math, sys
data = open(sys.argv[1], 'rb').read()
samples = array.array('h', data[:len(data) // 2 * 2])
print(int(math.sqrt(sum(v * v for v in samples) / max(1, len(samples)))))
PY
	)
	[ "$level" -ge 100 ] && b5_ok "heard: $1, at a level of $level" || b5_note "not heard: $1, the level is $level"
}

# The music is read on only as OpenAL plays it, a quarter of a second at a
# time.
b5_music()   # $1 the file's name, $2 True if it should play, $3 the message
{
	local file before after
	b5_dump
	file=$(b5_json "d['music'] and d['music']['file'].split('/')[-1]")
	before=$(b5_json "d['music'] and d['music']['position']")
	sleep 1
	b5_dump
	after=$(b5_json "d['music'] and d['music']['position']")
	[ "$file" = "$1" ] && [ "$(python3 -c "print($after > $before)")" = "$2" ] && b5_ok "$3" \
		|| b5_note "not so: $3 - $file went from sample $before to $after in a second"
}

b5_logged()   # $1 a line of log.txt, $2 how often it should be there by now
{
	local i count
	for i in $(seq 1 24); do
		count=$(grep -cF -e "$1" "$B5_PRIVATE_HOME/log.txt")
		[ "$count" -ge "$2" ] && break
		sleep 0.25
	done
	[ "$count" = "$2" ] && b5_ok "log.txt says \"$1\"" \
		|| b5_note "log.txt says \"$1\" $count time(s) instead of $2"
}

b5_outages=0
b5_outputs=1
b5_lose()  { b5_killSound; b5_outages=$((b5_outages + 1)); b5_logged "The sound output is gone" $b5_outages; }
b5_moved() { b5_outputs=$((b5_outputs + 1)); b5_logged "Selected output:" $b5_outputs; sleep 1; }
b5_regain() { b5_startSound; b5_moved; }

export B5_ALSOFT_DRIVERS=pulse
b5_startSound
b5_start
b5_waitForState GS_Menu
b5_click Menu.StartGame
b5_waitForState GS_SelectLevel
b5_click SelectLevel.Campaigns
b5_key End
b5_click SelectLevel.PlayLevel
b5_waitForState GS_Game
sleep 1
b5_heard "the laser and the elevator"
b5_music music1.ogg True "the level's music plays"

# --- 1. Another default while the old output is still there ------------------
# Ahead of the outages: OpenAL hears of a new default over a connection to the
# server that it makes only once, and that does not outlive the server.
if grep -q "OpenAL does not tell when the default output changes" "$B5_PRIVATE_HOME/log.txt"; then
	echo "  - left out: another default, which this OpenAL does not tell the game about"
else
	pactl load-module module-null-sink sink_name=b5plugged rate=48000 >/dev/null
	b5_hold F12
	pactl set-default-sink b5plugged
	sleep 2.5
	b5_heard "the laser and the elevator, still at the old output while a video is made"
	b5_hold F12
	b5_moved
	b5_heard "the laser and the elevator at the new one" b5plugged
	# A headset's microphone becomes the default input, and that is no reason
	# to move the output.
	pactl set-default-source b5lost.monitor
	b5_music music1.ogg True "the level's music plays on"
	b5_logged "Selected output:" $b5_outputs
fi

# --- 2. Sounds and music that were there, the sounds slid meanwhile ----------
b5_lose
b5_music music1.ogg False "the music waits for an output"
b5_clickAt 184 168
b5_clickAt 184 168
b5_regain
b5_heard "the laser and the elevator, which the switch turned off and on meanwhile"
b5_music music1.ogg True "the level's music plays on"

# --- 3. Sounds of a level started meanwhile ----------------------------------
b5_lose
b5_hold F5
b5_regain
b5_heard "the laser and the elevator of the level started again meanwhile"

# --- 4. Music started meanwhile ----------------------------------------------
b5_lose
b5_key Escape
b5_click Game.MenuPane.Menu.Quit
b5_waitForState GS_SelectLevel
b5_music menu.ogg False "the menu's music waits as well"
b5_regain
b5_music menu.ogg True "and plays then"

b5_click SelectLevel.Quit
b5_waitForState GS_Menu
b5_key Escape
for i in $(seq 1 25); do b5_alive || break; sleep 1; done
if b5_alive; then
	b5_note "Escape in the menu did not quit the game"
else
	wait "$B5_GAME_PID"
	code=$?
	[ "$code" = 0 ] && b5_ok "Escape in the menu quits the game" || b5_note "the game ended with code $code"
fi
grep -q "OpenAL error" "$B5_PRIVATE_HOME/log.txt" \
	&& b5_note "log.txt has an OpenAL error: $(grep -m1 "OpenAL error" "$B5_PRIVATE_HOME/log.txt")" \
	|| b5_ok "log.txt has no OpenAL error"

b5_finish
