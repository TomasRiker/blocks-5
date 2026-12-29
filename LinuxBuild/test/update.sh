#!/bin/bash
# update.sh - the update check: the menu's version button in every state and
# both languages, the plain label in its place where nothing can ask, the
# switch in config.xml, and that a .update_checker left by a version before
# 1.2.0 switches nothing on.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/update.sh
#
# The website is never asked. A hooks build takes the address from
# B5_UPDATE_URL (updatecheck.cpp), and a server of this script's own answers
# there with whatever a step needs: the same version, a newer one, garbage, an
# error, or nothing until told. PATH is the other lever: directories of links
# to everything but curl, wget or both, and stand-ins for a curl that hangs and
# for an xdg-open that only writes down what it was asked to open. Both tools
# have to be installed, since one step asks with wget where curl is missing.
#
# Seventeen starts of the game, so a few minutes under llvmpipe.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A private home like drag.sh's: config.xml and .update_checker are what is
# tested, and the developer's own must be neither read nor written.
export XDG_DATA_HOME="${B5_UPDATE_XDG:-/tmp/blocks5-update-xdg}"
B5_PRIVATE_HOME="$XDG_DATA_HOME/blocks5"
export B5_DISPLAY="${B5_DISPLAY:-:87}"
SHOTS="${B5_SHOTS:-/tmp/blocks5-update}"
# Not among the pictures: two folders in here link to every program on PATH, and
# GitHub follows links when it uploads the pictures.
WORK="$(mktemp -d)"

source "$B5_HERE/harness.sh"

for t in curl wget; do
	command -v $t >/dev/null 2>&1 || { echo "$t is missing: the check asks with curl, and with wget where curl is not."; exit 2; }
done

# This version, read where smoke.sh reads it, and one newer for the server
# to offer.
VERSION=$(sed -n 's/.*p_localVersion = "\([^"]*\)".*/\1/p' "$B5_GAME/src/main.cpp")
NEWER=$(echo "$VERSION" | awk -F. '{ printf "%d.%d.0", $1, $2 + 1 }')
[ -n "$VERSION" ] || { echo "FAILED: no p_localVersion in main.cpp"; exit 2; }

# Before anything is deleted: SHOTS is another run's hook directory as much as
# this one's, and a refusal after it is gone has refused nothing.
b5_clearDisplay || exit 2
rm -rf "$SHOTS"
mkdir -p "$SHOTS"

# --- the server --------------------------------------------------------------
# "answer" is the body, "mode" what to do with it: nothing, "404" to send it
# under that status, or "wait" to hold it back until a file "go" appears, which
# it takes away again. Every request is logged with its user agent as it
# arrives.
cat > "$WORK/server.py" <<'PY'
import http.server, os, sys, time
work = sys.argv[1]
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        with open(os.path.join(work, 'requests'), 'a') as f:
            f.write('%s %s\n' % (self.path, self.headers.get('User-Agent', '')))
        mode = open(os.path.join(work, 'mode')).read().split()
        if mode[:1] == ['wait']:
            go = os.path.join(work, 'go')
            while not os.path.exists(go):
                time.sleep(0.05)
            os.remove(go)
            mode = mode[1:]
        body = open(os.path.join(work, 'answer'), 'rb').read()
        self.send_response(404 if mode[:1] == ['404'] else 200)
        self.send_header('Content-Type', 'text/plain')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def log_message(self, *args):
        pass
server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
open(os.path.join(work, 'port'), 'w').write(str(server.server_address[1]))
server.serve_forever()
PY
: > "$WORK/requests"
printf '%s\n' "$VERSION" > "$WORK/answer"
: > "$WORK/mode"
# Started from a subshell, so that it is no job of this one: b5_stop ends with
# a bare wait, which would otherwise wait for the server for ever.
( python3 "$WORK/server.py" "$WORK" & echo $! > "$WORK/server.pid" )
SERVER_PID=$(cat "$WORK/server.pid")
for i in $(seq 1 50); do [ -s "$WORK/port" ] && break; sleep 0.1; done
[ -s "$WORK/port" ] || { echo "FAILED: the test server did not start"; exit 2; }
export B5_UPDATE_URL="http://127.0.0.1:$(cat "$WORK/port")/version.txt"

