#!/bin/bash
# nocrt.sh - a driver that will not compile the CRT filter's shader: the game
# starts all the same, falls back to SharpFit where config.xml asks for the CRT
# filter, says so in the log, offers the filter nowhere, and does not take it
# back when Cancel in the options reads config.xml again.
#
#   LinuxBuild/build.sh hooks && LinuxBuild/test/nocrt.sh
#
# The driver is a hooks build's own: with B5_BREAK_CRT set it hands the real
# compiler a shader that is wrong.
set -u
B5_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# A private home, as volume.sh keeps one: the config.xml and the log are this
# run's. No .crt_offered in it, so that the menu would make its offer.
export XDG_DATA_HOME="${B5_NOCRT_XDG:-/tmp/blocks5-nocrt-xdg}"
B5_PRIVATE_HOME="$XDG_DATA_HOME/blocks5"
rm -rf "$XDG_DATA_HOME"
mkdir -p "$B5_PRIVATE_HOME"
printf 1.2.0 > "$B5_PRIVATE_HOME/.initialized"
echo "<Config><Upscaler>Crt</Upscaler></Config>" > "$B5_PRIVATE_HOME/config.xml"
export B5_BREAK_CRT=1

source "$B5_HERE/harness.sh"
trap b5_stop EXIT

b5_expectFilter()   # $1 what that means
{
	b5_dump
	[ "$(b5_json "d['filter']")" = SharpFit ] && b5_ok "$1" \
		|| b5_note "$1 - the filter is $(b5_json "d['filter']")"
}

b5_start
b5_waitForState GS_Menu
b5_expectFilter "the game starts, with SharpFit in the CRT filter's place"
grep -q "Could not compile the Crt shader" "$B5_PRIVATE_HOME/log.txt" \
	&& grep -q "broken" "$B5_PRIVATE_HOME/log.txt" \
	&& b5_ok "log.txt has the compiler's message" \
	|| b5_note "log.txt does not say why the shader failed"
b5_expectShown Menu.CrtPane false

b5_click Menu.Options
b5_expectShown OptionsPane.Options
b5_dump
[ "$(b5_json "[el('OptionsPane.Options.' + n)['active'] for n in ('Crt', 'CrtSettings', 'Smooth')]")" = "[False, False, True]" ] \
	&& b5_ok "the options grey out the CRT filter and its settings, and nothing else" \
	|| b5_note "the CRT filter can still be picked in the options"
b5_shot nocrt-options
# By position: b5_click takes nothing that is greyed out.
for name in Crt CrtSettings; do
	b5_dump
	b5_clickAt $(b5_json "'%d %d' % (el('OptionsPane.Options.$name')['rect'][0] + 8, el('OptionsPane.Options.$name')['rect'][1] + 8)")
done
b5_expectShown OptionsPane.CrtOptions false
b5_expectFilter "and a click on either does nothing"

b5_click OptionsPane.Options.Smooth
b5_click OptionsPane.Options.Cancel
b5_expectFilter "Cancel, with config.xml still asking for the CRT filter, gives SharpFit"

b5_finish
