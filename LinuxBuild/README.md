# The Linux build

Blocks 5 runs natively under Linux. It is the same source as under Windows and
in the browser - the difference sits in `#ifdef` branches in eight of the
game's `.cpp` files and in this one translation unit here.

## Building

    sudo apt install build-essential libsdl1.2-dev libopenal-dev libgl1-mesa-dev

    LinuxBuild/build.sh              incremental
    LinuxBuild/build.sh clean        from scratch
    LinuxBuild/build.sh run          build and start

Everything else - zlib, minizip, libogg, libvorbis, TinyXML, stb, minih264,
shine, minimp4 - comes out of `Blocks5/libs`, exactly as in the Windows and the
browser build. All three therefore compile the same code.

The game has to run out of `Blocks5/`, because it opens `data.zip` relative to
the working directory. `build.sh run` does that; by hand:

    cd Blocks5 && ../LinuxBuild/build/blocks5 -windowed

Where there is no `data.zip` it looks in the program's own folder, since a
desktop starts a double-clicked program in the player's home folder.

`data.zip`, `levels/skins/*.zip` and `levels/campaigns/blocks.zip` are build
products and are not in Git; without the first two the game does not start, and
without the third it starts with no campaign to play. `Blocks5/pack.sh` builds
them all - zip_data.bat, zip_skins.bat and zip_campaign.bat in one script, with
the distribution's 7za and optipng instead of the ones in `Tools\`. 7za and not
the more obvious `zip`: Info-ZIP writes an encrypted entry differently - bit 3
of the general purpose flags, the data descriptor, and the time of day rather
than the CRC for the check byte of the encryption header - and although the game
reads either form, the archive that comes out here should be the one the Windows
build produces:

    sudo apt install p7zip-full optipng
    Blocks5/pack.sh                 everything
    Blocks5/pack.sh data            data.zip only
    Blocks5/pack.sh campaign        levels/campaigns/blocks.zip only
    Blocks5/pack.sh --optipng       and squeeze the PNGs first

**SDL 1.2 today is sdl12-compat**: Debian, Ubuntu and Fedora ship the
reimplementation of the 1.2 interface on top of SDL 2 under `libsdl1.2-dev`.
That is exactly what a player gets, and that is what this is tested against.
The real SDL 1.2.15 does lie in `Blocks5/libs`, but only with the Win32 part
that the Visual Studio project compiles.

## The Zip for players

    LinuxBuild/package.sh            needs Docker and the archives of pack.sh