cleanup()
{
	b5_stop
	kill "$SERVER_PID" 2>/dev/null
	[ -f "$WORK/hang.pids" ] && kill $(cat "$WORK/hang.pids") 2>/dev/null
	rm -rf "$WORK"
}
trap cleanup EXIT

serve()   # $1 the body, escapes such as \n allowed; [$2 the mode]
{
	printf '%b' "$1" > "$WORK/answer"
	printf '%s' "${2:-}" > "$WORK/mode"
}
requests() { wc -l < "$WORK/requests"; }

# --- PATH --------------------------------------------------------------------
# A directory of links to every program on PATH but the ones named, so that a
# machine without them can be had without uninstalling anything.
pathWithout()   # $1 directory, $2... the programs left out
{
	local dir=$1 d f name
	shift
	# Joined before IFS changes, which would join them with colons instead.
	local skip=" $* "
	mkdir -p "$dir"
	local IFS=:
	for d in $PATH; do
		[ -d "$d" ] || continue
		for f in "$d"/*; do
			name=${f##*/}
			case "$skip" in *" $name "*) continue;; esac
			[ -x "$f" ] && [ ! -e "$dir/$name" ] && ln -s "$f" "$dir/$name"
		done
	done
}
ORIGINAL_PATH=$PATH
pathWithout "$WORK/notools" curl wget
pathWithout "$WORK/nocurl" curl

# curl reads a .curlrc before its arguments, and one that adds the headers to
# what it prints - a player's, or the developer's own - would spoil every
# answer. CURL_HOME is where curl looks first, so the one found is this, and
# the game has to tell curl to read none.
mkdir -p "$WORK/curlhome"
printf 'include\n' > "$WORK/curlhome/.curlrc"
export CURL_HOME="$WORK/curlhome"

# xdg-open, which openURL() runs, writing down its argument instead.
mkdir -p "$WORK/stubs"
cat > "$WORK/stubs/xdg-open" <<EOF
#!/bin/sh
printf '%s\n' "\$1" >> "$WORK/opened"
EOF
# A curl that never answers: exec, so that the pid written down is the one
# the game has to kill.
mkdir -p "$WORK/hang"
cat > "$WORK/hang/curl" <<EOF
#!/bin/sh
echo \$\$ >> "$WORK/hang.pids"
exec sleep 600
EOF
chmod +x "$WORK/stubs/xdg-open" "$WORK/hang/curl"

# --- a start of the game -----------------------------------------------------
# A fresh home every time, holding what the step says it holds.
freshHome()   # $1 the version .initialized names
{
	rm -rf "$XDG_DATA_HOME"
	mkdir -p "$B5_PRIVATE_HOME/levels"
	printf '%s' "$1" > "$B5_PRIVATE_HOME/.initialized"
}
writeConfig()   # $1 the elements inside <Config>
{
	printf '<?xml version="1.0" ?>\n<Config>%s</Config>\n' "$1" > "$B5_PRIVATE_HOME/config.xml"
}
start()   # $1 the name of the run, for its screenshots
{
	echo
	echo "=== $1"
	B5_OUT="$SHOTS/$1"
	b5_start
	b5_waitForState GS_Menu
	# The menu comes in through a transition, and a picture of the button
	# taken during it is a picture of the transition.
	local i
	for i in $(seq 1 40); do
		b5_dump && [ "$(b5_json "d['crossfade']")" = "-1" ] && break
		sleep 0.5
	done
}
quit()
{
	# Escape in the menu quits, as a player does, so that Engine::exit() and
	# the abort of a running check both happen.
	b5_key Escape
	local i
	for i in $(seq 1 30); do b5_alive || break; sleep 0.5; done
	b5_alive && { b5_note "the game did not quit on Escape"; b5_stop; }
	wait "$B5_GAME_PID" 2>/dev/null
	b5_stop
}
config()   # what config.xml says about the check, or "none"
{
	sed -n 's:.*<CheckForUpdates>\(.*\)</CheckForUpdates>.*:\1:p' "$B5_PRIVATE_HOME/config.xml" 2>/dev/null | head -1 |
		grep . || echo none
}

# --- assertions --------------------------------------------------------------
# UpdateCheck::State, as the dump reports it.
IDLE=0; CHECKING=1; UP_TO_DATE=2; AVAILABLE=3; FAILED=4

