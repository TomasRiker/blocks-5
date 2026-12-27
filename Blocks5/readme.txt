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
        Privacy ... https://www.david-scherfgen.de/stuff/blocks-5/legal-en.html


Where is the Help?
==================
The actual game help is in the game itself. In the main menu, you'll find a
"Help" button. You can also access the help from the in-game menu. Probably, you
won't need the help if you just play the game, because you learn all important
things from the hints that can be found in many levels. However, if you want to
make your own levels, having a look at the help is probably a good idea.


Command Line Options
====================
Blocks 5 understands seven options. Upper and lower case do not matter.

    -windowed      Start in a window.
    -fullscreen    Start in full screen.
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

While playing you can switch between full screen and windowed mode at any time
with Alt+Enter.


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

The others are used under permissive licenses, and are named here with thanks
to the people who wrote them: zlib and TinyXML (zlib license), libogg and
libvorbis (BSD), the Mersenne Twister and StackWalker (BSD), and minih264,
minimp4, stb_image and sigslot (public domain). The BSD notices are in the
"licenses" folder too.

Some of the sound effects were made with Adobe Firefly.


Changelog
=========
1.2.0 ... - The game has a new logo, which a bomb blasts onto the screen at the
            start. The menus and dialogs have redrawn letters, and hint notes
            are written in ink. Rock walls no longer lose their rim at an inner
            corner, walls that can be destroyed have cracks that tell them from
            solid ones, and tiles whose colors did not fit their skin have new
            ones, such as frost in place of moss in the ice levels.

          - Many effects look better:
              - Fires burn with swaying flames under shimmering air, and
                whatever fire or lava destroys goes up in flames. Ice bursts
                into steam instead.
              - Explosions are more fiery and send a ripple through the picture,
                and burning fuses spit sparks.
              - Cannons fire with a flash of flames and sparks.
              - Devils on the hunt are wreathed in flames that trail behind
                them.
              - Lava has soft edges, flows smoothly round bends, steams and
                erupts now and then, and makes the air above it shimmer.
              - Toxic gas drifts in swirling clouds.
              - Teleporters wind whatever they send round a beam of light.
              - The exit opens in a burst of light.
              - Night vision shows red and blue things clearly, which used to be
                almost black in it. Toxic gas and teleporters glow in the dark.
              - Collected items fly to whoever took them, and switches light up
                when thrown.

          - Levels 14, 22, 23 and 27 are laboratories now, with goggles for
            their characters, and play as before. Your own levels can use the
            new skin too: enter blocks_04 as the skin in the level's settings.

          - Blocks 5 now also runs in a web browser, with nothing to install -
            on a phone or tablet too, with an on-screen pad, and as an app on
            the home screen. Your progress and your own files are kept by the
            browser. A native Linux version can be built from the source code.

          - "Manage Files" in the main menu imports, exports and deletes levels,
            campaigns, music, skins and your progress. Import works out by
            itself what a file is, and single levels can now be played straight
            from the level selection.

          - The window can be resized freely and keeps the picture's shape.
            Alt+Enter switches to full screen without changing the screen
            resolution, and the game remembers how you left it. The new
            "Scaling" option replaces HQ2X: sharp or smooth pixels, or a CRT
            monitor with curved glass, scan lines and glow, each to your taste.
            On the CRT monitor, restarting a level rewinds it like a video tape,
            and quitting shrinks the picture to a fading dot, as switching off
            an old monitor did.

          - The graphics engine has been modernized, and drawing is much faster.
            The game no longer spends time on parts of the picture that are
            hidden anyway. Even a laptop from around 2010 shows most levels at a
            steady 60 pictures per second, with the CRT monitor too. The game
            now needs a graphics card that can run shaders - anything made since
            about 2005 - and says so at the start if there is none; on Windows
            that usually means a graphics driver is missing.

          - The game is no longer limited to 50 pictures per second. It draws in
            step with the monitor, so everything moves smoothly on any screen.
            The game itself runs at the same speed as before, and key presses
            take effect no later.

          - Characters, enemies and elevators glide along at an even pace.
            Until now they sped up and slowed down again on every single tile
            of their way.

          - Corners and gaps are easier to take: hold the next direction before
            you get there, and the character walks on and turns as soon as the
            way is free. Until now it stopped until you let go of a key.

          - Drag a character with the mouse to walk it somewhere, and click
            something it stands next to, such as a switch, to work it. Hint
            notes are sheets of paper that unroll with a rustle and go away with
            a click or Space. Ending a pause with a key or a click does nothing
            else.

          - The help and all messages name the keys you actually chose. In the
            level editor, Ctrl+Z now undoes and Ctrl+Y redoes on any keyboard,
            Ctrl+O opens a level, and the transition tool rounds off cave walls
            too and blends two kinds of ground without seams.

          - Screenshots are PNG files, in the browser too. Videos are MP4 files
            and record the game's own sound; the Stereo Mix setup under 1.1.0 is
            no longer needed.

          - The game starts in the language of your system, and the credits can
            be watched from the main menu.

          - Levels 3, 16 and 28 have a new piece of music. The music of the menu
            and the editors has a volume of its own in the options, and picks up
            where it left off rather than starting over each time.

          - The options can be opened in the level editor too: its menu and
            the game's show Options, Help and Quit as round buttons, as the
            main menu does. Quit asks first where the editor's level has not
            been saved, in the editor and in a level played from it.

          - The installer needs neither the Visual C++ runtime nor OpenAL any
            more and works without administrator rights. The game brings its own
            OpenAL Soft, which should end the sound problems some machines had,
            and now also runs on a computer that has no sound output. When you
            plug in or unplug a headset, the sound moves along.

          - The version number at the top left of the main menu is now a
            button that asks the website for a newer version and shows the
            answer. A new version makes it flash, and a click then opens the
            download page. With the box in the options ticked it asks at every
            start, in the background: nothing waits for it, and no window pops
            up. The box starts clear, also for players of earlier versions, whom
            a message tells so once if they had the check on, and the installer
            no longer asks. The options and the main menu link to the
            privacy policy.

          - If something goes badly wrong, a window now shows a text you can
            send to the author by e-mail, with everything needed to find the
            cause.

          - Well over a hundred fixes. Damaged or foreign levels, campaigns,
            skins and music no longer crash or freeze the game, and a missing
            skin or piece of music is reported instead of passing in silence.
            On a slow computer, no quick key press gets lost any more, and an
            item no longer stays behind when a character turns away quickly.
            With two opposite arrow keys held, the one pressed last counts.