leaves `blocks-5-<version>-linux.zip` in `LinuxBuild/build-package`. A game that
`build.sh` builds on one distribution need not start on another: an older one's C
library is too old for it, and SDL and OpenAL are missing on most desktops. So
`package.sh` builds in a container of an older system and puts those libraries
into `lib/` beside the game; its head says which, and why those. GitHub makes the
Zip for every pull request and every merge (`.github/workflows/linux.yml`), starts
it on four distributions and runs the tests below with its libraries:

    LinuxBuild/test/package.sh LinuxBuild/build-package/*.zip almalinux:8 archlinux:latest

A file that `Blocks5/stage.bat` gains for the Windows Zip has to be added to
`package.sh` as well, unless it is of use on Windows alone.

## What is in here

    build.sh            the build
    package.sh          the Zip for players, built in a container
    linux_window.cpp    the fullscreen switch, an X event's time, and the end of the
                        game where the X server goes away
    linux_window.h      their interface, with no Xlib in it
    test/harness.sh     start the game and drive it by element names
    test/smoke.sh       one round through the GUI
    test/drag.sh        the mouse gestures on the field, a drag and a click
    test/undo.sh        the level editor's undo list, one step per change
    test/transition.sh  the level editor's transition tool on ground and cave wall
    test/touch.sh       a finger's near misses, and a list it drags
    test/update.sh      the update check against a server of its own (curl and wget)
    test/dialogs.sh     the Manager's file dialogs, through a zenity of its own
    test/record.sh      a video's sound, through a PulseAudio server of its own
    test/volume.sh      the effects, game music and menu music sliders
    test/nocrt.sh       a driver that will not compile the CRT filter
    test/nosound.sh     a machine without a sound output, and -nosound
    test/lostsound.sh   an output that goes away or changes while playing
    test/fatal.sh       missing and damaged files, a crash, and the window for them
    test/whatsnew.sh    what the menu shows after an update, and in which order
    test/quit.sh        Quit in the editor and in a level played from it, and an
                        X server that goes away under the game
    test/logic.sh       whether levels still run like 1.1.2, to the tick
    test/logic/         the levels for that, and what 1.1.2 did in them
    test/frames.sh      twenty named scenes as byte-reproducible 640x480 PNGs
    test/repeat.sh      whether those come out the same twice
    test/particles.sh   how many particles are alive at once, level by level
    test/package.sh     the players' Zip in containers of other distributions
    test/particle_stress.xml  nine bombs standing in fire, for the worst case

`linux_window.cpp` is a file of its own for one reason: `<X11/Xlib.h>` makes
`Font`, `Window`, `Screen` and `Cursor` type names of its own, and the game has
classes called the same. Included in `engine.cpp`, the next line with a `Font*`
in it no longer compiles. Everything Xlib-specific therefore stays in here.

## What is different from Windows

- **The user directory** is `$XDG_DATA_HOME/blocks5/`, failing that
  `~/.local/share/blocks5/`, instead of `My Documents\Blocks 5\`.

- **Fullscreen** goes through the window manager. Under Windows the game sets
  the window style to `WS_POPUP` and the size to the screen; under X11 a
  program does not put its own window into fullscreen - it tells the window
  manager that it wants one, with a `_NET_WM_STATE` message (EWMH). The
  manager decides on size and position, sends a ConfigureNotify, and SDL turns
  that into an `SDL_VIDEORESIZE` that `handleResize()` picks up - the same way
  as dragging the window border. SDL's flags are touched as little as under
  Windows: an `SDL_FULLSCREEN` would have `X11_SetVideoMode` rebuild the window
  and take the GL context with it.

- **The file dialog** is `zenity` or `kdialog`, whichever is installed. That
  saves GTK and Qt as a dependency. With neither there the Import button does
  nothing and one line in the log says why.

- **The import runs alongside**: `popen()` gives a pipe that `pollImport()`
  reads tick by tick, keeping the window drawing while the dialog is open. The
  export cannot do that - `doExport()` delivers its result at once, which is
  how `transfer.h` declares it - and therefore stops the game like the modal
  dialog under Windows.

- **The update check** runs `curl` or `wget` instead of bringing an HTTPS
  client of its own, as a process of its own that the menu asks once a tick,
  so nothing waits for it. Where HTTPS fails it asks once more over plain
  HTTP. It is off unless the box in the options dialog
  says otherwise (`<CheckForUpdates>` in `config.xml`), and the version button
  at the top left of the menu asks on a click either way. Where neither tool
  is installed, the box is hidden and the menu shows the version alone, as a
  plain label, in the button's place.

- **No crash handler.** The one under Windows is SEH, and that does not exist
  here.

- **The audio capture for videos** goes through PulseAudio instead of WASAPI:
  `@DEFAULT_MONITOR@` is the source that listens in on what the default sink is
  putting out. PipeWire does just as well with `pipewire-pulse`. libpulse is
  loaded at runtime rather than linked against - the build needs no
  libpulse-dev, and where no PulseAudio runs the videos stay silent as before.

## Upper and lower case

The game looks files up by name, and under Linux the case has to match - inside
`data.zip` as much as outside it. The archive lookup hands `unzLocateFile` a
case sensitivity of 0, which means whatever the operating system does: `strcmp`
here, a case-insensitive compare under Windows. Measured against the shipped
`data.zip`, `buttons.png` is found and `Buttons.png` is not. And the loose
files - the player's own levels, skins, and the development mode with
`fs.pushCurrentDir("data")` - lie on a filesystem that tells `Sprites.png` and
`sprites.png` apart, where Windows does not. Anyone building under WSL should
do it out of the ext4 filesystem (`~`) and not from `/mnt/c`: DrvFs is
case-insensitive by default and hides exactly these mistakes.

## Testing

    LinuxBuild/build.sh hooks && LinuxBuild/test/smoke.sh

Starts Xvfb and openbox, runs the game inside them, clicks through menu,
options, the CRT sliders and the Manager, starts a level and checks Escape
there, opens the options and the help from the game's menu and the level
editor's, switches into fullscreen and back, triggers a screenshot and quits
through Escape.

`B5_SHOTS` says where the images go (default `/tmp/blocks5-smoke`). **That
directory is deleted and created afresh at the start** - so name one of your
own, and not a directory with anything else in it.

### The editor's undo list

    LinuxBuild/build.sh hooks && LinuxBuild/test/undo.sh

Works the level editor's tools, keys and dialogs, most of them once changing
the level and once changing nothing, and reads the undo and redo depths the
hook reports after each: a change is one step however many cells it touched,
and nothing changed is no step and leaves the redo list standing.

### The editor's transition tool

    LinuxBuild/build.sh hooks && LinuxBuild/test/transition.sh

Loads a level of its own into the editor, strokes the transition tool over its
sand areas and rock masses and saves it under another name: each shape has to
come out as the rows the script lists, nothing outside them may change, and a
second stroke over a finished edge leaves no undo step.

### A finger

    LinuxBuild/build.sh hooks && LinuxBuild/test/touch.sh

There is no touchscreen here, so the harness lends the game a finger:
`B5_FINGER=1` makes every press of a hooks build a finger's, with a reach of
16 game pixels whatever the window's size. Sweeps ask the picker about every
few pixels of the menu, the options, the Manager and the level editor and hold
each answer against the rules `GUI::pickTouchTarget` must keep; real presses
then try each case by name - a near miss, a wobble, a slide away, a greyed-out
button's neighbour, a slider dragged beside its bar, a finger landing under a
title bar, a tap between two buttons, the level beside a button, a stroke
started under the level, a held button a menu then covers, and a character
taken hold of from the status bar in a level the script writes. A third start
drags the campaign editor's list of levels, made long with levels the script
writes: a drag scrolls it to the pixel and selects nothing, a tap selects, a
flick glides on and a finger put on it stops it; and the campaign's
description, a multi-line edit box, scrolls under a drag and takes a tap's
caret. A last start without the finger shows that a mouse is as exact as
before, and that it still selects on the press, in a list and in a text, and
scrolls nothing by dragging.

### A video's sound

    LinuxBuild/build.sh hooks && LinuxBuild/test/record.sh

Brings a PulseAudio server of its own with a null sink and plays a tone into
it, records two videos with F12 and reads them back with ffmpeg: the game's
capture stream is open while a video is made and at no other time, and the
sound starts with the picture, runs without a gap and is as long. Needs
pulseaudio, pactl, pacat and ffmpeg.

### Without the CRT filter

    LinuxBuild/build.sh hooks && LinuxBuild/test/nocrt.sh

Starts with `B5_BREAK_CRT=1`, which hands the compiler a wrong shader for the
CRT filter, and with a `config.xml` that asks for that filter. The game has to
start with SharpFit, have the compiler's message in `log.txt`, not offer the
filter in the menu, grey it out in the options with its settings button, and
stay with SharpFit when Cancel reads `config.xml` again.

### Without sound

    LinuxBuild/build.sh hooks && LinuxBuild/test/nosound.sh

Starts under `-nosound`, and then with a driver OpenAL Soft does not know, so
that it has no output to open. The game has to start all the same, say why it is
silent in `log.txt`, run every level of the campaign for ten seconds of game
time, play a level with everything in it that makes a lasting sound, and quit
as ever.

### After an update

    LinuxBuild/build.sh hooks && LinuxBuild/test/whatsnew.sh

Three players start the game at the same time, each with a home folder of their
own. One updates from 1.1.2 and has to see what is new until the window has been
closed, then the CRT offer, and nothing at the next start.
One has never played and gets the CRT offer alone. One goes through the button
in the help, in German. To look at it: `blocks5 -lastplayed 1.1.2`.

### The window the game gives up with

    LinuxBuild/build.sh hooks && LinuxBuild/test/fatal.sh

Takes away or damages the game's own files, one kind at a time, and lets it
crash. Each has to end the game with a window that holds a whole mail to the
author, log included, which a `zenity` of the test's own reads. A level of
somebody else's with a missing or damaged skin and track has to be played all
the same. To look at the real window: `blocks5 -simulateerror`, or
`-simulatecrash` for a real crash after five seconds.

### An output that goes away

    LinuxBuild/build.sh hooks && LinuxBuild/test/lostsound.sh

Brings a PulseAudio server of its own, kills it under the game while a level is
played, as if a headset were unplugged, and starts it again. The game has to go
on without it, and with it the level's sounds and the music: those that played
before, those of a level started again meanwhile, and the menu's. Needs
pulseaudio, pactl and pacat.

Before that, a second output becomes the default while the first is still
there, as if a headset were plugged in, and the sounds have to move there. An
OpenAL Soft before 1.24 cannot tell the game, and this part is left out then.

### The volumes

    LinuxBuild/build.sh hooks && LinuxBuild/test/volume.sh

Starts from a `config.xml` as 1.2.0 wrote it, with one music volume, and reads
the gain of the music playing off the hook: the menu takes the old volume
over, each music slider turns its own kind of track as soon as it moves and
leaves the other alone, OK writes both, Cancel takes a moved one back, the
level selection and the editor play the menu's music at the menu's volume and
a level its own at the game's, the mute key silences the menu's too, a second
start reads both back, and with no `config.xml` at all both start at 100.

### Quitting from the editor

    LinuxBuild/build.sh hooks && LinuxBuild/test/quit.sh

Presses the round Quit in the level editor's menu and in the menu of a level
played from it. Where the editor's level holds changes not saved, it has to
ask first, and No and Escape leave everything standing; Yes quits, and so does
Quit at once where there is nothing to lose. Each quit is a start of its own.
The last one has the CRT filter on: the tube goes dark before the game ends, and
Alt+Return does nothing meanwhile.

### The logic, to the tick

    LinuxBuild/build.sh hooks && LinuxBuild/test/logic.sh

Steps the levels in `test/logic` without a picture, a few seconds for all of
them, and compares every change in every tick with what the released 1.1.2 did
there: what moved where, appeared, vanished or switched. Worth a run after
any change to an object, to `level.cpp` or to the circuits, since players'
levels are timed to the tick. `test/logic/README.md` says what each level is
there for and how to record another one from the real 1.1.2 in Wine.

### Counting particles

    LinuxBuild/build.sh hooks && LinuxBuild/test/particles.sh

Walks the select screen's level previews - which run the level for real, rain,
fire and lava included - and reports the largest number of particles one system
has had to draw in each. That number is what sizes `VERTEX_BUFFER_SIZE` in
`ParticleSystem`; above it, `render()` splits the frame into more than one
`glDrawArrays`.

It writes its own `config.xml` first, because the detail setting decides the
particle density and a measurement at anything but the highest says nothing.
`B5_DWELL` is the seconds spent in each preview (5), `B5_LEVELS` how many
campaign levels to walk (42).

The single levels come last, and their first entry is `particle_stress.xml`,
which the script copies into the player's level folder: nine bombs each
standing in a fire, in a field of destructible brick, so that the whole level
detonates in the first tick. Its title begins with `!!` so that the title sort
puts it first and `Home` reaches it without anybody having to read the screen.

The order inside the measurement is what makes it mean anything: clear the
peak, *then* load the level, then dwell. A level that throws its whole load in
the first tick has peaked and gone before a clearing dump placed after the load
would run.

Clicks go to element names and not to coordinates. The test hook from
`Blocks5/src/testhooks.cpp` - the same one the browser uses - puts the GUI tree
with every element's window coordinates down as JSON and answers who would get
a click on a point. Because the browser has JavaScript for that and there is no
such channel here, the request goes in a file: the test writes
`$B5_TEST_DIR/request`, the game reads it once per logic tick and puts the
answer down beside it.

What that is worth shows in the test's first click: on the very first start
`Menu.CrtPane` covers everything, and a click on the middle of `Menu.Options`
lands on the pane. A screenshot does not show that.

**`xwininfo` says where the cursor goes, not `xdotool`.** Under openbox the
game's window sits in a frame, and `xdotool getwindowgeometry` reports that
frame's corner; the title bar therefore shifts every click down by its own
height. On the finger-sized buttons of the main menu that never shows -
measured ten game pixels, and the buttons are eighty high. On the 18-pixel-high
*CRT settings ...* every click missed, with no error message: the hit query
reckons in game coordinates and was satisfied, only the mouse stood somewhere
else. `xwininfo -id` names the absolute corner of the content itself, and after
that it is right to a pixel.

And one thing about keys: what the GUI reads (Escape, Alt+Return) comes as an
SDL event and has to be tapped - `SDL_EnableKeyRepeat(140, 60)` turns a held
Escape into six. What is bound to a named action (F11 and the rest) is read by
`Engine::updateVKs` as held, once per logic tick, from the input played out for
that tick, which holds even a quick tap for one. `b5_key` and `b5_hold` in
`harness.sh`.
