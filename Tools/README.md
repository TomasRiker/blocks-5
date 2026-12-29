# tools

Three check scripts for working on the tree. Two of them need nothing but
Python 3 and run in seconds.

## verify.py

Static checks. They look for the sort of mistake that appears silently while
editing and that neither the compiler nor a look at the diff will find.

    python3 Tools/verify.py            everything
    python3 Tools/verify.py --list     the names with one line of explanation
    python3 Tools/verify.py --only gui_paths
    python3 Tools/verify.py --quiet    the summary only

Exit code 1 as soon as anything is reported.

| check | what it checks |
| --- | --- |
| `encoding` | Pure ASCII and LF in the sources, scripts and pages - LinuxBuild's and Tools' too - and in what the web build serves, UTF-8 and LF in the two legal pages, CRLF in the shipped texts and in every `.bat`, and in those texts ASCII, or UTF-8 with a byte order mark and no character beyond Latin-1. |
| `project_files` | A new source file must be in the `.vcxproj` and in its `.filters`. |
| `hooks_layout` | No `BLOCKS5_TEST_HOOKS` conditional in a header - the define reaches two translation units, so a member behind it gives its class two sizes. |
| `render_layers` | A render layer is named, never a number. |
| `layer_bits` | A subclass adds its render layers with `\|=`; it does not replace the bits its base set. |
| `raw_gl` | Every `gl*`, `glu*` or `glExt*` call stands in a file that owns raw GL (`RAW_GL_FILES`), and every owner still holds one. |
| `direct_gl_scope` | In `texture.cpp` and `engine.cpp`, a raw call stands in a block that declared a `Renderer::DirectGL` before it. |
| `shader_names` | No name in a shader is a word that some version of GLSL, HLSL or Cg reserves: a driver may know it and refuse it. |
| `naming` | The filename is the class name in lower case. |
| `version` | The version number lives in five places and must not drift. |
| `gui_paths` | Every element path in the code must exist in a dialog XML. |
| `strings` | Every `$ID` must be in `languages.txt`, in English and in German. |
| `bindings` | Every `%BINDING{...}` must name an action that `main.cpp` registers. |
| `changelog` | The changelogs have the form the game reads, and the same points in both languages. |
| `xml_attrs` | An attribute written and read nowhere is dead weight or a typo. |
| `config` | What `Engine::saveConfig` writes must be read back again. |
| `ctor_init` | Scalar and pointer members that the constructor does not set. |
| `assets` | A filename in the code must exist on disk, spelled exactly so. |
| `sounds` | Every sound `playSound()` names must be preloaded in `loadSounds()`. |
| `sound_volumes` | Every sound in `data/sounds.xml` must exist, with a factor under 1. |
| `style` | Tabs, no space after a keyword, no whitespace at line end. |
| `windows_icon` | The program icon must match `data/window.png`. |
| `font_metrics` | A font's `capTop`/`capBottom` must be where its letters really are. |
| `comments` | English comments - a German line among them is always a leftover. Reads the scripts, the pages and `WebBuild/htaccess` as well as the sources. |

Two of them - `style` and `ctor_init` - judge only what has come in since the
state before the overhaul. Code that already stood there in 2015 and has run
daily ever since is not a finding, and reporting it at every run is how a
check gets ignored. The state compared against is `BASELINE` at the top of
`verify.py`.

`ctor_init` makes one exception to its own leniency: a **pointer** member gets
neither the baseline nor the majority rule, because a pointer left over from
the heap is a crash where a scalar is a wrong number. That is not theory - see
`GS_Game::p_level` in the check's own docstring.

## selftest.py

Proves that the checks find something. A set of checks that always says "ok"
may long since have stopped matching what it looks for without anybody
noticing - the attribute check was inert when it was first written, because
`Attribute(` also matches the tail of `SetAttribute(`, so every written
attribute counted as read.

