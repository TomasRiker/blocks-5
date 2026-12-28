#!/bin/bash
# fatal.sh - the window the game gives up with (fatalerror.h): for -simulateerror,
# a crash, a data.zip that is missing, cut short, damaged or without one of its
# files, a shipped skin or campaign that is missing or damaged, a changelog that
# is missing after an update, and a user folder that cannot be made. Each has to end the game, with the whole mail in
# the window, log included.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/fatal.sh
#
# The game runs in a folder of the test's own, with a zenity of the test's own
# that keeps the text it is given. The runs go four at a time, under a server
# each.
#
# And the other way round: a level of somebody else's whose skin and music are
# missing or damaged is played with the default skin, no music and a word about
# each, and brings up no such window.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME="$B5_HERE/../../Blocks5"
EXE="$(cd "$B5_HERE/.." && pwd)/build-test/blocks5"
WORK="$(mktemp -d /tmp/blocks5-fatal.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

for t in xvfb-run 7za python3; do command -v $t >/dev/null 2>&1 || { echo "$t is missing."; exit 2; }; done
[ -x "$EXE" ] || { echo "$EXE is missing - run LinuxBuild/build.sh hooks first."; exit 2; }
[ -z "$(find "$GAME/src" -newer "$EXE" -type f | head -1)" ] || { echo "The build is older than the sources - run LinuxBuild/build.sh hooks first."; exit 2; }