waitUpdate()   # $1 state, $2 its name, [$3 seconds]
{
	local i
	for i in $(seq 1 $((2 * ${3:-20}))); do
		b5_dump || b5_hookFailed
		[ "$(b5_json "d['updateCheck']")" = "$1" ] && return 0
		sleep 0.5
	done
	b5_note "the check did not come to $2 (state $(b5_json "d['updateCheck']"))"
	return 1
}

# The button as the dump has it: the caption below the version, whether it
# can be clicked, whether it flashes and its tooltip. And that the caption fits
# the frame with a pixel to spare, as menu.xml works it out: a frame a pixel
# thick on the left and at the top and two on the right and at the bottom, a
# line drawn from (w - W) / 2 to a pixel past its end, and the block a pixel
# high and reaching a row below its last line with a descender. The caption and
# the tooltip are Python literals, so that a German letter can be written as an
# escape, and None is no tooltip at all.
expectButton()   # $1 the lines below the version, $2 active, $3 flashing, $4 what this is, $5 the tooltip
{
	local got
	got=$(b5_json "el('Menu.VersionButton')['title'] == 'v$VERSION\u00b6' + $1")
	[ "$got" = "True" ] && b5_ok "$4: the caption says $1" \
		|| b5_note "$4: the caption is $(b5_json "repr(el('Menu.VersionButton')['title'])"), not $1"
	[ "$(b5_json "len(el('Menu.VersionButton')['title'].split('\u00b6')) == 2")" = True ] \
		&& b5_ok "$4: two lines, the version on the first" || b5_note "$4: not two lines"
	[ "$(b5_json "el('Menu.VersionButton')['active']")" = "$2" ] \
		&& b5_ok "$4: active is $2" || b5_note "$4: active is not $2"
	[ "$(b5_json "el('Menu.VersionButton')['flashing']")" = "$3" ] \
		&& b5_ok "$4: flashing is $3" || b5_note "$4: flashing is not $3"
	[ "$(b5_json "el('Menu.VersionButton').get('toolTip') == $5")" = True ] \
		&& b5_ok "$4: the tooltip is $5" \
		|| b5_note "$4: the tooltip is $(b5_json "repr(el('Menu.VersionButton').get('toolTip'))"), not $5"
	got=$(b5_json "(lambda w, h, W, H: (w - W) // 2 >= 2 and (w - W) // 2 + W <= w - 4 and (h - H) // 2 - 1 >= 2 and (h - H) // 2 + H <= h - 3)(el('Menu.VersionButton')['rect'][2], el('Menu.VersionButton')['rect'][3], el('Menu.VersionButton')['titleSize'][0], el('Menu.VersionButton')['titleSize'][1])")
	[ "$got" = "True" ] && b5_ok "$4: the caption fits ($(b5_json "el('Menu.VersionButton')['titleSize']") in $(b5_json "el('Menu.VersionButton')['rect'][2:]"))" \
		|| b5_note "$4: the caption, $(b5_json "el('Menu.VersionButton')['titleSize']"), does not fit $(b5_json "el('Menu.VersionButton')['rect'][2:]")"
}

# Screenshots, and the button's pixels in each as raw RGB beside it. All are
# taken before any is cut, so that they follow each other as fast as a grab of
# the screen allows - a few tenths of a second, which puts five of them at
# different points of the flashing's one-second pulse, where a spacing near a
# second would catch the same point five times.
buttonShots()   # $@ shot names
{
	local name crop
	for name in "$@"; do b5_shot "$name"; sleep 0.1; done
	crop=$(b5_json "'%d:%d:%d:%d' % (el('Menu.VersionButton')['win'][2], el('Menu.VersionButton')['win'][3], el('Menu.VersionButton')['win'][0] + $B5_CX, el('Menu.VersionButton')['win'][1] + $B5_CY)")
	for name in "$@"; do
		ffmpeg -loglevel error -y -i "$B5_OUT/$name.png" -vf "crop=$crop" -f rawvideo -pix_fmt rgb24 "$B5_OUT/$name.rgb"
	done
}

# Over a set of those, the most colour values one pair of them differs in by
# more than a shade. A shade, because the frame's lower edge is soft and the
# clouds moving behind it change two or three levels there; a flash changes
# a hundred, across the whole frame.
mostChanged()   # $@ shot names
{
	python3 - "$B5_OUT" "$@" <<'PY'
import sys, itertools
shots = [open('%s/%s.rgb' % (sys.argv[1], n), 'rb').read() for n in sys.argv[2:]]
print(max(sum(1 for x, y in zip(a, b) if abs(x - y) > 16) for a, b in itertools.combinations(shots, 2)))
PY
}