The script therefore injects, for each check, exactly the fault it is meant to
catch, runs it, and puts the file back byte for byte afterwards. A handful of
cases go the other way (`quiet=True`): they inject a legitimate edit - a flush
hoisted to the top of a function, say - and the check has to stay silent. A
check that reports an honest refactor gets deleted rather than fixed, so that
half is worth testing too.

    python3 Tools/selftest.py

## syntax.sh

Compiles every source of the game with `i686-w64-mingw32-g++ -fsyntax-only`. It
is the only way to put a compiler over the Windows code from here, and it costs
half a minute.

    sh Tools/syntax.sh              all of them
    sh Tools/syntax.sh engine.cpp   only this one

Two files never go through it, `videorecorder.cpp` and `stackwalker.cpp`, which
are left out of the web build for the same reasons. Of `main.cpp` it does not
see the `__try`/`__except` crash handler: only Visual C++ can parse that, and it
sits behind `#if defined(_MSC_VER)`. Nothing has to be checked in for it: the
headers mingw and OpenAL Soft file under other names (`<Windows.h>`,
`<Shlobj.h>`, `<al.h>`) are written as forwarding headers into a throwaway
directory.

Three warnings count as errors: an ambiguous call, which MSVC refuses, an
integer handed to a float, and a double handed to a float. MSVC reports the last
two as C4244 at the project's warning level and this
compiler only under `-Wconversion`. The run fails on a file that has one and
prints the lines; everything else `-Wconversion` says is dropped. What passes is
a conversion of the whole vector, `static_cast<Vec2f>(v)`, or a
`static_cast<float>` of the one value - the conversion written out, which is what
the warning asks for. The double family catches the unqualified `sin`, `cos` and
`floor`: those are the C ones, they take a double, and `sinf` and its cousins are
the spelling that keeps a float a float.

## measure_text_box.py

Where a piece of text sits in a picture, for sizing the invisible buttons that
sit over `menu.png`'s own lettering - the address at the top right and the
Credits line at the foot. Two versions of the picture, one with the text and one
without:

    python3 Tools/measure_text_box.py with.png without.png [x y w h]

The pixels that differ are the text and nothing else, glow and antialiasing
included, which is the extent a button over it has to cover. It prints that box
in the attribute form `menu.xml` wants, with no margin added - the visible
extent is what a click should reach, and a button wider than its word takes
presses from the art beside it. Give the current rectangle as four numbers and
it says what that rectangle clips.

Thresholding one picture cannot do this, and menu.png is why: the address sits
on a background that is dark in places and light in others, so no brightness cut
separates the text from the art under it. The difference does, because the art
under it is the same in both files.

The comparison is of premultiplied colour, and it has to be. A fully
transparent pixel renders the same whatever its RGB says, and two exports of
one picture disagree about what to leave under an alpha of zero - Photoshop's
matte is white where the game's own file has the navy it was composited over. A
plain RGBA difference calls those pixels changed and drags the box out to cover
them; the script says how many it ignored on that ground, and a large number
there means the two files came out of different exporters rather than that the
text is large.

It was checked against an answer that was already known - the Credits line,
whose first rectangle was 55x22 - and reported the pixels of it that fell
outside, to the right and below. Both of `menu.png`'s invisible buttons were
sized with it, and both were wrong before: the Credits line by eleven per cent
of the word, the address by four rows of its own glow.

## windows/

The game and its setup on a real Windows. GitHub runs them for every pull
request that changes something they look at, and by hand under *Actions*,
*Windows*, *Run workflow* (`.github/workflows/windows.yml`): it builds the game,
the setup and the Zip with Visual Studio 2022, which is what players get, and
tries these same files on Windows Server 2022, Windows Server 2025 and Windows 11. What
Visual Studio 2026 builds is tried on Windows Server 2025.

    python installer.py SETUP STAGE MESA             the setup
    python play.py start  STAGE --mesa MESA          the game as it ships
    python play.py menu   STAGE --mesa MESA --hooks EXE
    python play.py levels STAGE --mesa MESA --hooks EXE