cat > "$WORK/zenity" <<'STUB'
#!/bin/sh
while [ $# -gt 0 ]; do
	[ "$1" = --title ] && printf '%s\n' "$2" > "$FATAL_OUT/title"
	[ "$1" = --filename ] && cp "$2" "$FATAL_OUT/text.tmp"
	shift
done
mv "$FATAL_OUT/text.tmp" "$FATAL_OUT/text"
STUB
chmod +x "$WORK/zenity"

# Changes one bit in the middle of a member of data.zip, which leaves a whole
# archive with a wrong checksum in it.
flip()
{
	python3 - "$1" "$2" <<'PY'
import sys, zipfile
path, name = sys.argv[1:]
info = zipfile.ZipFile(path).getinfo(name)
data = bytearray(open(path, 'rb').read())
data[info.header_offset + 30 + len(name) + info.compress_size // 2] ^= 1
open(path, 'wb').write(data)
PY
}

run()   # $1 name, $2 locale, $3 what to do to the folder, $4 what the text must hold, [$5... switches]
{
	local name="$1" locale="$2" fault="$3" wanted="$4" dir="$WORK/$1" rc title mail i
	mkdir -p "$dir/game" "$dir/home/blocks5"
	cp -r "$GAME/levels" "$GAME/data.zip" "$GAME"/changelog-*.txt "$dir/game"
	printf 1.2.0 > "$dir/home/blocks5/.initialized"
	( cd "$dir" && eval "$fault" )
	( cd "$dir/game" && FATAL_OUT="$dir" PATH="$WORK:$PATH" LC_ALL="$locale" ALSOFT_DRIVERS=null XDG_DATA_HOME="$dir/home" \
		timeout 60 xvfb-run -a "$EXE" -windowed -nosplash "${@:5}" >/dev/null 2>&1 )
	rc=$?
	# After a crash the window comes from a process of its own.
	for i in $(seq 1 40); do [ -e "$dir/text" ] && break; sleep 0.25; done
	title="Blocks 5 doesn't work correctly"; mail="Hi David,"
	[ "$name" = simulated-de ] && { title="Blocks 5 funktioniert nicht richtig"; mail="Hallo David,"; }
	if [ $rc -eq 124 ]; then echo "  ! $name: the game goes on"
	elif [ ! -e "$dir/text" ]; then echo "  ! $name: no window (the game ended with $rc)"
	elif [ "$(cat "$dir/title")" != "$title" ] || ! grep -qF "$mail" "$dir/text"; then echo "  ! $name: the wrong language, \"$(cat "$dir/title")\""
	elif ! grep -qF -- "$wanted" "$dir/text"; then echo "  ! $name: the text has no \"$wanted\""
	elif [ -z "${name##folder*}" ]; then echo "  . $name"
	elif ! grep -q "// Installed game version" "$dir/text" || ! grep -q "FATAL" "$dir/text"; then echo "  ! $name: the text does not hold the log"
	else echo "  . $name"; fi
}

{
	run simulated-en en_US.UTF-8 : "This is no real error" -simulateerror &
	run simulated-de de_DE.UTF-8 : "Das ist kein echter Fehler" -simulateerror &
	run config-english de_DE.UTF-8 'echo "<Config><Language>en</Language></Config>" > home/blocks5/config.xml' "This is no real error" -simulateerror &
	run crash C : "Blocks 5 ran into an error" -simulatecrash &
	wait
	run no-data C 'rm game/data.zip' "data.zip/window.png" &
	run short-data C 'truncate -s 1000000 game/data.zip' "data.zip/window.png" &
	run damaged-file C 'flip game/data.zip languages.txt' "data.zip/languages.txt" &
	run missing-file C '7za d game/data.zip menu.xml >/dev/null' "data.zip/menu.xml" &
	wait
	run no-skin C 'rm -r game/levels/skins/blocks_01 game/levels/skins/blocks_01.zip' "levels/skins/blocks_01.zip" &
	run no-changelog C 'rm game/changelog-en.txt; printf 1.1.2 > home/blocks5/.initialized' "changelog-en.txt" &
	run folder C 'rm -r home; touch home' "could not create the folder" &
	wait
} | tee "$WORK/result"

problems=$(grep -c "^  !" "$WORK/result")

# The rest needs levels to select, so the harness drives it, in a game folder
# of the test's own as well.
export XDG_DATA_HOME="$WORK/home"
mkdir -p "$WORK/game" "$XDG_DATA_HOME/blocks5/levels/skins"
cp -r "$GAME/levels" "$GAME/data.zip" "$GAME"/changelog-*.txt "$WORK/game"
# The working tree has the skins' and the campaign's sources beside the
# archives, and those would stand in for them.
rm -r "$WORK"/game/levels/skins/*/ "$WORK"/game/levels/*.xml
cp -r "$WORK/game" "$WORK/whole"
printf 1.2.0 > "$XDG_DATA_HOME/blocks5/.initialized"
python3 - "$B5_HERE/../../Tools/testlevels/bomb.xml" "$XDG_DATA_HOME/blocks5/levels" "$GAME/levels/skins/blocks_02.zip" <<'PY'
import re, sys
level, folder, skin = sys.argv[1:]
xml = open(level, encoding='latin-1').read()
def write(name, title, skin, music):
    out = re.sub(r'skin(\d+)=""', r'skin\1="%s"' % skin, xml)
    out = re.sub(r'title="[^"]*"', 'title="%s"' % title, out)
    open('%s/%s' % (folder, name), 'w', encoding='latin-1').write(out.replace('musicFilename=""', 'musicFilename="%s"' % music))
# In the order of their titles.
write('missing.xml', '1', 'nosuchskin', 'nosuchtrack.ogg')
write('damaged.xml', '2', 'badskin', 'badtrack.ogg')
write('track.xml',   '3', 'nosuchskin', 'blocks:nosuchtrack.ogg')
write('shipped.xml', '4', 'space', '')
data = bytearray(open(skin, 'rb').read())
for i in range(1000, len(data) - 5000, 500): data[i] ^= 0xFF
open(folder + '/skins/badskin.zip', 'wb').write(data)
open(folder + '/badtrack.ogg', 'wb').write(b'OggS' + bytes(5000))
PY

source "$B5_HERE/harness.sh"
B5_GAME="$WORK/game"
# The game may still be writing its config.xml for a moment.
trap 'b5_stop; sleep 1; rm -rf "$WORK"' EXIT
export PATH="$WORK:$PATH" FATAL_OUT="$WORK"

shipped()   # $1 name, $2 what to do to the game folder, $3 what the text must hold
{
	local i
	rm -rf "$WORK/game" "$WORK/text"
	cp -r "$WORK/whole" "$WORK/game"
	( cd "$WORK" && eval "$2" )
	b5_start >/dev/null
	b5_waitForState GS_Menu
	b5_click Menu.StartGame
	# The campaign ends the game here, a skin when its level is selected.
	for i in $(seq 1 20); do
		b5_alive && [ ! -e "$WORK/text" ] || break
		b5_dump && [ "$(b5_json "d['state']")" = GS_SelectLevel ] && break
		sleep 0.5
	done
	if b5_alive && [ ! -e "$WORK/text" ]; then
		b5_click SelectLevel.Campaigns
		b5_key End
		for i in 1 2 3; do b5_alive && b5_click SelectLevel.NextLevel; done
	fi
	for i in $(seq 1 20); do b5_alive || break; sleep 0.5; done
	if b5_alive; then b5_note "$1: the game goes on"
	elif grep -qF -- "$3" "$WORK/text"; then b5_ok "$1"
	else b5_note "$1: no window with \"$3\""; fi
	b5_stop
}
shipped no-campaign 'rm game/levels/campaigns/blocks.zip' "levels/campaigns/blocks.zip"
shipped short-campaign 'truncate -s 1000000 game/levels/campaigns/blocks.zip' "levels/campaigns/blocks.zip"
shipped damaged-campaign 'flip game/levels/campaigns/blocks.zip campaign.xml' "levels/campaigns/blocks.zip/campaign.xml"
shipped missing-skin 'rm game/levels/skins/space.zip' "levels/skins/space.zip/tileset.xml"
shipped short-skin 'truncate -s 100000 game/levels/skins/space.zip' "levels/skins/space.zip/tileset.xml"
shipped damaged-skin 'flip game/levels/skins/space.zip sprites.png' "levels/skins/space.zip/sprites.png"
rm -rf "$WORK/game" "$WORK/text"
cp -r "$WORK/whole" "$WORK/game"

# $1 what is wrong with them, $2 the skin's name, $3 the track's
foreign()
{
	b5_click SelectLevel.PlayLevel
	b5_dump
	local told
	told="$(b5_json "' '.join(d['toasts'])")"
	b5_waitForState GS_Game
	case "$told" in *"\"$2\""*"\"$3\""*|*"\"$3\""*"\"$2\""*) b5_ok "a $1 skin and track are named" ;;
		*) b5_note "a $1 skin and track: the game says \"$told\"" ;; esac
	sleep 1
	b5_alive && [ ! -e "$WORK/text" ] && b5_ok "the level with a $1 skin and track is played" || b5_note "the level with a $1 skin and track ended the game"
	b5_shot "foreign-$1"
	b5_key Escape
	b5_click Game.MenuPane.Menu.Quit
	b5_waitForState GS_SelectLevel
	b5_click SelectLevel.NextLevel
}
b5_start
b5_waitForState GS_Menu
b5_click Menu.StartGame
b5_waitForState GS_SelectLevel
b5_click SelectLevel.Campaigns
b5_key End
foreign missing nosuchskin nosuchtrack.ogg
foreign damaged badskin badtrack.ogg
foreign misnamed nosuchskin nosuchtrack.ogg
b5_problems=$((b5_problems + problems))
b5_finish