# A click on the version button by coordinate rather than by name, for the
# two cases b5_click refuses: the button while it is disabled, and where it is
# hidden.
clickVersionAnyway()
{
	b5_clickAt "$(b5_json "el('Menu.VersionButton')['rect'][0] + el('Menu.VersionButton')['rect'][2] // 2")" \
	           "$(b5_json "el('Menu.VersionButton')['rect'][1] + el('Menu.VersionButton')['rect'][3] // 2")"
}

# Every state there is to see, in the language the home is set to: before any
# question, asking (the server holds the answer back until told), the same
# version, garbage, an answer too long to be a number, an error, and a newer
# version.
allStates()   # $1..$5 the language's lines as Python literals: check, checking, up to date, error,
              # available; $6 the tooltip where a click asks, $7 the one with a newer version out
{
	local check=$1 checking=$2 upToDate=$3 failed=$4 available=$5 ask=$6 newer=$7 before

	b5_dump
	[ "$(b5_json "d['updateCheck']")" = "$IDLE" ] && b5_ok "nothing asked at the start" \
		|| b5_note "the check ran at the start although it is off"
	[ "$(requests)" -eq 0 ] && b5_ok "the server has not been asked" \
		|| b5_note "the server was asked $(requests) times before any click"
	expectButton "$check" True False "before any question" "$ask"

	# One request for two clicks, the second made while the first waits for
	# its answer: counted from before the first, since its request may reach
	# the server only after the second click.
	serve "$VERSION\n" wait
	before=$(requests)
	b5_click Menu.VersionButton
	b5_dump
	expectButton "$checking" False False "while asking" None
	clickVersionAnyway
	touch "$WORK/go"
	waitUpdate "$UP_TO_DATE" "up to date"
	[ "$(requests)" -eq $((before + 1)) ] && b5_ok "a click while asking asks nothing" \
		|| b5_note "two clicks, one while asking, made $(($(requests) - before)) requests"
	expectButton "$upToDate" True False "the same version" None

	serve '<html>no</html>'
	b5_click Menu.VersionButton
	waitUpdate "$FAILED" "failed"
	expectButton "$failed" True False "garbage" "$ask"

	# A version the parser would take, made too long by the spaces after it,
	# which the parser would skip: only the limit on the length refuses it.
	serve "$NEWER            \n"
	b5_click Menu.VersionButton
	waitUpdate "$FAILED" "failed"
	expectButton "$failed" True False "an answer too long" "$ask"
	grep -q "too long for a version number" "$B5_OUT/run.log" && b5_ok "the log says it was too long" \
		|| b5_note "the log does not say the answer was too long"

	# A newer version under an error status: only the status refuses it.
	serve "$NEWER\n" 404
	b5_click Menu.VersionButton
	waitUpdate "$FAILED" "failed"
	expectButton "$failed" True False "an HTTP error" "$ask"

	# A file saved by an editor that puts a byte order mark in front.
	serve "\xEF\xBB\xBF$VERSION\r\n"
	b5_click Menu.VersionButton
	waitUpdate "$UP_TO_DATE" "up to date"
	expectButton "$upToDate" True False "a byte order mark before the version" None

	serve "$NEWER\r\n"
	b5_click Menu.VersionButton
	waitUpdate "$AVAILABLE" "available"
	expectButton "$available" True True "a newer version" "$newer"
}

# --- 1. English, every state -------------------------------------------------
export PATH="$WORK/stubs:$ORIGINAL_PATH"
freshHome "$VERSION"
start english
grep -q "Not checking for updates" "$B5_OUT/run.log" && b5_ok "the log says the check is off" \
	|| b5_note "the log does not say the check is off"

# The button where the check can ask, and not the label that stands in for it
# where nothing can. It stays clear of the logo, which begins at x 107 in
# menu.png.
b5_dump
[ "$(b5_json "el('Menu.VersionButton')['shown'] and not el('Menu.Version')['shown']")" = True ] \
	&& b5_ok "the button is shown and the label is not" \
	|| b5_note "the button is shown: $(b5_json "el('Menu.VersionButton')['shown']"), the label: $(b5_json "el('Menu.Version')['shown']")"