`installer.py` installs the game for a new player and over a 1.1.2 that has been
played, page by page, starts it from the last page, which shows what is new only
in the second case and only until it is closed, and uninstalls it. It also puts the
update over a 1.0.4, whose folder holds the player's own files. `play.py start` needs no test
hooks: the window without a graphics driver, the one after a crash, a first
start in the fullscreen, F11, F12, Alt+Return and the legal page. `menu` tries
the update check and file names with umlauts through Windows' dialogs, `levels`
the recordings of 1.1.2 and every level of the campaign. Each says at its head
what the arguments are.

STAGE is the game's folder as `stage.bat` makes it, on GitHub the unpacked Zip.

A run leaves the setup, the Zip, its pictures and its logs at the foot of its
page for a week. `build-v143` and `build-v145` hold all that was built, the exes
with the test hooks and `blocks5.pdb` included.

They need nothing but Python, and a machine to themselves: they send real keys
and clicks, delete `Documents\Blocks 5` and uninstall the game. So they refuse
to start anywhere but on GitHub, unless `B5_THROWAWAY=1` says that the machine
is one to throw away.

## draft_release.sh

What `.github/workflows/downloads.yml` runs for a version's tag, once everything
is built and tried: it makes the draft of a GitHub release, with the English
changelog as its text and the files players download. A second run for the same
tag replaces the files as long as the release is a draft, and leaves a published
one alone.

## On GitHub

`.github/workflows/checks.yml` runs `verify.py`, `selftest.py` and `syntax.sh` for
every pull request, and `linux.yml`, `web.yml` and `windows.yml` the tests of the
game (`.claude/rules/testing.md`).

## What else runs

    LinuxBuild/build.sh         compiles and links the native build
    LinuxBuild/build.sh hooks   the same with the test hooks, into build-test/
    LinuxBuild/test/smoke.sh    drives the native build through the GUI
    LinuxBuild/test/frames.sh   twenty named scenes as byte-reproducible PNGs
    WebBuild/build.sh           compiles and links the browser build
    WebBuild/build.sh hooks     the same with the test hooks, into build-test/
    WebBuild/test/smoke.js      drives the browser build through the GUI

See `LinuxBuild/README.md` and `WebBuild/test/README.md`.

`frames.sh` is the oracle a rendering change is checked against: run it before
and after and compare the bytes, rather than arguing that nothing can have
moved. It also reads the game's log at the end, which is where a hooks build
reports a GL state record that disagrees with what OpenGL is really holding.


Generators
----------

Two of the scripts here make a file that ships rather than checking one; both
are stdlib only:

    python3 Tools/make_ico.py Blocks5/data/window.png Blocks5/src/icon1.ico
    python3 Tools/make_ico.py --disc 8,568,64 Blocks5/data/buttons.png ShowUserDir/showuserdir.ico

`make_ico.py` builds the program icons for Windows, the game's and
ShowUserDir's; the `.ico` files are committed, because the Windows build runs
no Python, and the `windows_icon` check is what keeps them current.

    python3 Tools/archive_current.py ARCHIVE SCRIPT --in DIRECTORY PATTERN ...

`archive_current.py` tells `zip_data.bat`, `zip_skins.bat` and `zip_campaign.bat`
whether an archive already holds just what packing would put into it, so that
`Build.bat` packs only what changed. `find_python.bat` is how those three look
for Python, and without it they pack every time.

    python3 Tools/strip_comments.py --out DIRECTORY Blocks5/data

`strip_comments.py` puts the XML files and `languages.txt` without their
comments into a staging directory, and that is what gets packed - the notes in
the dialogs and in the string table stay in the sources and are nobody's
business who opens `data.zip`. `pack.sh` and `zip_data.bat` call it of their own
accord; calling it by hand is only needed to look at the result. Unlike
`make_ico.py` it therefore runs under Windows too - and where Python is missing,
both packing scripts say so and pack those files as they stand instead of
stopping the build.

