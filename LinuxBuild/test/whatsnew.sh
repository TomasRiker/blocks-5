#!/bin/bash
# whatsnew.sh - what the main menu brings up by itself after an update: the
# window with what is new since the version played before, until the player has
# closed it, then the CRT offer, and nothing at the start after. And the button
# in the help that shows the whole changelog.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/whatsnew.sh
#
# Three players at a time, each with a home folder, a display and a screenshots
# folder of their own.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK="$(mktemp -d /tmp/blocks5-whatsnew.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

TEXT=WhatsNewPane.WhatsNew.Text
B5_KEEP_WHATS_NEW=1; B5_KEEP_CRT_OFFER=1

player()   # $1 the name, $2 the display
{
	export XDG_DATA_HOME="$WORK/$1" B5_DISPLAY=":$2" B5_SHOTS="${B5_SHOTS:-/tmp/blocks5-whatsnew}/$1"
	source "$B5_HERE/harness.sh"
	trap b5_stop EXIT
	home="$XDG_DATA_HOME/blocks5"
	mkdir -p "$home"
}

# The panes over the menu, which is what every step here is about.
expectPanes()   # $1 what that means, $2 the panes, as a list in Python
{
	b5_dump
	local panes
	panes="$(b5_json "[e['path'] for e in d['elements'] if e['shown'] and e['path'].endswith('Pane')]")"
	[ "$panes" = "$2" ] && b5_ok "$1" || b5_note "$1: the menu shows $panes, expected $2"
}

expectVersions()   # $1 the element with the text, $2 the versions it should show, as a list in Python
{
	b5_dump
	local versions
	versions="$(b5_json "[l[8:] for l in el('$1')['value'].split('\n') if l.startswith('Version ')]")"
	[ "$versions" = "$2" ] && b5_ok "it shows $2" || b5_note "it shows $versions, expected $2"
}

expectScroll()   # $1 what that means, $2 a condition on s, how far the text is scrolled
{
	b5_dump
	[ "$(b5_json "(lambda s: $2)(el('$TEXT.ScrollBar')['scroll'])")" = True ] \
		&& b5_ok "$1" || b5_note "$1: the text is scrolled by $(b5_json "el('$TEXT.ScrollBar')['scroll']")"
}

start()   # [$1... switches]
{
	B5_ARGS="-nosplash $*"
	b5_start
	b5_waitForState GS_Menu
}

updated()
{
	player updated 91
	printf 1.1.2 > "$home/.initialized"

	start
	expectPanes "after an update from 1.1.2, what is new comes first" "['WhatsNewPane']"
	expectVersions $TEXT "['1.2.0']"
	b5_shot 1-whatsnew
	b5_key Next
	expectScroll "Page Down scrolls" "s > 300"
	b5_key End
	expectScroll "End goes further" "s > 700"
	b5_key Up
	b5_key Home
	expectScroll "Home goes back to the top" "s == 0"
	b5_stop

	start
	expectPanes "it comes again until it has been closed" "['WhatsNewPane']"
	b5_mouseAt 300 200
	xdotool click 5; sleep 0.5
	expectScroll "the mouse wheel scrolls" "s > 0"
	b5_key Escape
	expectPanes "Escape closes it, and the CRT offer follows" "['Menu.CrtPane']"
	b5_shot 2-crt
	b5_click Menu.CrtPane.Crt.NoThanks
	expectPanes "an answer closes that too" "[]"
	b5_stop

	start
	expectPanes "and the next start brings up nothing" "[]"
	b5_stop
}

unplayed()
{
	player new 92
	start
	expectPanes "a new player gets the CRT offer and no news" "['Menu.CrtPane']"
	b5_stop
}

german()
{
	player german 93
	printf 1.2.0 > "$home/.initialized"
	printf 1 > "$home/.crt_offered"
	echo "<Config><Language>de</Language></Config>" > "$home/config.xml"
	start -lastplayed 1.0.6
	expectPanes "-lastplayed 1.0.6 stands for an update from it" "['WhatsNewPane']"
	expectVersions $TEXT "['1.2.0', '1.1.2', '1.1.1', '1.1.0', '1.0.7']"
	[ "$(b5_json "'R\u00f6hrenmonitor' in el('$TEXT')['value']")" = True ] \
		&& b5_ok "in German" || b5_note "the text is not the German one"
	b5_shot 1-whatsnew
	b5_click WhatsNewPane.WhatsNew.OK
	expectPanes "OK closes it" "[]"

	b5_click Menu.Help
	b5_shot 2-help
	b5_click HelpPane.Help.WhatsNew
	expectPanes "the help opens it too" "['HelpPane', 'HelpPane.WhatsNewPane']"
	expectVersions HelpPane.$TEXT "['1.2.0', '1.1.2', '1.1.1', '1.1.0', '1.0.7', '1.0.6', '1.0.5', '1.0.4', '1.0.3', '1.0.2', '1.0.1', '1.0']"
	b5_key Escape
	expectPanes "and Escape leads back to the help" "['HelpPane']"
	b5_stop
}

for who in updated unplayed german; do
	( $who; exit $((b5_problems > 0)) ) > "$WORK/$who.txt" 2>&1 && touch "$WORK/$who.ok" &
done
wait
problems=0
for who in updated unplayed german; do
	echo; echo "=== $who"; cat "$WORK/$who.txt"
	[ -e "$WORK/$who.ok" ] || problems=1
done
echo
[ $problems = 0 ] && echo OK || echo "There are problems."
exit $problems