[ "$(b5_json "el('Menu.VersionButton')['rect'][0] + el('Menu.VersionButton')['rect'][2] <= 103")" = True ] \
	&& b5_ok "the button ends at $(b5_json "el('Menu.VersionButton')['rect'][0] + el('Menu.VersionButton')['rect'][2] - 1"), clear of the logo" \
	|| b5_note "the button reaches $(b5_json "el('Menu.VersionButton')['rect'][0] + el('Menu.VersionButton')['rect'][2] - 1"), into the logo at 107"

# The flashing as drawn, measured below against this: the same button, not
# flashing, the same in every shot - the frame hides the clouds moving behind.
b5_clientOrigin
b5_dump
buttonShots still1 still2 still3
changed=$(mostChanged still1 still2 still3)
[ "$changed" -eq 0 ] && b5_ok "the button not flashing stands still" \
	|| b5_note "the button not flashing changes $changed colour values from shot to shot"
allStates "'Check update'" "'Checking ...'" "'Up to date'" "'ERROR!'" "'UPDATE!'" \
	"'A click asks the website for the newest version.'" \
	"'New version: $NEWER\u00b6A click opens the download page.'"

# The agent string names the version running and the platform.
grep -q "Scherfgen-Software Blocks 5 ($VERSION; Linux)" "$WORK/requests" && b5_ok "the agent string names the version and the platform" \
	|| b5_note "the agent string is wrong: $(tail -1 "$WORK/requests")"

# The flashing as drawn: the button's pixels go on changing, where with the
# same picture standing still they did not.
b5_clientOrigin
buttonShots flash1 flash2 flash3 flash4 flash5
changed=$(mostChanged flash1 flash2 flash3 flash4 flash5)
[ "$changed" -ge 1000 ] && b5_ok "the flashing button changes as it is drawn ($changed colour values)" \
	|| b5_note "the flashing button barely changes as it is drawn ($changed colour values)"

# With an update out, a click opens the download page and asks nothing.
before=$(requests)
b5_click Menu.VersionButton
sleep 1
[ "$(cat "$WORK/opened" 2>/dev/null)" = "https://www.david-scherfgen.de/meine-spiele/blocks-5/" ] \
	&& b5_ok "a click opens the download page" \
	|| b5_note "a click opened \"$(cat "$WORK/opened" 2>/dev/null)\""
[ "$(requests)" -eq "$before" ] && b5_ok "and does not ask again" || b5_note "the click asked again"

# The legal page, in the language of the game, from the menu and from beside the
# update check's box, whose tooltip says what the check sends.
: > "$WORK/opened"
b5_click Menu.Legal
sleep 1
[ "$(cat "$WORK/opened")" -ef "$B5_GAME/legal-en.html" ] \
	&& b5_ok "the menu opens the legal page" || b5_note "Menu.Legal opened \"$(cat "$WORK/opened")\""
: > "$WORK/opened"
b5_click Menu.Options
b5_dump
[ "$(b5_json "'IP address' in el('OptionsPane.Options.UpdateCheck').get('toolTip', '')")" = True ] \
	&& b5_ok "the options say what the check sends" || b5_note "what the check sends is not shown"
b5_shot options
b5_click OptionsPane.Options.Privacy
sleep 1
[ "$(cat "$WORK/opened")" -ef "$B5_GAME/legal-en.html" ] \
	&& b5_ok "and open the legal page" || b5_note "Privacy opened \"$(cat "$WORK/opened")\""
b5_click OptionsPane.Options.Cancel

# The box in the options: OK writes it to config.xml, Cancel takes a tick
# back even when nothing else was touched.
b5_click Menu.Options
b5_dump
[ "$(b5_json "el('OptionsPane.Options.UpdateCheck')['checked']")" = False ] \
	&& b5_ok "the box is clear, as the check is off" || b5_note "the box is ticked although the check is off"
b5_click OptionsPane.Options.UpdateCheckLabel
b5_click OptionsPane.Options.OK
[ "$(config)" = 1 ] && b5_ok "OK writes the tick to config.xml" || b5_note "config.xml says $(config) after a tick and OK"
b5_click Menu.Options
b5_click OptionsPane.Options.UpdateCheck
b5_click OptionsPane.Options.Cancel
b5_click Menu.Options
b5_dump
[ "$(b5_json "el('OptionsPane.Options.UpdateCheck')['checked']")" = True ] \
	&& b5_ok "Cancel takes back a click on the box alone" || b5_note "Cancel left the box cleared"
