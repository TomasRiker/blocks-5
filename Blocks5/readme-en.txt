 ____  _            _          _____
|  _ \| |          | |        | ____|
| |_) | | ___   ___| | _____  | |__
|  _ <| |/ _ \ / __| |/ / __| |___ \
| |_) | | (_) | (__|   <\__ \  ___) |
|____/|_|\___/ \___|_|\_\___/ |____/

== Bob's Amazing Adventures == v1.2.0

    by David Scherfgen
        Website ... https://www.david-scherfgen.de/meine-spiele/blocks-5/
         E-Mail ... d.scherfgen@googlemail.com
    Legal Notice and Privacy Policy:
                    https://www.david-scherfgen.de/stuff/blocks-5/legal-en.html


Where is the Help?
==================
The actual game help is in the game itself. In the main menu, you'll find a
"Help" button. You can also access the help from the in-game menu. Probably, you
won't need the help if you just play the game, because you learn all important
things from the hints that can be found in many levels. However, if you want to
make your own levels, having a look at the help is probably a good idea.


What's New?
===========
After an update, the game shows what's new when it starts. The changes in all
versions are listed in changelog-en.txt, and in the game: the help has a
"What's New" button.


Where Are My Files?
===================
Your saved games, settings, screenshots and videos, and the levels, campaigns
and skins you make or add, are not in the game's folder but in one of your own,
which the game creates when it first starts:

    Windows ...... the folder "Blocks 5" in your Documents
    Linux ........ ~/.local/share/blocks5, or blocks5 in $XDG_DATA_HOME

Under Windows, "Show user directory" in the start menu opens it, and so does
showuserdir.exe in the game's folder.


System Requirements
===================
    Windows ...... Windows 7 SP1 or later
    Linux ........ 64-bit x86 with glibc 2.28 or later, which means a
                   distribution from about 2019 on
    Processor .... 2 GHz with SSE2
    Memory ....... 2 GB
    Graphics ..... OpenGL 2.0 with framebuffer objects, for example the Intel HD
                   Graphics of 2010, with a driver for it installed
    Screen ....... 640x480
    Disk space ... 30 MB, plus your screenshots and videos

A laptop from 2010 with a 2 GHz Core i7 and those graphics runs the game
smoothly with high details and the CRT monitor filter. Slower computers may do as
well. If yours struggles, turn the filter off and choose lower details in the
options.


Command Line Options
====================
Blocks 5 understands seven options. Upper and lower case do not matter.

    -windowed      Start in a window.
    -fullscreen    Start in fullscreen mode.
    -nosplash      Skip the logo and the jingle and go straight to the main
                   menu.
    -perf          Show in the bottom corner what the last few hundred frames
                   cost, which is a diagnostic and not a feature. In a browser
                   the same thing is reached by adding ?perf=1 to the address.
                   Ctrl+Shift+F9 then writes the texture atlas pages into the
                   screenshots folder, one PNG each.
    -flushall      Draw every quad on its own instead of collecting a whole
                   render pass into one call. Slower, and only of interest if
                   a graphics driver draws the collected form wrongly. In a
                   browser: ?flushall=1.
    -uncapped      Draw a new picture at every refresh of the screen. Without
                   it, a screen of 200 Hz or more gets one only every few
                   refreshes, still about 100 or more per second, which saves
                   the computer work. In a browser: ?uncapped=1. Under Linux
                   the game always draws at every refresh.
    -nosound       Play without any sound, as the game does by itself on a
                   computer that has no sound output. In a browser:
                   ?nosound=1.

While playing you can switch between fullscreen and windowed mode at any time
with Alt+Enter. The game starts in the mode it was last in, unless one of the
options above says otherwise. Under Windows, the start menu has an entry for
each mode, and so has the game's folder: "Blocks 5 (fullscreen mode).bat" and
"Blocks 5 (windowed mode).bat".


Licenses
========
Blocks 5 is free software: you can use it, study it, change it and pass it on,
under the terms of the GNU General Public License, version 3. The full text is
in LICENSE.txt. The complete source code - the game, every library it is built
from, and the scripts that turn one into the other - is at

    https://github.com/TomasRiker/blocks-5

Three of those libraries are covered by the GNU Lesser (or Library) General
Public License, and this is the notice that license asks for. You may modify
any of them and relink Blocks 5 against your own version; everything you need
in order to do that is at the address above, each library in its own folder
under Blocks5/libs with its own COPYING file. An installed game has
the three texts in its "licenses" folder.

    SDL 1.2.15     LGPL 2.1   compiled into blocks5.exe
    shine          LGPL 2     compiled into blocks5.exe
    OpenAL Soft    LGPL 2     shipped beside it, as OpenAL32.dll

The Linux version has SDL 2 and sdl12-compat (zlib license) in place of
SDL 1.2.15. Both lie in its "lib" folder, and so does OpenAL Soft.

The others are used under permissive licenses, and are named here with thanks
to the people who wrote them: zlib and TinyXML (zlib license), libogg and
libvorbis (BSD), the Mersenne Twister and StackWalker (BSD), and minih264,
minimp4, stb_image and sigslot (public domain). The BSD notices are in the
"licenses" folder too.

Some of the sound effects were made with Adobe Firefly.