1.1.2 ... - Joystick hats can now be used to play the game.

          - Recompiled all libraries with Visual C++ 2013.

1.1.1 ... - The default key for screenshots is now F11.

          - Added default secondary keys for some actions.

          - Added a "Donate" button in the main menu.

1.1.0 ... - The game now stores levels and user content in the user's "My
            Documents" directory. Therefore, the game can be run without
            administrator privileges.

          - In-game videos can now be recorded with the F12 key. Press it again
            to stop recording. The videos are recorded to the new "videos"
            directory. You find it inside the new directory mentioned above.
            Important: first choose the correct recording source in the Windows
            sound settings as the default recording source (should be named
            "Stereo Mix" or "What you hear").

          - Keys for mute, screenshot and video recording can now be configured
            in the options dialog.

          - Improved drawing performances of lasers and light barriers. Due to
            some strange ATI driver bug, this could get very slow before.

          - Added a "Quit" button to the in-game menu and the editor menu for
            better usability.

          - Improved the GUI behavior for better usability. For example,
            dragging scrollbars is now easier because the cursor is now allowed
            to leave the scrollbar while dragging.

          - Added numpad keys as default secondary keys for movement.

          - Fixed a bug where the game would crash when one character dies and
            another one is standing on a hint object.

          - Fixed a bug with screenshots not working on some machines.

          - Changed the naming of screenshots to include the current date and
            time.

          - General performance optimizations.

          - Re-colored the title screen.

          - Changed installer to ask for automatic updates.

          - Changed installer to ask before installing Visual C++ runtime and
            OpenAL.

          - Updated all libraries to their latest versions.

1.0.7 ... - Automatic update checking can now be disabled.

          - Changed level 3, which was too difficult.

1.0.6 ... - The game should now run smoothly on an ATI graphics card under
            Windows Vista.

          - Overall performance optimizations.

1.0.5 ... - Key presses are now buffered, which makes controlling the player
            easier.

          - Fixed a bug where hint texts would sometimes disappear or be
            displayed incorrectly.

          - Fixed a potential crash.

          - The -audioDeviceID command line argument now works correctly.

          - Some performance improvements.

          - Added this file.

1.0.4 ... - ???

1.0.3 ... - Made the controls configurable (primary and secondary keys for all
            actions).

          - Joysticks and gamepads can be used now.

          - Changed the way the player moves.

          - Added a hotel in level 9.

          - Changed some key shortcuts due to the new input system.

          - Empty campaigns can't be saved any more.

1.0.2 ... - Added a text in the level selection screen that tells the player
            which levels can be played next.

          - Changed the application item.

1.0.1 ... - Fixed a bug where bombs would disappear.

          - The game now checks for new versions at startup.

1.0 ..... - Initial release.