b5_click OptionsPane.Options.UpdateCheck
b5_click OptionsPane.Options.OK
[ "$(config)" = 0 ] && b5_ok "clearing it and OK writes 0" || b5_note "config.xml says $(config) after clearing and OK"
quit

# --- 2. German, every state --------------------------------------------------
: > "$WORK/requests"
freshHome "$VERSION"
writeConfig '<Language>de</Language>'
start german
allStates "'Update pr\u00fcfen'" "'Pr\u00fcfe ...'" "'Aktuell'" "'FEHLER!'" "'UPDATE!'" \
	"'Ein Klick fragt auf der Website nach der neuesten Version.'" \
	"'Neue Version: $NEWER\u00b6Ein Klick \u00f6ffnet die Download-Seite.'"
: > "$WORK/opened"
b5_click Menu.Legal
sleep 1
[ "$(cat "$WORK/opened")" -ef "$B5_GAME/legal-de.html" ] \
	&& b5_ok "the menu opens the German legal page" || b5_note "Menu.Legal opened \"$(cat "$WORK/opened")\""
b5_click Menu.Options
b5_shot options
b5_click OptionsPane.Options.Cancel
quit

# --- 3. an old version's switch in the user directory ------------------------
# On there unless the player turned it off, so it is no consent to the check:
# this version asks nothing, says once that the check is off, after
# the CRT offer, and deletes the switch with that.
: > "$WORK/requests"
serve "$NEWER\n"
freshHome 1.1.2
writeConfig '<Language>en</Language>'
printf '1 \r\n' > "$B5_PRIVATE_HOME/.update_checker"
B5_KEEP_CRT_OFFER=1
start old-switch
B5_KEEP_CRT_OFFER=""
NOTICE="any('UPDATE_CHECK_NOW_OFF' in t for t in d['toasts'])"
b5_dump
[ "$(b5_json "el('Menu.CrtPane')['shown'] and not $NOTICE")" = True ] && [ -e "$B5_PRIVATE_HOME/.update_checker" ] \
	&& b5_ok "the message waits for the CRT offer, and the old switch with it" \
	|| b5_note "the message did not wait for the CRT offer"
b5_click Menu.CrtPane.Crt.NoThanks
b5_dump
[ "$(b5_json "$NOTICE")" = True ] && b5_ok "then it says that the check is off" || b5_note "no message about the check"
b5_shot notice
[ -e "$B5_PRIVATE_HOME/.update_checker" ] && b5_note "the user directory's .update_checker is still there" \
	|| b5_ok "the user directory's .update_checker is gone"
b5_dump
[ "$(b5_json "d['updateCheck']")" = "$IDLE" ] && [ "$(requests)" -eq 0 ] \
	&& b5_ok "and nothing is asked at the start" \
	|| b5_note "the old switch started a check"
quit
[ "$(config)" = 0 ] && b5_ok "config.xml says 0" || b5_note "config.xml says $(config) after an old 1"
start old-switch-again
b5_dump
[ "$(b5_json "$NOTICE")" = False ] && b5_ok "the message comes only once" || b5_note "the message came again"
quit

# Off there is off here, and nothing to say about it.
freshHome 1.1.2
printf '0' > "$B5_PRIVATE_HOME/.update_checker"
start old-switch-off
b5_dump
[ "$(b5_json "$NOTICE")" = False ] && [ ! -e "$B5_PRIVATE_HOME/.update_checker" ] \
	&& b5_ok "an old switch that was off goes without a message" || b5_note "an old 0 left its file or a message"
quit

# --- 4. the player's own switch ----------------------------------------------
: > "$WORK/requests"
freshHome "$VERSION"
writeConfig '<CheckForUpdates>1</CheckForUpdates>'
start config-on
waitUpdate "$AVAILABLE" "available"
[ "$(requests)" -eq 1 ] && b5_ok "config.xml switches the check on, and it asks once" \
	|| b5_note "$(requests) requests at the start"
expectButton "'UPDATE!'" True True "after a check at the start" \
	"'New version: $NEWER\u00b6A click opens the download page.'"