Each format has its own rule and its own check afterwards. An XML comment goes
only if it has its lines to itself, and the tree of tags, attributes and text is
compared before and after. In `languages.txt` a line beginning with `//` goes
whole, and the string table `Engine::loadStringDB` would build is compared
before and after - the blank lines around a comment stay, because that parser
counts them. Any other text file is copied through untouched: a skin's
`password.txt` is one of those.

A comment is removed only if it has its lines to itself. That is not a matter
of tidiness: a level stores one tile id per character inside `<Row>`, so `<!--`
would be the tiles 60, 33, 45, 45 - to a parser the start of a comment like any
other. A row of tiles always has data before it on its line, a comment in a
dialog never does. One written after something else on the same line is
reported and kept in the archive.


Sounds
------

Every effect has its .wav source beside the .ogg that ships, in
`Blocks5/data` - `pack.sh` takes only the `*.ogg`. Change a .wav and the .ogg
has to be produced again:

    python3 Tools/encode_sounds.py            everything out of date
    python3 Tools/encode_sounds.py ricochet   only this one
    python3 Tools/encode_sounds.py --force    all of them, out of date or not

The script passes `-fflags +bitexact`, which makes the file a function of the
.wav and of libvorbis. Without it the Ogg muxer draws a random stream serial,
which stands in every page header and goes into every page's checksum - eight
bytes a page changed on every run, for the same audio - and ffmpeg writes its
version into the comment header. So a re-encode of an unchanged .wav writes the
bytes already there, and a run in a fresh clone, whose checkout leaves the
files' times in no useful order, changes nothing git can see. Only what is
older than its .wav is re-encoded all the same, which saves the time.

A sound made with Adobe Firefly keeps the link to its Content Credentials: the
script copies it from the .wav's XMP chunk into the .ogg's comments, as
Adobe's terms forbid removing them.

The script encodes **one to one**, with no level change. 96 kbit/s is what the
greater part of the stock carries; less is a trap for short effects. At
45 kbit/s the encoder smears a transient far enough that the decoder is
decibels out - `thunder.ogg` came out 4.9 dB below its source - and the
quantisation noise of the last long block (2048 samples, 46 ms) still stands
at -46 dBFS at the end of the file instead of at -88. But libvorbis does not
accept 96 at every sample rate: at 11025 Hz mono it stops at 48, hence the
search downward instead of a fixed number.

**Where a sound should play quieter, that stands in `Blocks5/data/sounds.xml`**
and is applied at playback, not at encoding. The .wav thereby stays the
unaltered source at full resolution, the .ogg is reproducible, and the encoder
gets the full level for the same computational load. A factor baked into the
.ogg would live only in the compressed file, and since the .wav beside it stays
loud, the next re-encode loses the intent - eight files were exported that way,
and re-encoding them from their sources would have made them up to 6.8 dB
louder. The `sound_volumes` check keeps the table and the stock in step.

Two things belong in the .wav itself, not in the encoder and not in the table.
The endpoints must lie on zero - a half cosine of 5 ms in and out, and
correspondingly less for very short sounds. **A sound that runs in a loop gets
no fade**, because there the end is the beginning: conveyorbelt, elevator, gas,
laser, mask, rain, thunderstorm, toxic. And a DC offset has to go: it costs
headroom, it clicks at both ends, and where an envelope has been laid over it,
it travels with that envelope and so is not even a fixed value that could
simply be subtracted. A 20 Hz high-pass takes it and leaves everything audible
standing - measured, it costs at most 0.8 dB of loudness to ITU-R BS.1770 while
removing up to 6.6 dB of RMS.

**For a looping sound that high-pass has to be convolved circularly.** Such a
sound *is* periodic; convolved linearly, both ends take the filter's transient,
and the step at the seam came out 10 to 12 dB worse than before.

What cannot be repaired this way is clipping: the clipped peaks are gone, and
getting back under full scale would mean lowering the level. Eleven files still
carry it.