quit

# --- 5. no curl, no wget -----------------------------------------------------
# Nothing to ask with: the version alone in the corner, the label of before
# 1.2.0, and no box in the options. Nothing says what is missing.
export PATH="$WORK/notools"
: > "$WORK/requests"
freshHome "$VERSION"
start no-tools
b5_dump
[ "$(b5_json "el('Menu.Version')['shown'] and not el('Menu.VersionButton')['shown']")" = True ] \
	&& b5_ok "the label stands in the button's place" \
	|| b5_note "the label is shown: $(b5_json "el('Menu.Version')['shown']"), the button: $(b5_json "el('Menu.VersionButton')['shown']")"
[ "$(b5_json "el('Menu.Version')['text'][0] > 0")" = True ] \
	&& b5_ok "the label holds the version" || b5_note "the label is empty"
# Where the hidden button lies, a click starts nothing. Even a check that could
# not run would show, as an immediate failure.
clickVersionAnyway
sleep 1
b5_dump
[ "$(b5_json "d['updateCheck']")" = "$IDLE" ] && b5_ok "a click where the button would be starts nothing" \
	|| b5_note "a click on the hidden button started a check (state $(b5_json "d['updateCheck']"))"
b5_click Menu.Options
b5_dump
[ "$(b5_json "[n for n in ('UpdateCheck', 'UpdateCheckLabel', 'Privacy') if el('OptionsPane.Options.' + n)['shown']]")" = "[]" ] \
	&& b5_ok "the options' box and what belongs to it are hidden" \
	|| b5_note "the options still show part of the update check"
[ "$(b5_json "[e['path'] for e in d['elements'] if 'curl' in e.get('toolTip', '') or 'wget' in e.get('toolTip', '')]")" = "[]" ] \
	&& b5_ok "no tooltip names curl or wget" \
	|| b5_note "tooltips name curl or wget: $(b5_json "[e['path'] for e in d['elements'] if 'curl' in e.get('toolTip', '') or 'wget' in e.get('toolTip', '')]")"
b5_key Escape
quit

# A player who switched the check on keeps it, though nothing here can ask:
# the box is hidden and not cleared, so OK writes what config.xml said. The
# check at the start fails at once, with nothing to show it.
freshHome "$VERSION"
writeConfig '<CheckForUpdates>1</CheckForUpdates>'
start no-tools-on
waitUpdate "$FAILED" "failed" 5
b5_click Menu.Options
b5_click OptionsPane.Options.OK
[ "$(config)" = 1 ] && b5_ok "OK keeps the player's on, the box hidden" \
	|| b5_note "config.xml says $(config) after OK with the box hidden"
quit

# --- 6. a curl that never answers -------------------------------------------
# The game gives up after twelve seconds and kills it, and a check still
# running when the game quits ends with it.
export PATH="$WORK/hang:$ORIGINAL_PATH"
: > "$WORK/hang.pids"
freshHome "$VERSION"
writeConfig '<CheckForUpdates>1</CheckForUpdates>'
start hang
first=$(head -1 "$WORK/hang.pids")
[ -n "$first" ] && b5_ok "the check started with the game" || b5_note "no check started"
# Given up on wherever the twelve seconds ran out - during the loading screen,
# which does not poll, the menu's first poll finds them over.
waitUpdate "$FAILED" "failed" 20
expectButton "'ERROR!'" True False "given up on" "'A click asks the website for the newest version.'"
# kill -0 on a pid of nothing fails as on one reaped, so both ask for a pid.
if [ -z "$first" ]; then b5_note "no hanging curl to look for"
elif kill -0 "$first" 2>/dev/null; then b5_note "the hanging curl was not killed"
else b5_ok "the hanging curl was killed and reaped"; fi
b5_click Menu.VersionButton
b5_dump
expectButton "'Checking ...'" False False "asking again" None
second=$(tail -1 "$WORK/hang.pids")
[ -n "$second" ] && [ "$second" != "$first" ] && b5_ok "Retry started another" || b5_note "Retry started nothing"
quit
if [ -z "$second" ] || [ "$second" = "$first" ]; then b5_note "no second curl to look for"
elif kill -0 "$second" 2>/dev/null; then b5_note "a check running at the end outlived the game"
else b5_ok "a check running at the end ended with the game"; fi

# --- 7. wget alone ------------------------------------------------------------
export PATH="$WORK/nocurl"
: > "$WORK/requests"
serve "$VERSION\n"
freshHome "$VERSION"
start wget
b5_click Menu.VersionButton
waitUpdate "$UP_TO_DATE" "up to date"
grep -qi "wget" "$WORK/requests" && b5_note "wget sent its own agent string" \
	|| b5_ok "wget asks, with the game's agent string"
quit
export PATH="$ORIGINAL_PATH"

# --- 8. the author's -updatecheckversion ---------------------------------------
# The update check takes the version given for the one running, and nothing
# else does. Given the very version .initialized names, a version check that
# took it too would see no change: the migration must run all the same and
# .initialized must get the real version. Given with a trailing dot, which the
# parser lets pass: shown and sent is the version as it was read.
: > "$WORK/requests"
serve "$VERSION\n"
freshHome 1.1.2
writeConfig '<CheckForUpdates>1</CheckForUpdates>'
B5_ARGS="-updatecheckversion 1.1.2."
start pretend
B5_ARGS=""
waitUpdate "$AVAILABLE" "available"
[ "$(b5_json "el('Menu.VersionButton')['title'] == 'v1.1.2\u00b6UPDATE!'")" = True ] \
	&& b5_ok "the real version offered as an update to the one given" \
	|| b5_note "the button says $(b5_json "repr(el('Menu.VersionButton')['title'])")"
grep -q "Scherfgen-Software Blocks 5 (1.1.2; Linux)" "$WORK/requests" && b5_ok "the agent string names the version given" \
	|| b5_note "the agent string is $(tail -1 "$WORK/requests")"
grep -q "Initializing/Updating" "$B5_OUT/run.log" && b5_ok "the migration ran by the real version" \
	|| b5_note "the migration did not run"
[ "$(cat "$B5_PRIVATE_HOME/.initialized")" = "$VERSION" ] && b5_ok ".initialized has the real version" \
	|| b5_note ".initialized says $(cat "$B5_PRIVATE_HOME/.initialized")"
quit

# --- 9. HTTPS first, then HTTP -------------------------------------------------
# The two tries are told apart by the path in the server's log. First both over
# HTTP, so that the first one's answer can be chosen.
B5_PLAIN_URL="$B5_UPDATE_URL"
export B5_UPDATE_HTTP_URL="${B5_PLAIN_URL%/*}/second.txt"
asked() { cut -d' ' -f1 "$WORK/requests" | tr '\n' ' '; }
: > "$WORK/requests"
serve "$VERSION\n"
freshHome "$VERSION"
start second-try
b5_click Menu.VersionButton
waitUpdate "$UP_TO_DATE" "up to date"
[ "$(asked)" = "/version.txt " ] && b5_ok "an answer to the first try is not asked for again" \
	|| b5_note "after an answer to the first try the server was asked for $(asked)"
: > "$WORK/requests"
serve "$NEWER\n" 404
b5_click Menu.VersionButton
waitUpdate "$FAILED" "failed"
[ "$(asked)" = "/version.txt /second.txt " ] && b5_ok "two tries, and the check has failed" \
	|| b5_note "after two errors the server was asked for $(asked)"
quit

# And with an encryption that does fail: the server speaks none. curl and wget.
export B5_UPDATE_URL="https${B5_PLAIN_URL#http}"
serve "$NEWER\n"
for tool in curl wget; do
	[ $tool = wget ] && export PATH="$WORK/nocurl"
	: > "$WORK/requests"
	freshHome "$VERSION"
	start "no-https-$tool"
	b5_click Menu.VersionButton
	waitUpdate "$AVAILABLE" "available"
	grep -q "^/second.txt Scherfgen-Software Blocks 5 ($VERSION; Linux)" "$WORK/requests" \
		&& b5_ok "$tool asks over HTTP where HTTPS fails" \
		|| b5_note "$tool did not ask over HTTP: $(cat "$WORK/requests")"
	grep -q "over HTTPS failed" "$B5_OUT/run.log" && b5_ok "and the log says so" \
		|| b5_note "the log does not say that HTTPS failed"
	quit
done
export PATH="$ORIGINAL_PATH" B5_UPDATE_URL="$B5_PLAIN_URL"
unset B5_UPDATE_HTTP_URL

b5_finish
