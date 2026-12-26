Blocks 5 - Roadmap
==================

Planned work, roughly in the order it was proposed. An open entry records what is
actually in the way, with the functions and files involved, so the next person
does not have to rediscover it. Nothing here is scheduled.

A finished entry is kept short: what was decided, and the parts that must not be
undone by accident. How things work now is in `CLAUDE.md` and `.claude/rules/`,
and the reasoning about one file's internals lives in that file. The numbers are
stable, because sources and rule files cite them.

Open: 6 (the campaign half), 13, 19, 22 (a try on Windows), 28, 29, 30, 36, 37,
40, 46 (a try on Windows), 61 (a try on Windows), 62 (a try on Windows), 66
(the author's, in gui.psd), 67 (the author's, in the tileset PSDs), 68 and 69.
Item 41 was tried and decided against, and item 65 decided against untried.
Everything else is done.
Sixty-nine entries, and nothing checks this line against the headings below it,
so an item finished and not struck from here goes unnoticed. Read it against them.


1. Auto-detect the user's language on first start  - **DONE**
------------------------------------------------------------
`Engine::detectSystemLanguage` asks the OS (or `navigator.languages`) and answers
only `de` or `en`: of the 349 IDs in `data/languages.txt` exactly one has a `§fr:`
body and one a `§es:`, so detecting `fr` would give an English game with a French
label. It runs only when `config.xml` has no `<Language>`, and nothing ships a
template `config.xml` any more - the one that pinned English before the detection
could run is gone from the tree, the webroot and the installer alike.


2. Replace HQ2X with something that ships as source  - **DONE**
----------------------------------------------------------------
hq2x is gone with its `__asm` probe and the `-hq2x` switch; in its place an FBO
and `sharp-fit`, a twenty-line shader of our own (`u_sharpfit.cpp` carries its
derivation and its verification). The measurement worth keeping: every
edge-directed filter fails on this art. hq2x changed more than 8/255 on 4.85% of a
real frame's pixels for 7.6 ms a frame, because 95% of the picture is airbrushed
rather than flat-shaded and no 3x3 pattern matches; xBR-lv2 flickered text, since
its `step()` thresholds sit exactly where a dialog's semi-transparency nudges the
level behind it by 0-3 levels. Scale2x and a GLSL hq2x share the premise. A
nostalgic look is item 11.


3. Compile every dependency from source  - **DONE**
---------------------------------------------------
Every library is vendored source with a `PROVENANCE.txt`; what is left as a
Windows binary is `libs/bin/OpenAL32.lib`, the import library of the one DLL that
must stay a DLL. SDL_image became `src/img_load.cpp` over stb_image, which also
retired codec DLLs it `LoadLibrary`d and never shipped. ffmpeg 0.8 became
minih264 + shine + minimp4 - H.264 Baseline and MP3 in an MP4, the one
combination native on Windows and Linux (Theora never shipped in any Windows and
Chrome dropped it; AAC has no usable small encoder). Two traps live in those
libraries' `PROVENANCE.txt`: minimp4 could not mux MP3 without the
header-included-twice hook, and minih264 and minimp4 both define a `bs_t`, hence
the two one-line `*_impl.c` files.


4. Build with the newest MSVC  - **DONE**
------------------------------------------
Built and run on v143 and v145. The `.vcxproj` files ask for
`$(DefaultPlatformToolset)` and `Build.bat` passes none unless `/toolset:vNNN`
names one, so a newer Visual Studio needs no change. v120 and v140 have not been
built since the prebuilt libraries went; the `/toolset:` plumbing is the starting
point for whoever tries.


5. Enable a Linux build  - **DONE**
-----------------------------------
`LinuxBuild/build.sh` builds a native binary that plays and passes
`LinuxBuild/test/smoke.sh`. Four answers of its own, each still the shape to
keep: fullscreen asks the window manager with a `_NET_WM_STATE` message and takes
the answer as an ordinary resize (`LinuxBuild/linux_window.cpp`, its own
translation unit because Xlib claims `Font`, `Window`, `Screen` and `Cursor` as
type names); the file dialog is `zenity` or `kdialog`, its answer read off a
pipe; the update check is `curl` or `wget` the same way; and `equalsNoCase()` stays
hand-rolled because `strcasecmp` follows the locale and Turkish has two i's.
Audio capture reads the PulseAudio monitor through a `dlopen`'d libpulse, so the
game starts where PulseAudio is absent. Case sensitivity is a `verify.py` check;
if this is ever tested under WSL, put the tree on ext4, because `/mnt/c` hides
exactly those bugs.


6. Skins in the browser  - **DONE**, and skins that travel with campaigns
-------------------------------------------------------------------------
A custom skin drew black in WebGL until `Texture::applyWrapMode` switched
non-power-of-two textures to `CLAMP_TO_EDGE` - the one set on which `GL_REPEAT`
could never have worked - and only those, since rain, snow and clouds scroll
without bound and need the repeat. It runs on every platform, so a skin does not
tile for its author and clamp for everybody else (`rendering.md`, texture
wrapping).

**Still open: skins in campaigns.** A campaign archive carries its levels and
music but not the skins they reference, so a campaign built on a custom skin
still needs the skin sent separately. `Campaign::save` is built around a
`LevelRef` that knows whether its source is loose or inside an archive; skins
would follow the same shape. The music half was solved differently - a level says
`musicFilename="blocks:music2.ogg"` and borrows a track from the shipped campaign
instead of carrying a copy.


7. Translate all source comments to English  - **DONE**
--------------------------------------------------------
One sweep over 4493 comment lines in 286 files plus the tooling's output and the
READMEs; what German remains is data (`languages.txt`, the inline `"\xA7" "de:…"`
strings, the two word lists in `verify.py`'s `comments` check and the fault
`selftest.py` injects into it). Every source was pure ASCII already, so no
encoding decision was involved. The sweep was proved by reducing every file to
its code tokens before and after: not one byte of code moved, and the web build
stamped the same payload hashes.


8. Rendering performance  - **DONE**, by item 54
------------------------------------------------
This entry named the immediate-mode renderer and the browser's GL emulation as
the cost, and proposed batching the sprites first and a programmable pipeline
after. All of it happened: the sprite batch, then item 54's renderer under
everything, then item 51's atlas under that. What is left of the list is one
unmeasured knob: `WebBuild/build.sh` passes no `-msimd128`, so the shipped wasm
holds no vector instructions at all.


9. Stop needing the Visual C++ redistributable  - **DONE**
-----------------------------------------------------------
All three projects build with `/MT`, SDL is compiled in, and `vcredist_x86.exe`
with its installer task is gone. `OpenAL32.dll` is the only DLL beside the
executables and imports only `msvcrt.dll`, which is part of Windows; nothing
allocates on one side of that boundary and frees on the other, because the game
calls only core AL/ALC entry points.


10. A window that behaves like a window  - **DONE**
---------------------------------------------------
Resizable with a kept aspect ratio and black bars, fullscreen by Alt+Return, the
filter switchable in the options. The FBO from item 2 is what makes all three
cheap: the game always renders 640x480 offscreen, so every hardcoded coordinate
stays valid and only the final blit's rectangle changes. Two rules must not be
undone, both argued in `window.md`: SDL's video flags stay `SDL_OPENGL |
SDL_RESIZABLE` for the life of the process, because any other flag runs
`WIN_GL_ShutDown` and takes every texture and the FBO with it, so fullscreen is a
Win32 style flip behind SDL's back; and video and screenshots read
`GL_COLOR_ATTACHMENT0` at 640x480, never the window. Drawing while the border is
dragged is `Engine::hookWindowProc`, a procedure in front of SDL's - the same
subclassing SDL itself does for `SDL_WINDOWID`.


11. A CRT effect  - **DONE**
-----------------------------
`src/u_crt.cpp`, a fourth entry in Options -> Scaling with six sliders behind
*CRT settings ...*, and the right kind of nostalgic filter: it adds a
presentation on top of the art as drawn instead of reconstructing detail the art
never had, with no thresholds anywhere, so a one-in-255 nudge moves the output by
about one. The file carries its own reasoning - which monitor `SCANLINE_PERIOD`
imitates, the mask in output pixels, halation averaged in linear light, the
distortion going through the mouse in `warpToSource`, convergence as three beams
and not a lens - and its measurements; `upscalers.md` has the sliders and the
one-shot offer. Left for later: anisotropic curvature, a shadow-mask triad.

**A VCR rewind when a level restarts** - also done, `CF_Rewind`, chosen over
`CF_Slices` only while the CRT filter is in effect: on `sharp` the game does not
claim to be a tube. Two images cut into strips and interleaved is what a tape in
search really puts out, and everything else follows from the physics
(`cf_rewind.cpp`). The `REWIND` and its two arrows in the corner must not move
with any of it: they come from the recorder's own character generator, and that
one steady thing is what makes the mess read as a machine. `ROLL_SCREENS` is a whole number so the
roll lands back on zero exactly when the crossfade ends. How long it takes is a
seventh slider behind *CRT settings ...*: at 0 a restart gets the slices, and
above that the rewind runs from half a second at the lowest step up to 1.65,
1.25 by default.


12. Tell the player about the hardcoded keys  - **DONE**, it already did
------------------------------------------------------------------------
`$H_HELP_PAGE1` has listed Alt+Return all along, at the foot of the *Controls
(standard)* table. Worth keeping is the list of keys that bypass the action
system and so never appear in the options dialog:

| key | what it does | where |
| --- | --- | --- |
| Alt+Return, Alt+Enter | window / full screen (`isReturnKey` takes both keys) | `engine.cpp` |
| Ctrl+Shift+F2 | the plain credits | `gs_menu.cpp` |
| Ctrl+Shift+F3 | the ending's credits | `gs_menu.cpp` |
| Ctrl+Shift+F4 | turns the donation prompt off for good | `gs_menu.cpp` |
| Ctrl+Shift+F7 | unlocks every level of the campaign | `gs_selectlevel.cpp` |
| Ctrl+Shift+F9 | writes the atlas pages out (`-perf` only) | `engine.cpp` |

**The five that are the author's own are `Ctrl+Shift+F<n>`, and the function key
is the point.** `pre.js` swallows F1 to F24 in the capture phase and hands them
to the game, so the chord reaches the page in a browser; every
`Ctrl+Shift+<letter>` is somebody's shortcut instead, and the letters free in
Chrome are taken in Firefox. F2, F3, F4, F7 and F9 are the ones the bindable
actions leave alone - those take F1, F5, F10, F11 and F12 - and Alt+F4 quits,
which is the same key under a modifier this shape never holds.

The help is six pages, `$H_HELP_PAGE1` ... `$H_HELP_PAGE6`, built by page number
in `help.cpp` and capped at 6 there; each has a `§en:` and a `§de:` body.


13. The particle system's container
----------------------------------
`ParticleSystem` keeps its particles in a `std::list`, one 80-byte `Particle` per
heap node, walked by pointer every tick and every frame. The manual `_mm_prefetch`
pair is there because no hardware prefetcher follows a pointer chain; it earns
3-9%.

**Nothing here is a bottleneck.** At a heavy 5000 particles - the biggest single
burst in the tree is 500 - `update()` costs about 0.05 ms of a 20 ms tick and
filling the render buffer about 0.17 ms of a 16.7 ms frame. This entry exists so
the next person does not re-derive the options and, above all, does not
re-discover the two traps.

The struct is already single precision throughout; doubles would cost 16-33%.

Measured, ns per particle-tick:

| container | order | native 5k | native 20k | wasm 5k |
| --- | --- | --- | --- | --- |
| `std::list` + malloc (today) | preserved | 7.9 | 23.0 | 10.3 |
| `std::list` + pool allocator (LIFO) | preserved | 6.2 | 22.0 | 8.9 |
| `std::vector` + swap-and-pop | **unstable** | 4.2 | 4.6 | 6.7 |
| `std::vector` + stable compaction | preserved | 10.3 | 11.4 | 14.7 |
| `std::vector` + tombstones, compact every 16 | preserved | 3.8 | 5.3 | - |
| ring of buckets keyed by death tick | preserved | 4.2 | 4.9 | 5.9 |

**Trap one: swap-and-pop breaks the picture.** Two of the three systems are alpha
blended and therefore order dependent; only the fire system is additive. What
swap-and-pop produces is not a wrong order but an *unstable* one - a particle
jumps from the end of the array into the middle the instant a neighbour dies, so
the layering of overlapping sprites changes between frames, which reads as
flicker. Over 800 ticks at 5000 particles the survivors' relative order was
unchanged in 800 frames for the list and in **19** for swap-and-pop.

**Trap two: a pool allocator buys much less than it looks like it should.** It
fixes where the nodes are, not the order they are visited in. After 300 ticks of
churn, forward-and-within-128-bytes steps collapse from 100% to 3.0% for malloc
and 0.0% for the pool. Worth about 1.3x at 5000 and 1.02x at 20000, less in the
browser, where Emscripten's dlmalloc already packs same-size nodes densely. Still
the cheapest thing on this list: about thirty lines, never touches draw order, and
gives a fixed memory ceiling. A **FIFO** free list looks better (98.2% forward,
1.64x) and is an illusion - that only holds while the pool is far larger than the
live set. Size it to the maximum, which is the point of having one, and
wrap-around shuffles the free list back to 0.0% forward and 1.16x.

**The one that works: a ring of buckets keyed by the absolute death tick.**
`bucket = deathTick & (WHEEL-1)`, so nothing ever moves. Each tick sweeps buckets
`now` through `now + WHEEL-1` and then `clear()`s bucket `now` - death is O(1) for
the whole cohort and the inner loop has no branch at all. That is why it beats
even swap-and-pop in the browser.

Its order is stable, and the reason is worth writing down because getting it
backwards is easy and silent: **sweep `now` first, not last.** A live particle's
position in the sweep is exactly its remaining lifetime, and every lifetime falls
by one each tick, so no two can swap. Sweeping `now+1 ... now+WHEEL` instead puts
the about-to-die bucket at the end and every particle jumps to the back on its
final frame - measured at 19/800 stable, indistinguishable from swap-and-pop.

What it would cost:

- **Memory**: 13.1x the live count in capacity, 5.0 MB at 5000 particles against
  a vector's 0.8 MB, because each of the 512 buckets keeps its own historical peak.
- **`WHEEL` must exceed the longest lifetime.** The longest in the tree is
  `random(150, 300)`, so 512 has room - but anything longer would silently alias
  into a bucket that dies early. Wants an assert in `addParticle`.
- **The `p.size <= 0` early death** becomes a death tick computed at insertion,
  `min(lifetime, ceil(size / -deltaSize))`. Nine emitters have a negative
  `deltaSize`, and float accumulation could put it one tick off.
- **Order becomes remaining-lifetime order rather than creation order.** Stable,
  but different: a burst sharing one lifetime is unchanged, `random(20, 50)` is
  not.

`getNewParticle()` has no callers anywhere; it returns `&particles.back()`, which
was the only thing requiring stable addresses, so nothing blocks a vector.

One smaller note from the same measurements: in `render()`, `sinf`/`cosf` per
particle is 54-61% of the fill loop, and since `rotation` advances by a constant
every tick the pair could be advanced by a fixed rotation instead of recomputed.


14. An import overwrites, unless the name is one the game ships  - **DONE**
-----------------------------------------------------------------------------
An import that names a file the player already has replaces it, and one that
names a shipped file is refused - a skin's filename *is* its identity
(`skin0="space"` looks for `space.zip`), and the weaker form holds for the rest.
Re-importing an updated campaign keeps its progress, since `ProgressDB` is keyed
by the campaign filename; the toast says **Replaced** rather than **imported**,
which is the only sign the player gets. The target name and the shipped check
come before `isImportableArchive`, so a damaged archive carrying a good one's name
leaves the good one alone.


15. Let the Export dialog delete what it lists  - **DONE**, in the Manager
---------------------------------------------------------------------------
Done as part of item 17, with a confirmation pane and the shipped-content check
gating it. A deleted campaign leaves its `ProgressDB` rows behind, which is right
if it is ever imported again; a deleted skin breaks the levels naming it,
visibly, through `Level::loadSkin`'s toast.


16. Reset one control instead of all of them  - **DONE**
----------------------------------------------------------
`resetAction(name)` off `Action`'s `defaultPrimary` / `defaultSecondary`, as two
stacked buttons as wide as the list, because a `Reset: selected all` row could
not be sized for both languages. Found on the way: key rebinding did not work in
the browser at all, because the grab was a `while` loop around `SDL_PumpEvents`
and nothing reaches the event queue while C holds the thread. It is a state
machine now, `beginKeyGrab()` / `pollKeyGrab()`, advanced by the ordinary main
loop (`input.md`).


17. One Manager button instead of Import and Export  - **DONE**
------------------------------------------------------------------
One 80x80 *Manager* button and one dialog that imports, exports and deletes:
Import had no dialog and Export had nothing but a list, and together each fixes
what the other lacked. `pollImport` runs every tick because the browser's dialog
cannot be modal, so a completed import switches the kind radio, re-reads the list
and selects the new entry. Escape belongs to the topmost pane - confirmation, then
Manager, then quit - since an Escape with the export pane open once quit the game.


18. A switch should flash when it is thrown  - **DONE**
---------------------------------------------
Brightening a sprite's colour cannot work - there is no brighter than white in a
colour clamped to [0, 1] - so `Object::render()` draws the sprites a second time
additively while `flashAmount` decays (`FLASH_STRENGTH` / `FLASH_DECAY` in
`object.cpp`, decayed per tick in `frameBegin()`). Three things not to undo: the
pass is gated on `layer == flashLayer`, 1 in `Object` and 0 in `Panel`, because
the objects lying on the ground draw on layer 0; the activator block flashes too
and lost its old darkening wobble; and `flash()` is not called from
`Object::onTouchedByPlayer`, which fires for every block the player bumps into.
`WebBuild/test/burst.js` checks it in the browser with `FLASH_DECAY` raised.


19. Playable on a phone
-----------------------
`WebBuild/touch_controls.js` is the pad: a four-way d-pad low in the left
letterbox bar, Swap above it, Bomb and Put in the right bar, Esc, F5, F10 and a
fullscreen toggle high on the right where a mis-hit costs nothing. It sends fixed
keys as ordinary `keydown` / `keyup` on the document - the one route into the
action layer, since `Engine::setKeyData` writes the raw layer the GUI reads and
the named actions never see - held for as long as the finger is down, because
`updateVKs` samples once per tick; and it shows itself by a guess from the pointer
corrected by behaviour: a real key hides it, a touch brings it back, `?pad=on|off`
overrides and is remembered. The page takes the fullscreen on the first gesture
and asks for landscape (`window.md`). Measured on an emulated Pixel 7: every
control reaches its action and clears on release.

Text is typed in a sheet of the page's own. A phone shows its keyboard only for a
field of the page, never for the canvas, and Android's keyboards type nothing a
game could read as keys - they report key 229 and no character, and autocorrect,
swipe typing and dictation replace whole words with no key at all - so a finger's
tap on a text field opens the sheet above the game: the field's caption, a real
`<input>` or `<textarea>` holding its text, OK and Cancel. OK writes what it holds
back into the game's field, cut down to Latin-1 (`web.md`).

Still missing:

1. **Text fields, on a real phone.** `mobile.js` drives the sheet in an emulated
   Pixel 7, which has no keyboard to bring up. What only a phone can show, an
   iPhone among them: the keyboard comes up with the sheet; the sheet and its two
   buttons stay in sight above it in landscape, a description or a hint of many
   lines included; a word the keyboard corrected arrives corrected; a file name
   or a skin gets no capital letter; Back on Android cancels the sheet; and after
   it closes, a tap on a game button lands under the finger.

2. **Hitting things.** Item 22 gives a finger a reach in the GUI, so a near
   miss of a button presses it; what remains is a try on a real phone, to tune
   the reach and the margin by feel.

3. **Haptic feedback on the pad's buttons.** A glass button gives a finger nothing
   back. `navigator.vibrate` is the whole mechanism, a few milliseconds on
   `pointerdown`, guarded so it is silently nothing where the API is absent. Only
   on the state change, never on the 80 ms repeat - `setDirection` already fires
   once per change; switchable off, through `localStorage` like the `b5pad` key,
   since the pad knows nothing of `config.xml`; and Android only, since Safari on
   iOS has no `navigator.vibrate`. A reason to keep it small, not to skip it.

4. **A place to switch the pad inside the game.** The pad remembers `?pad=` and
   its own behaviour in `localStorage`, and the options dialog knows nothing of
   it: a checkbox there needs the C++-to-page channel `publishLanguage()` opened,
   carrying one more value.


20. A freshly built data.zip breaks the browser  - **DONE**, and it was never the zip
--------------------------------------------------------------------------------------
`WebBuild/build.sh` piped `em++` through `tail` and tested `tail`'s status, then
asked whether `blocks5.wasm` existed - which it did, from the run before. `em++`
writes `blocks5.data` before `wasm-ld` runs and the byte offsets into it live in
`blocks5.js`, so a failed link leaves a fresh data bundle beside stale offsets and
every preloaded file is sliced in the wrong place. Fixed with `${PIPESTATUS[0]}`;
the lesson is in `CLAUDE.md`: a check that can pass on a previous run's artifact
is worse than no check, and this one cost a day of looking at zip files.


21. The browser build on a phone  - **DONE** for the page, item 19 owes the controls
--------------------------------------------------------------------------------------
`shell.html` replaces Emscripten's desktop page: the viewport meta,
`touch-action: none`, `overscroll-behavior: none`; `-sINITIAL_MEMORY` down from
256 MiB to 64, over a measured need of 40; `manifest.json` and `sw.js` for an
installable, offline, cached app (`web.md` has the stamp-and-cache story);
`navigator.storage.persist()` for the saves. Two bugs in the game came out of the
touch test, and either fix alone changes nothing: `GUI::update()` recomputed
`p_elementAtCursor` at the bottom, so a click went to whatever had been under the
cursor a tick earlier, and `Engine` only took the cursor position from
`SDL_MOUSEMOTION`, which a touch never produces.


22. A finger is not a point: hit testing with a tap radius  - **DONE**, untried on Windows
------------------------------------------------------------------------------------------
`GUI::getElementAt` tests a single point, which is right for a mouse and wrong for
a fingertip: on an emulated Pixel 7 in landscape an eighteen-pixel button is 15 CSS
pixels on the glass, a third of the 44 the accessibility guidance asks for. A
finger's press now goes through `GUI::pickTouchTarget` first; `gui-text.md` has the
rules and `input.md` how a finger is known. What must not be undone by accident:

- **A tap that hit stays.** Where the element under the finger takes a press,
  enabled or not, nothing is searched: an accurate tap is never reinterpreted, and
  one on a greyed-out button does not slide onto its neighbour.
- **The nearest wins, by distance, through `getElementAt`, nearest pixel first.**
  Voting by area over a grid, the idea this entry started from, lets a large
  element outvote a small one beside it; asking `getElementAt` at every pixel of
  the search is what gets z-order, panes and hit shapes right without a second
  copy of them, and walking the pixels nearest first is what makes every distance
  and every tie exact. Rings of sample points decided ties by their own spacing,
  which on a large screen is more than the margin.
- **A tie is nobody's.** Where a second target is about as near as the first, the
  tap goes where a mouse's would, which is nowhere, rather than to a guess.
- **A greyed-out target is still there.** It cannot win, but it counts as near as
  it is: left out, a near miss of it slid onto its neighbour, and 1 pixel under the
  options' greyed-out *Reset selected* pressed *Reset all*.
- **A surface says where it takes a press** (`isClickTarget`), and acts where the
  press landed. The game's level and the editor's level and palette keep every
  press that lands on them, so a finger on a level is never moved onto the button
  beside it.
- **The cursor is not moved**, only the element and the point it is told of, so
  the editor puts a tile where the finger is.
- **A moved gesture moves as a whole.** The element a moved press went to is told
  every later position moved by the same offset, as a mouse that pressed where the
  press landed would be: a stroke started under the editor's level goes on along
  its bottom row.
- **A held element lets go when covered**, asked every tick and not only when the
  finger moves: a still finger on a button a pane then opens over must not fire it.
- **A press's own tick moves nothing.** A finger's press comes with the jump from
  wherever the last one lifted, and a window pressed on its title bar took that
  jump for a drag and left the screen.
- **Only a finger.** A mouse stays exact, and so does a pen under Windows; in the
  browser a stylus that arrives as touches counts as a finger.

The reach is 16 reference pixels and the margin 4 (`gui.cpp`), for the author to
tune on a phone. `LinuxBuild/test/touch.sh` lends the game a finger natively, and
`WebBuild/test/mobile.js` taps a near miss for real.

**Still open: a try on Windows.** Windows hands a program that registered for
nothing else a touch as mouse messages and marks them in `GetMessageExtraInfo()`:
`0xFF515700` under the mask `0xFFFFFF00`, bit 7 set for a finger and clear for a
pen. `engineWindowProc` reads it off every press and leaves the answer for the
press itself, which SDL may hand over a tick later. Nothing in the container this
was written in can make such a message; the author's Lenovo convertible can, in a
window and fullscreen. The reach there is 16 pixels of the desktop as Windows
scales it, about four millimetres:

1. **The log**: `log.txt` in `Documents\Blocks 5` - and `stdout.txt` beside the
   game - says *A finger's press* once, at the first tap. If it never does,
   Windows' marking does not reach the game and nothing below can work.
2. **A near miss**: a tap a few pixels left of a menu button's disc, level with its
   middle, presses it, and so does one a few pixels under the options'
   update-check box. Diagonally off the disc is no test: the button is hit on the
   square the disc fills, whose corners stand out past it.
3. **A tie**: a tap in the middle of the gap between two of the Manager's kinds
   picks neither.
4. **A level**: in the level editor, a tap on the level's bottom row right over the
   undo button works the level, not the button.
5. **Hold and let go**: a press that wobbles on a button still fires; one that
   slides well off it does not. A finger held still on a button for two seconds
   before it lifts presses it too, with no right click, and so does a pen; in the
   level editor's pen mode a finger resting on a cell and lifted draws there and
   does not rub it out. If either turns into a right click, Windows' press-and-hold
   is still on: `hookWindowProc` sets the property that turns it off.
6. **A slider**: the sound volume in the options, taken hold of just above its bar
   and dragged along it with the finger drifting up and down, follows the finger
   without jumping.
7. **A window stays put**: a tap just under the options' title bar, after a tap
   somewhere else on the screen, leaves the dialog where it stands.
8. **The rest stays exact**: the touchpad, a mouse and a pen, if there is one, do
   nothing at the spot beside the menu button from step 2. And in a window made
   wider than 4:3, so that black bars stand beside the picture, a tap in the bar
   right of the level editor's menu button presses nothing.
9. **A list** (item 38): in the options, the list of actions dragged up with a
   finger follows it and selects nothing; a tap on it selects; a flick glides on,
   and a finger put on it while it glides stops it there and selects nothing. A
   hint's text in the level editor, longer than its box, scrolls the same way, and
   a tap in it puts the caret there.
10. **The touch keyboard** (`TouchKeyboard`, `input.md`) - written blind, like
    everything in this list, and **it needs actual testing on a Windows tablet**
    before anybody relies on it, in a window and fullscreen. Folded or with the
    keyboard taken off (tablet posture):
    - a finger's tap on a text field - the campaign editor's title, the level
      editor's file name and skins, a hint's text - brings up Windows' touch
      keyboard, and so does a pen's;
    - a plain letter, an umlaut and an accent held out of a letter all land in
      the field. What the keyboard sends as `VK_PACKET` comes through
      `engineWindowProc`; if letters do not land at all, that is where to look,
      with `TranslateKey` in SDL's `SDL_dibevents.c` beside it;
    - the keyboard dismissed by hand comes back at the next tap on the field;
    - a tap on a button or a list, or the dialog closing, sends it away, and a
      press on the field's own scroll bar does not;
    - a drag on a hint's text longer than its box scrolls it and brings up none,
      and so does a finger on a note that opens the note's editor - the keyboard
      comes with the next tap on the text.

    With the keyboard attached (laptop posture), and on a touch screen that does
    not fold if there is one to hand, a tap brings up none. Nothing moves a
    field out from under the keyboard, and most of them - the campaign editor's
    title and description, a hint's text, the skins - sit low enough to end up
    behind a docked one; if they do, moving the picture up by the keyboard's
    height (`IInputPane`'s occluded rectangle) is the next thing to build, and
    the browser's sheet the other shape to copy. `log.txt` says what happened,
    once at the first tap and again at every change, and each answer has its
    next step:
    - *shown* - nothing to do;
    - *not in tablet posture* while the machine is folded - Windows does not
      report the posture to the game (`SM_CONVERTIBLESLATEMODE`), and that
      check in `touchkeyboard.cpp` is the thing to drop;
    - *in laptop posture by the screen's rotation* or *the screen cannot turn*
      while folded - the rotation check beside it (`GetAutoRotationState`) is;
    - *the InputPane class could not be activated* or *no InputPane for the
      window*, with a code - WinRT refused, and the code says why; it is asked
      again at every tap;
    - *Windows refused to show it* - Windows' own touch keyboard setting is the
      first suspect;
    - no line at all - the tap did not count as a finger's or a pen's (step 1).

    A letter beyond the system's code page - a Polish l with a stroke on a German
    Windows - and an emoji from the keyboard's panel: the game's fields hold
    Latin-1, so the l should arrive as nothing or as the letter it is built on,
    never as a '?'. A '?' means the window, being an ANSI one, had the character
    converted before `engineWindowProc` read it, and it has to be read in a
    Unicode window procedure instead - with care, given what the MultiByte build
    is for (`build-windows.md`).
11. **A release lost to another window**, with a mouse as much as a finger: the
    options' sound volume pressed on its track, Alt+Tab to another window with the
    button still down, let go there, and back: the slider follows no move of the
    mouse, and a button pressed the same way does not fire. SDL 1.2 posts no
    release for a button let go of in another window, and the GUI lets go of the
    press without it (`GUI::dropGesture`).

Windows takes a finger dragged straight up or down for its own pan gesture unless
told otherwise, so the window turns that off as every gesture begins
(`SetGestureConfig` on `WM_GESTURENOTIFY`, `input.md`). Step 9 is what shows it
took: if the list stutters or stands still under the finger, so will the slider
of step 6 dragged up and down, and that setting is where to look.


23. The hint note should be a sheet of paper  - **DONE**
--------------------------------------------------------
The text is baked into the paper: sheet and text render together into one
512x512 texture, borrowed from a pool the Engine owns (it falls with the FBO, and
an `Object` dies long after), and from then on there is one thing on screen,
which can be bent - the top and bottom wound onto a cylinder that unrolls, 48
bands each. `ROLL_TURNS` is at most half a turn, because the pass has no depth
buffer and only up to a half turn does back-to-front painting stay correct.
Whether a note rolls is a property of the picture, so `hintscroll.txt` beside the
`hint.png` that is really loaded says so - a marker, not a tileset attribute,
because every skin slot is chosen on its own. `objects.md` has the rest. Left
undone deliberately: no mipmaps, which the cube crossfade wants too.


24. The diamond machine's conversion deserves a real effect  - **DONE**
------------------------------------------------------------------------
The block is taken apart and put back together: sparks in its own colours,
sampled texel by texel through `Sprites::sample()`, fly out and come back as the
colour of the diamond, while the block fades to `CONVERSION_GHOST`. Out-and-back
beat a spiral, plain dust beat glowing sparks (the machine is handed rock and
grass as readily as metal), and the block owns `conversionProgress` and clears it
in its own `frameBegin()` - not once it is dying, or it snaps back over the new
diamond. `Particle` gained `uint id` after all, because an abandoned conversion
runs its sparks backwards and the machine has to find its own. Test level:
`Tools/testlevels/diamondmachine.xml`.


25. The diamond machine's sound handle is never set  - **DONE**
----------------------------------------------------------------
`p_soundInst` takes `playSound()`'s return now, and an abandoned conversion
slides the sound out, volume and pitch at `SOUND_FADE_SPEED`, instead of letting
a one-shot play to the end; `Sound::isLiveInstance` guards the handle, since a
one-shot may have finished on its own.


26. The shipped content should not be copied into the user's folder  - **DONE**
--------------------------------------------------------------------
Two roots, and the game folder is asked first: `FileSystem::resolveContentPath`
is the one place that knows, `isShippedContent` ("it exists in the game folder")
replaced the hand-written list in `Transfer::isBuiltIn`, and the one-time copy in
`main.cpp` is gone. Seven files belong to the player and reverse the order - the
two example levels and the five `readme.txt`, `FileSystem::getPlayerFiles`. Both
editors refuse to save under a shipped name, since the game folder would answer
first for ever after; `retireShadowingCopies` renames old copies to `.bak` rather
than deleting them. The trap that was not in this item: `ProgressDB` keyed on the
campaign's full path and would have silently reset everyone's 42 levels; it keys
on the bare filename now. `filesystem.md` has the rest.


27. A Credits button in the main menu - **DONE**
------------------------------------------------
The credits are reachable by finishing the shipped campaign or from the main
menu. The visible entry is a `Credits` line at the foot of `menu.png`, with an
invisible `Menu.Credits` button over it at 294,457, 57x23, in the style of the
`Website` link - the picture carries the word, the element carries the click.
The rectangle is the word exactly, measured with `Tools/measure_text_box.py`
off the two revisions of the picture either side of the line: x 294..350,
y 457..479, which touches the bottom edge. The same measurement put the
`Website` button right as well - it was four rows short of its own glow. It
passes no
`ParameterBlock`, which is the whole of what it has to get right:
`GS_Credits::onEnter` then falls back on `Campaign::isBuiltInCompleted()` and
gives the player the version they have earned. What this item was really about
is the second presentation, and
`GS_Credits` now has two versions of itself:

- **Finished the shipped campaign** - the whole sequence, and byte-for-byte the
  one that ran after the last level before this item: proved by forcing the flag
  on and comparing the oracle's `credits` frame against the previous binary's.
- **Not finished** - the names on flat black. No `$C_THANKS_FOR_PLAYING` and no
  `$C_STAY_TUNED`, which address someone who has just won and give away that
  there is an ending to reach; no star field, no gradient and no motion-blur
  buffer, so nothing flies and nothing is loaded to make it fly - not the
  `title.xml` the stars are cut from, not the frame-copy texture; no
  `credits.ogg`; and no per-character zoom, so the blocks only fade in and out.
  It keeps the mouse cursor, and any click or any of the four keys the ending
  fast-forwards on - Return, Num Enter, Escape, Space - leaves it at once,
  because it is a screen offered from the menu rather than an ending being
  watched. Not scrolling text, which would have been a second layout for
  nothing.

**Who decides, and where.** `Campaign::isBuiltInCompleted()` answers it in
`onEnter`, unless the caller said so outright in the `ParameterBlock`. Nothing a
player takes has to say it - a `Credits` entry in the menu leaves it, and the way
in from the last level is right for free, because the level just finished is
already in the database. Two callers do say it: **Ctrl+Shift+F2** in the menu is
the plain version and **Ctrl+Shift+F3** the ending, so that which one the author
is looking at does not depend on what their own save file holds; and the frame
oracle's `credits` scene asks for the ending through the same parameter on the
`state` hook. The bar is not simply "all levels": where the campaign
has a bonus level it is `getLevels().size() - 1`, the count that unlocks that
level in `GS_Game::loadLevel` and `GS_SelectLevel::getLevelStatus` alike. The
bonus is extra rather than the end of the run, so beating the other forty-one
counts - and a player who did reach the credits by playing is past the bar either
way, since the level just finished is written to the database before `GS_Game`
hands over. Every answer but yes is false, and the ways to get one - no archive,
an archive that will not parse, an empty campaign, no progress at all - are all
the same to the caller.

**The timeline is laid out rather than written down.** The table of eight blocks
left `onRender` for the file scope and grew two fields, `lineSpacing` (which was
`i == 5 || i == 6`) and `ending`, which marks the two blocks the short version
drops. `onEnter` then computes three numbers from whatever is left: `shift`, what
the first block shown is moved to and everything behind it with it; `fadeAt`,
when the last block shown has gone; and `endAt`, the fade plus five seconds in
the ending, which is what the three `character*.ogg` goodbyes need. Full gives
0 / 53 / 58, which is exactly what was hardcoded; plain gives 5.5 / 35.5 / 36.5.

**A lead-in needs something to lead in to.** The ending opens on two seconds of
star field while the screen fades up from black and two more before the thanks,
which is an establishing shot. The same four seconds in the plain version are
black fading up from black and then black, which nobody can tell from a game
that has hung - so its clock starts at 0 rather than at -2000, and the lead-in
it keeps is half a second: the star wipe it arrives behind takes 0.85 s, and a
name fading up under a wipe that is still running reads as one thing rather than
two. The tail goes the same way: the fade to black over a screen that is already
black is a fade from black to black, so it gets one second as a beat before the
wipe out, where the ending gets five. 39 seconds of which 6 were nothing, to
36.5 of which the first half second is the wipe coming in.

**Both ways in and out of the menu take the star wipe**, the one the menu goes
behind everywhere else (`CF_Star`, 0.85 s). Out is both exits, the clock running
out and the player saying enough: the second is the one that would otherwise cut,
and a screen that can be left at any moment is exactly where a cut shows. The way
in from the last level of the campaign keeps its own `CF_ColorBlend`.

**The music is the other half of "minimalistic".** The short version does not play
`credits.ogg`: it is run from the menu, the menu's own track is playing, and
swapping it would announce an ending the player has not reached - and stop the
menu music dead on the way back, since `playMusic` resumes a track it never left.

**What the checks cover.** `frames.sh` renders both: `credits` asks for the
ending and `credits-plain` takes what the private home's empty progress gives.
Neither can see which *key* asked for which, so `smoke.sh` drives the two chords
and reads the answer off the one behaviour that separates them - a click or
Escape leaves the plain version, where the ending takes neither as an exit. Both
are ignored for the tick the screen is entered in: a menu entry answers a click
or a Return, `GUI::update()` dispatches it, `processGameStateChanges()` runs
`onEnter` and `onUpdate` follows, all inside the tick whose press bits are
cleared only at its foot.


28. Video recording in the browser
----------------------------------
Screenshots work there (`img_save.cpp` writes the PNG, `WebTransfer::
downloadBytes` delivers it), and `$A_TOGGLE_CAPTURE_VIDEO` is the one action
`main.cpp` still withholds from the web build. Four things stand in the way, and
only two of them are real.

- **The action is not registered.** One `#ifndef __EMSCRIPTEN__`.
- **The recorder is stubbed.** `WebBuild/build.sh` filters `videorecorder.cpp`
  out and links `videorecorder_stub.cpp`, whose `getError()` answers `true`;
  minih264, minimp4 and shine are not in that build either.
- **The encoder runs on its own thread.** `videorecorder.cpp` calls
  `SDL_CreateThread` and blocks on `SDL_SemWaitTimeout`, and `streamedsound.cpp`
  already writes down what that does here: `SDL_CreateThread` aborts and
  Emscripten's SDL has no semaphores at all. The build passes no `-pthread`.
- **Nothing captures the audio.** `audiocapture.cpp`'s browser branch reports
  silence - and its old reason was wrong, since a page can hear its own output:
  every OpenAL source connects to `AL.currentCtx.gain`, and one extra connection
  from that node to a `createMediaStreamDestination()` is the finished mix, the
  same thing WASAPI loopback gives under Windows.

**The route to take: let the browser encode, off an offscreen 2D canvas.**
`glReadPixels` at 640x480 stays as it is - so does the cursor `Engine` draws into
that buffer - and the frame goes into a 2D canvas nothing displays;
`canvas.captureStream()` on that canvas plus the audio track above is a
`MediaStream`, and `MediaRecorder` turns it into a file. No encoder in the wasm,
no thread, and the chunks are Blob parts the browser may spill to disk rather
than 22 MB of resident memory per minute. Capturing the game's canvas directly
would be simpler and is the wrong trade: it sees the composited, upscaled,
letterboxed picture, and recordings are deliberately the clean 640x480.

Three details that decide the work: `VideoRecorder`'s interface survives
unchanged (`isReadyForNextFrame()` / `getInputFrameBuffer()` /
`encodeNextFrame(timecode)` map onto "hand JS a heap buffer, then push it into
the canvas"), so `engine.cpp` needs no edit beyond the missing action and a
`WebBuild/videorecorder_web.cpp` replaces the stub; the frame arrives upside
down, so the flip happens while filling the `ImageData` or through
`createImageBitmap(..., { imageOrientation: "flipY" })`; and the container is the
browser's choice - WebM/VP8 everywhere, MP4/H.264 where `isTypeSupported` agrees,
a step down from the desktop's MP4 that a browser which recorded the file can at
least play back. The alternative, porting the existing encoder onto the logic
tick as `StreamedSound` gave up its decoder thread, keeps one code path and pays
with a full H.264 frame encoded thirty times a second inside the frame budget. A
backgrounded tab gets no frames either way; the recording simply stops there.


29. Eight new levels for 1.2.0, and a skin to put them in
---------------------------------------------------------
The shipped campaign has **42** levels, so eight more make it 50. The last one
is called The Final, which means the eight go in before it or the campaign gets
a new last level.

The list starts from what the campaign does not use. One preset is placed in no
shipped level and spawned by nothing either, `E_Multiplexer`. Two more only look
unused to a search by type name, since a level saves `TeleporterNoPlayer` as
`Teleporter subType="1"`, 31 of them in 14 levels, and `ShieldedActivatorBlock`
as `ActivatorBlock shielded="1"`, 14 in 7. (`ToxicGas` is placed in none, but
that means nothing: `ToxicWaste` makes it when a barrel is destroyed, and nine
levels hold 39 barrels between them. What no level does is start with gas
already there.) The electronics family is thin everywhere: `E_PulseSwitch` and
`E_PulsePanel` live in one level between them, `E_HexDigit` in two,
`LightSwitch` in exactly one level with exactly one piece. `Syringe` appears in
three levels and `Eye`, `Spike` and `ShieldedBlock` in three each.

Every mechanic below is checked against the source. Idea 3 is not new, which
leaves seventeen to choose from.

1. **Stock up before you go in.** Collect enough syringes first, then survive
   long enough inside the toxic gas to reach what is on the other side. The
   syringes are a supply, not a cure: `contamination` is allowed to go negative
   for exactly this, and `gs_game.cpp` only crackles and spreads toxin above
   zero.

   A `Hint` before the gas has to say so, in the shape of *"you will need enough
   protection"* - the mechanic is invisible otherwise, since nothing on screen
   counts the syringes and a player who walks in with two instead of five simply
   dies. Hint text is a `$ID` in a `<Text><![CDATA[...]]></Text>` child, resolved
   through `data/languages.txt`, so it needs an entry there with `§en:` and
   `§de:` bodies, named like the existing `$HINT_BLOCKS_NN_MM`.

   Placing the gas in the level file rather than bursting a barrel for it is the
   first time the campaign does that.

   The numbers, from `Player::onUpdate` and `Player::addInventory`: without a
   mask, contamination rises by one a tick in gas and kills at 500, which is
   10 s, and a syringe takes 600 off, 12 s more. Nothing wears off by itself, so
   the time in gas adds up over the whole level.
2. **The mask is worth more than the mask.** One mask, two characters and gas
   between them. A mask cannot be put down, since only a bomb has a put-down
   action, and a character who wears one leaves a second lying
   (`Player::addInventory`). Inventories are per character, though, so the one
   who wears it crosses the gas alone and opens the way for the other.
3. **A door that only blocks you.** `TeleporterNoPlayer` sends blocks somewhere
   the player cannot follow, so the way through has to be built remotely.

   Not new, so not in the pool: 14 shipped levels hold 31 of them. Worth knowing
   for any level: it refuses enemies as well as players and takes everything
   else, and like every teleporter it works only while the level's electricity
   is on (`Teleporter::onUpdate`).
4. **Counting.** A count of events on an `E_HexDigit`. Each block pushed through
   a light barrier breaks the beam once, and the breaks clock a chain of JK
   flip-flops, preset to the target and counting down on the digit, with the
   door open only while it reads 0. One block too many makes it F and shuts the
   door again, and a JK flip-flop has no reset input, so that cannot be taken
   back. The player breaks the beam too, so a walk through it counts like a
   block.

   Down is the safe direction. A chain of flip-flops each clocked by the one
   before passes through other values for a tick as it changes, and only
   counting up passes through 0 on the way (7 to 8 goes through 6, 4 and 0).
   Level 40 has a JK chain too, but it divides a clock into a hidden delay and
   counts nothing.

   Entering a number is shipped already: level 41, The Code, feeds eight
   `E_BlockDetector`s into two hex digits and a gate network that drives an
   `E_Barrage`. An `Exit` takes no signal, so a barrage in front of it is the
   way to shut one.
5. **One switch, four places.** Three `E_Multiplexer`s make a 4:1 selector. Two
   select switches decide which of four rooms' switches works the one door, and
   each multiplexer shows its current choice, 0, 1 or none, on its sprite. It
   stays the only part no level uses.

   Steering one signal to one of several places would take a demultiplexer, and
   this part is not one. It is a 2:1 selector whose pin 2 decides whether input
   0 or input 1 reaches the one output, and an undefined select gives an
   undefined output (`E_Multiplexer::doLogic`). A demultiplexer is built from
   AND and NOT gates without it.
6. **Light and mirrors.** `LightBarrierSender` and the receiver, with `Mirror`
   redirecting the beam and blocks casting the gaps.

   A `Mirror` of `subType` 0, the laser mirror, turns the light barrier's beam
   as it turns a laser (`Mirror::reflectLaser`), anything `OF_MASSIVE` cuts it,
   and the sender needs no electricity. Levels 40 to 42 use light barriers, but
   none sends the beam round a mirror.
7. **Everything on rails.** The player rides `Elevator` platforms along `Rail`
   past `Spike` rows, players being `OF_TRANSPORTABLE`, and decides where the
   platforms turn back by raising `E_Barrage`s on the track.

   Blocks would not do as the riders: spikes only hurt what is `OF_BURSTABLE`,
   players and enemies, so a spike row threatens a rider and not a block. Nor
   can an `E_Clock` set the timing, since an elevator takes no signal. It moves
   a cell every 16 ticks whenever the level's electricity is on and turns back
   when blocked (`Elevator::onUpdate`). A barrage on its track blocks a platform
   while up and will not rise under one (`E_Barrage::doLogic`).
8. **The eye in the dark.** A field of `Eye`s in a `nightVision` level, each
   spawning an enemy when the active character steps next to it, with the
   `LightSwitch` as the goal.

   Only the player is ever blind. The dark changes what is drawn and nothing
   else: night vision is read by `level.cpp`, the light switch and panel, the
   editor and the test hooks, never by an enemy or an eye. It still hides
   things. An eye does not glow, so it shows only inside a light, which reaches
   about four cells around the active character and about six around a lit bulb.
   A hunting devil, the enemy of `subType` 1, glows (`Enemy::onRender`), while
   an insect, `subType` 0, never does.

Three more, the author's own, to choose from beside these:

9. **A calculator.** Electronics pick two numbers at random and show them on
   hex displays. The chance is the enemies': they get a while to wander over
   the switches that set the bits, then the laser kills them and the player is
   let out. The player works out the sum, enters it and presses a switch -
   right, and the way to the diamond opens; wrong, and enemies are let loose.

   What the game has for it: enemies of `subType 1` press panels
   (`OF_TRIGGER_PANELS`; `subType 0` does not) and wander at random, so an
   `E_PulsePanel` under their feet toggling an `E_FlipFlop` makes a random
   bit, and `E_HexDigit` shows four of them - 0 to 15, so the sum reaches 30
   and takes five bits to enter. `E_Gate` does AND, NAND, OR, NOR, XOR and
   XNOR, which builds the adder or the comparison; the player enters the sum
   on one-bit `E_ValueSwitch`es and sends it with an `E_PulseSwitch`;
   `E_Barrage` opens the way. The laser follows the level's one electricity
   (`ElectricitySwitch`, `ElectricityPanel`) rather than a wire, but it need
   not be switched at all: it can burn from the start behind an `E_Barrage`,
   which is solid while it is up and so stops the beam, and lowering that
   barrage on a signal - counted out by an `E_Clock`, say - ends the enemies'
   time.

   One thing to design around: a devil that sees the player goes for the player
   rather than wandering, and its sight crosses holes and lava
   (`Enemy::canSee`), so the player has to stay out of view while the bits are
   made.
10. **Distract and push.** Bob and the second player are kept apart by a hole
    or lava, with enemies and boxes on the far side. Bob draws the enemies off
    so that the other can push them into the hole or the lava with the boxes,
    which hide the pusher from them.

    The sight is there: `Enemy::canSee` gives up at the first cell that is not
    free, so a box hides a player, and an enemy heads for a player it sees. Lava
    destroys anything `OF_DESTROYABLE` on it, enemies included. A box pushed
    against an enemy does shove it on. A push hands the force down the chain
    less each object's mass (`Object::move`), the player pushes with 10, a box
    has no mass and an enemy has 1, and an enemy is neither fixed nor weighed
    down. It falls into a hole like anything else and burns at once on lava, its
    `destroyTime` being 1.

    One thing to design around: enemies push too. An enemy moves with a force of
    1 (`Enemy::tryToMove`), which is enough for any row of boxes, so the cover
    can be shoved away.
11. **The bomb relay.** A bomb is handed from one player to the other along a
    chain of elevators, and one of them presses switches at the right moments
    to clear obstacles or to push the bomb from one elevator onto the next.

    Elevators do carry an unlit bomb, and the other player takes it by walking
    onto it. A conveyor belt does not. It moves only an `OF_GRAVITY` object or a
    stack under one (`Object::isPushedFromAbove`), and a bomb has no gravity, so
    it lies still on a belt unless a block sits on it. No switch pushes
    anything, and a player cannot push an unlit bomb either, since walking into
    it picks it up. So the hand-over is by picking it up and setting it down
    unlit onto the next platform. A lit bomb is no longer collectable and can be
    pushed, but it goes off 150 ticks after lighting. Belts and elevators run on
    the level's one electricity, as the laser does, so one switch moves them
    all.

Seven more, each built from mechanics the game already has:

12. **On a string.** A devil, the only enemy that presses panels
    (`OF_TRIGGER_PANELS`), stands on a ledge cut off by holes or lava, with
    panels on it. Its sight crosses holes and lava, since `Enemy::canSee` stops
    only at walls and `OF_MASSIVE` objects, and a devil that sees the player
    walks straight at the player, taking one axis at random when both differ. It
    never steps into a hole, lava, fire, a beam or gas (`Enemy::tryToMove`). So
    it comes to the edge and then follows the player along it, and walking up
    and down the far bank drags it over the panels. A box between the two lets
    go of it.

    Half its steps are random once it loses interest, so panels that set a state
    are safer than ones whose order counts. A `Barrage2Panel` raises or lowers
    by its `subType` rather than toggling (`Barrage2Panel::onTriggered`).

    The author has a level of this nearly done. Enemies in a part the player
    cannot reach are steered into pressing the electricity panel, pushing a
    block onto the diamond machine, then pushing the diamond and later a bomb
    onto a teleporter that sends them to Bob. Enemies push with a force of 1 and
    none of these has any mass, so that works. Two things to watch. An ordinary
    teleporter sends an enemy that steps onto it across to Bob's side as well,
    while a `TeleporterNoPlayer` sends the diamond and the bomb and refuses the
    enemy. And an enemy's step checks only the cell it enters, so it can shove a
    diamond into a hole or a bomb onto lava. Devils and panels already meet in
    levels 30, 37 and 40, so steering a devil by being seen is the new part.
13. **Coin toss.** The ledge from 12 starts empty, and an eye stocks it. An
    `Eye` spawns an enemy on its own cell when the active character is
    orthogonally next to it (centres less than 17 px apart), insect or devil at
    even odds, then stays shut for 100 to 105 ticks. The newcomer fades in and
    cannot move for its first 50 ticks (`Eye::onUpdate`, `Enemy::tryToMove`).
    Only a devil helps, and an insect just makes the next visit more dangerous.

    So the player visits the ledge, wakes the eye and gets off before the
    newcomer moves. An enemy never passes an arrow, since an arrow is
    `OF_MASSIVE` and `OF_FIXED` and only `Player::move` asks it which way it
    lets you through, so one-way arrows take the player on and off the ledge and
    keep whatever the eye made there. An unwanted insect can be dealt with from
    the bank: a laser kills an enemy in one tick, and a cannon shot destroys the
    first destroyable thing it meets.

    Eyes stand in levels 3, 35 and 36. Using one to stock a ledge with helpers
    is new.
14. **The piston.** No mask anywhere. The level starts with gas in its
    corridors, and boxes are the way through. A gas cloud goes out the moment a
    gas blocker stands on its cell, and gas never spreads into one
    (`ToxicGas::onUpdate`), so a box pushed along a one-wide corridor clears it
    cell by cell and the player walks in its wake untouched. Side openings make
    the puzzle. Every cloud spreads into each free neighbour every 51 to 81
    ticks, so gas flows back in behind the player unless another box caps the
    side passage, and every tick spent in gas counts towards the 500 of idea 1.

    The gas blockers (`OF_BLOCK_GAS`) are `Block`, `ShieldedBlock`, `Box`,
    `ShieldedBox`, `IceBox`, both `ActivatorBlock`s, `ConveyorBelt` and
    `DiamondMachine`. `Block2`, `Block3`, `BlockZero`, `BlockOne`, mirrors,
    players and enemies are not.

    Enemies never step into gas on their own and die after 100 ticks in it
    (`Enemy::onUpdate`), and a box shoves an enemy ahead of it, so the piston
    doubles as a weapon. On ice an `IceBox` sliding across clears a whole lane
    in one push.

    No level starts with gas, so this and idea 1 would be the first.
15. **Doorstop.** One character holds a door open for the other by standing in a
    light barrier. An `E_LightBarrierReceiver` outputs 1 exactly while the beam
    reaches its front, anything `OF_MASSIVE` in between cuts it, a character
    included, and an `E_Barrage` is up exactly while its input is 1 and rises
    only into a free cell (`E_Barrage::doLogic`). Wired straight together, the
    door is open while someone stands in the beam and cannot close on whoever is
    in the doorway.

    Doors in a row make the two take turns. Where one has to go on alone, the
    active character can push the sleeping one into the beam (`Player::move`).
    The level ends as soon as the active character reaches the exit
    (`Exit::onUpdate`), so the doorstop may stay behind. A box held in the beam
    does the same job, so boxes have to be scarce. Laser mirrors turn the beam,
    so the spot to stand in can be far from its door.

    Levels 40 to 42 use light barriers as tripwires that latch something. None
    needs the beam held.
16. **Countdown.** A timer on show. `E_Clock` gives a rising edge every 10
    ticks, 5 low and 5 high, with no setting (`E_Clock::doLogic`). A JK
    flip-flop with J and K at 1 (an `E_Value` of 1) toggles on each rising edge
    at its clock input (`E_FlipFlop::doLogic`), so a chain of them, each clocked
    by the one before, counts down, and a NOT between stages makes it count up.
    Three stages ahead of the display make each step 80 ticks, 1.6 s, and four
    more feed an `E_HexDigit`, whose pin 0 is the ones. Start them all at 1
    through the flip-flops' `value` and it shows F to 0 in 24 s. Two NORs and an
    AND spot the 0 and set an RS flip-flop that closes the door for good, since
    the count would wrap round to F.

    A chain like that flashes wrong digits for a tick at some steps (8 to 7
    shows 9, B and F in between), because each stage hears the one before a tick
    late. The 0 is never among them, so the door is safe, but a clean display
    wants its four stages on one shared clock, each toggling only while the
    stages below it are all 0.

    To start the clock on a step rather than at load, AND it with an RS
    flip-flop that an `E_PulsePanel` sets. The hex digit glows, so it reads in
    the dark too. Turned round, the barrage opens at 0, and the level is about
    lasting that long with insects loose.

    Level 40 runs the same clock and JK chain as a hidden delay behind a light
    barrier. No level shows a timer.
17. **Lights out.** A night vision level whose puzzle is a set of `E_LightBulb`s
    driven by `E_ValueSwitch`es through XOR gates (`E_Gate` of `subType` 4),
    each switch toggling two or three bulbs. Find the combination that lights
    them all and the barrage drops, fed through ANDs over the bulbs' inputs and
    a NOT. The dark does real work here: wires are drawn before the dark is laid
    over the level (`Level::render`), so the circuit shows only inside a light.
    The active character's light reaches about four cells and a lit bulb's about
    six (`Player::onRender`, `E_LightBulb::onRender`), so every bulb the player
    gets on shows more of the wiring, and tracing a wire means walking along it.

    Level 39, also in the dark, wires each switch into one gate of a truth
    table, and 41 runs lights along a shift register. Switches that each toggle
    several bulbs are new.
18. **Spend your tools.** The level holds no diamonds. A `DiamondMachine` turns
    a convertible object lying on it into one, in 100 ticks with power, and
    starts again from nothing if the block leaves or the power goes
    (`DiamondMachine::onUpdate`). The convertible ones (`OF_CONVERTABLE`) are
    `Block`, `Block2`, `Block3`, `ShieldedBlock`, `BlockZero`, `BlockOne` and
    both `ActivatorBlock`s, and they are also the level's tools. An activator
    block works any switch or a magnet when it hits one, `BlockZero` and
    `BlockOne` are what block detectors read, a `ShieldedBlock` stops a laser
    for good, and `Block`, `ShieldedBlock` and the activator blocks plug gas.
    Every diamond costs one, so the order is the puzzle: use a block, then melt
    it down.

    Level 23 makes its one diamond in a machine. Paying for every diamond with a
    tool is new.

**A skin for them.** Besides `blocks_04` below, the skins that ship are
`blocks_01/02/03` - earth, brick and grass - and `space`. Both themes that would
fit these levels are indoors, which is what neither of those families offers:

- **Laboratory or chemical plant.** Tiled walls, pipework, warning stripes.
  It covers the most of the list above at once - gas, syringe, mask, and the
  diamond machine reads as a centrifuge rather than as magic. The hint would be
  a clipboard on the wall, so no `hintscroll.txt` and no roll.
- **Inside the machine.** Circuit board green, gold traces, solder pads; the
  natural home for the `E_*` family, which is the thinnest part of the campaign.
  The hint would be a small display, again unrolled.

Of the two, the laboratory earns its keep across more levels; the circuit board
is closer to a single level's gimmick. Other themes that were considered and are
weaker for this set: ice cavern, volcano, temple ruins, sewers, greenhouse.

**The laboratory ships as `blocks_04`**, packed like `blocks_02`. Its
`tileset.png` keeps `blocks_01`'s layout, so its `tileset.xml` is `blocks_01`'s,
tile types included, and a level drawn for `blocks_01` can wear it as it is. Not
one that slides on `blocks_02`'s ice: `x` is type 4 there and plain floor here.
Its `sprites.png` is `blocks_01`'s with the three characters in splash goggles.
`make_tileset.py` and `make_sprites.py` in `levels/skins/blocks_04/` draw both
pictures, and a hand edit to either PNG is lost the next time they run. Every
other slot falls back to `blocks_01` through a `default_*` marker, as in
`blocks_02` and `blocks_03`. The goggles come with the sprites slot (`skin1`),
not the tiles (`skin0`), so a level that names `blocks_04` only for its tiles
shows the characters without them.

Still open for it: its own `hint.png`, the clipboard above with no
`hintscroll.txt`, and its own `background.png`, which is also the strip under the
level that holds the counters (`GS_Game::onRender` draws rows 480 to 560 of it).


30. Let a skin override the sound effects too
---------------------------------------------
A skin replaces everything a level *looks* like and nothing it *sounds* like. The
laboratory of item 29 would want its own door, its own machine, its own alarm,
and a skin somebody else writes has no way to bring them.

The two halves of the game meet nowhere at the moment, and that is the whole of
the work. Pictures go through `Level::getSkinFilename(SKIN_*)`, which walks the
loose folder, then `default_<name>`, then the archive, and answers with the
*final* path - that is what makes `blocks_02` reach `blocks_01`'s paper through
`default_hint.png`. Sounds go through `Engine::playSound(filename)` straight into
`Manager<Sound>::inst().request(filename)`, which resolves against the asset root
mounted in `main.cpp` and therefore always lands inside `data.zip`. Nothing in
that path knows a level is loaded, let alone which skin it wears.

The shape that fits the tree: keep `playSound` taking a bare filename, and give
the resolution a hook - the level, when it has a skin, answers "this name comes
from here instead". `p_skinFilenames` is a fixed table of eleven entries, one per
`SKIN_*` slot, so sounds cannot join it as they are: there are fifty-odd effects
and a skin would override two or three. A per-skin `sounds.xml` listing only what
it replaces is the smaller answer, and it can share the file `data/sounds.xml`
already uses for playback gains rather than inventing a second format.

Four things will need deciding, and each is a trap:

- **Which sounds may be overridden.** A skin taking over `screenshot.ogg` or the
  menu jingle is nobody's idea of a skin. The set that belongs to the *level* -
  blocks, machines, doors, weather - is not currently marked as such anywhere.
- **`gs_loading.cpp` preloads every sound by name**, and `verify.py`'s `sounds`
  check enforces that a `playSound()` name is preloaded, or the first play is
  silent while the file is read. A skin's sounds are known only once a level is
  loaded, so they need loading at `Level::loadSkin` time, not at startup.
- **The cache is keyed by filename.** `Manager<Sound>` hands out one `Sound` per
  name; two skins overriding `push.ogg` differently would collide unless the key
  becomes the resolved path, which is what `getSkinFilename` already returns for
  pictures.
- **`Sound` looks up its playback gain once at construction** out of
  `data/sounds.xml` (`audio-video.md` has the mix). A skin's own file needs the
  same treatment, or an imported effect plays at whatever level it was exported
  at while the shipped ones sit 6 dB down.

The export side is free: `Transfer` copies a skin archive as it stands, so an
`.ogg` inside it travels with everything else.


31. Menu music that picks up where it left off, with a slider of its own  - **DONE**
-------------------------------------------------------------------------------------
`Engine::playMusic` remembers where a track was stopped (`musicStoppedAt`, filled
by `stopMusic()` from the stream's read cursor) and resumes the menu's there, so
switching from the editor to a level and back no longer restarts the piece from
zero - which, with a track long enough to sit with, turned into a nag.

The menu's music has a volume of its own, `<MenuMusicVolume>`, for whoever tires
of the music that follows them around: the menu, the level selection and both
editors play it, and `playMusic`'s third parameter says a track is theirs.
`<MusicVolume>` and `Engine::musicVolume` kept their names and now mean the
levels' music and the ending's; the options call it *Game music*. A `config.xml`
without the new key hands its one music volume to the menu as well, so nobody's
menu comes back louder than they left it; with no `config.xml` at all both start
at the same default. Which volume a track follows is the stream's to know
(`StreamedSound::setMenuMusic`), not the engine's, because two tracks overlap at
every switch and each fades at its own.

The options window could not grow - it is 465 rows of 480 - so the third slider
took the row the Details heading had: Details now stands beside its buttons, and
the three slider labels went into the small font, which keeps the sliders 214
pixels long where the large one would have left 189. `LinuxBuild/test/volume.sh`
is the check (`testing.md`).


32. A sound when a hint note opens  - **DONE**
-----------------------------------
`hint.ogg` in the tick the note opens and `hintscroll.ogg` in the tick the paper
sets off, unrolling or rolling up, under `Level::isHintScroll()`; a motion cut
short fades its rustle out (`hint.cpp`). Both recordings went through the stock's
treatment (`audio-video.md`), and `hintscroll.wav` lost a 135 ms noise floor
ahead of the rustle that would have put the sound that far behind the paper.
Item 30 would give a skin's own panel its own sound.


33. Draw the keycap frames behind the text  - **DONE**
--------------------------------------------------------
A frame was drawn over the letters it surrounds, and where the text sits a row
high in its box - which a small font cannot always avoid, see the keycap notes in
`gui-text.md` - the top edge crossed the capitals. `Font::drawText` now puts the
frame quads up before the glyph quads, so the same overlap passes behind the
letters and cannot be seen.

It came to the two `renderer.quads` calls swapping places, as the entry
predicted: `buildText` had already collected the frames into the cached entry's
`keyBoxes` in the same walk that lays out the glyphs. The `setTexture` moved down
with the glyphs, since the frames carry no texture of their own and were only
replacing what it had just bound - which is where the editor scene's one draw
call went.

Measured against the frame oracle: of the nineteen scenes exactly the three with
a keycap in them moved, and by 37 pixels (`help`), 210 (`hint`) and 3 (`editor`).
The hint note is where it shows, its font being the one whose letters are taller
than their line: the frame's top edge ran through the ascenders of `Left Shift`
and now runs behind them. Draw calls a frame are unchanged in `help` and `hint`,
and one lower in `editor`.


34. Switch the language inside the hint editor  - **DONE**, without a switch
-----------------------------------------------------------------------------
The preview follows the caret: `languageAtCursor` looks for the last `§xx:`
marker before it, and `Hint::setPreviewLanguage` bakes the preview in that
language, falling back to the game's own where the caret stands in text every
language shares. So checking that a note fits its paper in both languages is
putting the caret in the other section. Nothing touches `Engine::setLanguage`,
so the player's setting and the editor's captions stay put, which answered both
open questions of this entry at once; `Engine::localizeString(text, language)`
is the overload it needed.


35. Close the hint note with a click, and spend the input that does it  - **DONE**
----------------------------------------------------------------------------------
One press does one thing, in the order this item asked for. Paused, any key or
a click on the field only ends the pause; with a note open, Return, Escape,
Space or a click on the field only puts the note away - the click wakes no other
character and works no switch. Every other key is the game's while a note is
open: an arrow walks off the field and the note closes behind the character, so
running past a note never stops, by key or by drag. The Menu button is no part
of the field and opens the menu either way.

A key is offered to `GameState::takeKeyPress` by `Engine::update` before the
actions and the GUI see it, and a key taken fires no action and never reaches
the GUI, so the key that resumes takes no step and Escape opens no menu; held
on, it walks once the repeat delay is over. A click is the GUI's, which alone
knows where it went, and `GameGUI::onMouseDown` - the field's own - is where it
ends the pause or puts the note away. The engine's own keys - mute, screenshot,
video - are never taken, and nor is a modifier bound to nothing, so F11
photographs the pause and Alt+Return does not end it. `input.md` has the rest,
and the second level of `drag.sh` the checks.


36. Let the details setting reach the text shadows
---------------------------------------------------
Every string is drawn three times: `Font::renderText` lays down two offset copies
in black before the text itself, and `Engine::getDetails()` is not asked about
it. Level rendering, the weather and the lightning all consult it; the font does
not, so the one thing drawn on every screen in the game ignores the setting
meant for exactly this.

`Font::Options::shadows` is where it would go, and its name is the first thing
to fix: it reads as a count and is an offset style. Both non-zero values draw
**two** samples - 2 gives (2,1) and (1,2), 1 gives (1,0) and (0,1) - and the
alpha is divided by the number of them, so dropping one is a matter of changing
`0.7 / numSamples`, not of leaving a hole. 0 already means none, which is what
the credits use.

Where it is worth most is the browser, though less than when this was written:
both builds lay a string out once and draw the cached arrays three times, so a
dropped sample saves a draw call per string per frame rather than a whole walk
over the text, which on a phone is still worth having and is no longer the
headline.

Two things to decide:

- **Whether the setting picks the sample count or the whole style.** One sample
  at an offset of (1,1) is cheaper than two and still reads as a shadow; two
  exist to soften the corner.
- **Who wins where a caller already asked.** `gui.cpp`, `hint.cpp` and the
  credits all set `shadows` themselves, so the details setting has to be a
  ceiling over what they ask for rather than a replacement - the credits' 0 must
  stay 0 at any detail level.


37. SDL 1.2 -> SDL 3, planned and deliberately not done
--------------------------------------------------------
Surveyed in depth and written up in `SDL3-MIGRATION.md` at the repository root.
**The decision was not to do it**, and the plan exists so that decision can be
revisited from evidence rather than from memory.

Why it is worth doing eventually: Emscripten's SDL 1.2 is a 134 KB hand-written
*JavaScript* reimplementation, and `WebBuild/platform_stubs.cpp` exists only to
patch its gaps; SDL 1.2 has had no upstream since 2013; 2.4 MB, 170 tracked
files, 67 `.vcxproj` entries and two vendored patches would leave the tree; and
`rememberWindowPlacement` and its neighbours, wholly inside `#ifdef _WIN32`
today, become portable and therefore testable.

Why not now: seven of the ten surveyed areas came back **hard** after adversarial
review, the estimate is 39-55 engineer-days plus about nine hours on a Windows
machine, and **not one MSVC compile happened anywhere in the survey** - the
largest cost centre is the least verified part, on the platform the game
actually ships. The failure mode is the expensive kind: SDL3 does not break this
tree loudly. The sharpest of the proven landmines is that
`LinuxBuild/linux_window.cpp` wraps its whole implementation in `#ifdef
SDL_VIDEO_DRIVER_X11`, a macro SDL3 does not publish - after a header rename both
functions compile to `return false` with no error and no warning, and Linux
fullscreen is simply gone.

**Item 54 made the browser half smaller since the plan was written.** The plan's
first kill switch was whether Emscripten's legacy GL emulation could be brought
up under a context SDL3 created, and one of its three landmines was GLU vanishing
from SDL3's Windows headers. There is no emulation and no GLU in the tree any
more: the browser build links plain WebGL, so what is left to prove is that the
context SDL3 creates is the one Emscripten's WebGL library serves. The plan says
so where each of those stood.

**Not a reason to do it, contrary to a first reading:** the licence. SDL 1.2 is
LGPL 2.1 and is statically linked, but the game is GPL v3 with its complete
source published, which more than satisfies LGPL 2.1 section 6 - see the LICENCE
section of `Blocks5/libs/sdl-1.2.15/PROVENANCE.txt`. `shine` is in the same
position. Nothing has to change.

Two things settled while planning, kept because they are cheap to lose and
expensive to rediscover:

- **Main callbacks do not require `SDL_MAIN_USE_CALLBACKS`.**
  `SDL_EnterAppMainCallbacks` is declared unconditionally, so `main.cpp` keeps
  its own `main()` and its SEH crash handler, and MSVC's `/Yu` rule - which
  silently discards anything written above `#include "pch.h"` - never gets a
  chance to bite.
- **A classic `main()` with `emscripten_set_main_loop_arg` works against SDL3 in
  the browser**, measured: 45 frames, 7 events, `driver=emscripten`, WebGL 1.0.
  So the callbacks restructure is a preference and SDL3 is the goal, which is
  what makes the retreat in the plan real.


38. A finger cannot scroll a list  - **DONE**
---------------------------------------------
A finger drags a list's items, as on a phone; `gui-text.md` has how. The gesture
sits above `GUI_ListBox`, as planned here: an element says where it pans
(`GUI_Element::pansAt`), and `GUI::update` holds a finger's press there back until
the finger lifts within the slop - a tap, handed over as the press and its release
in one tick - or moves past it, after which the element hears `onPan`, a new event,
and never the press. `GUI` runs the glide after a flick as well. What must not be
undone by accident:

- **The press is held back, not taken back.** Selecting on the press and putting
  the selection back once the finger drags would fire `changed` twice for every
  scroll, and in the select screen each of those loads a campaign's preview.
- **The element follows from the edge of the slop**, not from the press, or it
  would jump by the slop the moment it starts to follow.
- **The bar stays a control.** A mouse has no other way down a list but the
  wheel, and the bar costs a finger nothing now that the items move.

The multi-line edit box pans too, up and down: a finger dragged in its text
scrolls it and a tap puts the caret, so a finger selects text with Shift and the
arrows rather than by dragging, which a mouse still does. Each element's step is
`GUI_ScrollBar::scrollBy` on the bar it scrolls. `touch.sh` and `mobile.js` have
the checks.


39. The level editor paints a line to wherever the finger last was  - **DONE**
-------------------------------------------------------------------------------
`LevelEditorGUI::onMouseMove` interpolates from `oldCursor` so a fast drag leaves
a continuous stroke, and `oldCursor` was never cleared on release - invisible
with a mouse, a line between two strokes with a finger. `onMouseDown` sets it
now, on the press and to the press position, and only when `realDown` (the
interpolation calls `onMouseDown` for every cell with the flag false).
`WebBuild/test/editorstroke.js` is the check, and it has to be a browser, since
CDP can press without a move before it and a mouse cannot.


40. A pad button says which key it sends; it does not say what that does
------------------------------------------------------------------------
The on-screen pad's key buttons are labelled `Shift`, `Ctrl`, `Tab`, `F5`, `F10`
and `Esc` - the keys they dispatch - and not `Bomb`, `Put`, `Swap`, `Retry`,
`Hotel` and `Menu`. The reason is that the label has to be true, and only one of
the two always is: the pad sends a **fixed** key (`KEYS` in
`WebBuild/touch_controls.js`) and the game's action layer maps it, so a rebinding
in the options dialog moves the meaning and leaves the key alone. A button
reading `Bomb` after the player has bound something else to Shift is simply
wrong, and nothing would ever correct it. The other half of the argument is that
the game goes on naming keys by name - in the hints, in the help table, in the
options dialog - and a thumb should be able to find the button that sentence is
talking about. The words are the game's own, shortened from
`$VK_KEYBOARD_LCTRL` and its neighbours in `data/languages.txt`, and they follow
the language the game settled on rather than the browser's, through
`Engine::publishLanguage()`.

What is missing is the *other* information: what the key is for. The answer is a
symbol beside the name rather than instead of it - a fused bomb on the key bound
to `$A_PLANT_BOMB`, an inert one on `$A_PUT_DOWN_BOMB`, three figures with arrows
between them on `$A_SWITCH_CHARACTER`. A picture needs no translating, which is
the same reason the four arrows of the d-pad and the fullscreen button's corners
are drawn and not written (it keeps that file plain ASCII).

Two things to settle first, and the second is the real work:

- **Where the art comes from.** The pad is DOM and not GL, so it cannot sample
  the sprite sheet the game draws from - and the sheet is inside `data.zip`
  behind its password anyway, which no page script can open. So these are new
  drawings, inline in the page as SVG or as a data URI, in the idiom
  `WebBuild/make_icon.py` and `make_text.py` already use for the icons and the
  boot line: generated at build time from something committed, never fetched.

- **Which button gets which symbol.** That is a question about the *current*
  bindings, and the pad does not know them - by design, since not knowing is
  exactly what lets a rebinding work for free. Baking the symbol to the default
  binding would reintroduce the lie the key names were chosen to avoid, only in
  a form that cannot be read off the screen. So the pad needs the bindings
  pushed to it, which is the channel `publishLanguage()` has already opened: the
  same idea, carrying `$A_*` names per key instead of a language, republished
  whenever the options dialog changes one. Until that exists the symbols would
  be decoration that is right by luck.

Item 22 (tap radius) is the neighbour: both are about a button a finger has to
find, one by size and this one by what it says.


41. Blurred shadows in one pass, with a shader  - **NOT DONE**: a soft shadow does not fit the game
---------------------------------------------------------------------------------------------------
**Tried on real frames and decided against.** Levels 5, 19 and 40 were each
frozen at one seeded tick and rendered four times by a switch in `Level::render`
that was never committed: as the game draws them, without the shadow pass, with
the shadow casters black on white, and with the whole middle ground the same
way. A page then blurred the casters' mask with a Gaussian, shifted it and
darkened the shadowless frame wherever the middle ground did not cover it,
which is what a shadow map blurred in a texture of its own would draw, with
sliders for the blur, the offset and the darkness. The author's verdict: it
does not fit the game. Every edge in the art is a hard pixel, and the gradient
a blur brings has no place among them, so the shadows stay as they are. A soft
edge built of whole pixels - dithered, or a few flat steps - was not tried.

What follows is the entry as it stood before that.

Every shadow in the game is the same geometry drawn again in black at an offset:
the tile grid and the objects three times at (2,1), (1,2) and (2,2)
(`Level::render`), every string twice at the first two of those
(`Font::renderText`), each sample at `0.7 / numSamples` so that the copies sum to
one shadow. Two offset copies of a hard-edged glyph are not a blur, they are a
double image; what softness there is comes from the corner where the two overlap.
Draw the shadow **once** instead, in a fragment shader, with a real falloff.

It is worth doing twice over: one draw in place of two or three on everything the
game puts on the screen, and it retires the sample count that item 36 was going
to hang a detail setting on.

Three things are in the way. The fourth this entry once named - that there was no
shader path for ordinary drawing - went with item 54: everything draws through
the renderer's own program, so a shadow stage is an addition to it and not a new
kind of pipeline.

- **The atlases have no margin to blur into.** A shadow computed from the same
  texture fetch needs taps around the sample point, and the glyph rectangles in
  `data/font.xml` sit about five pixels apart with six pairs touching outright
  (measured over all 256 entries), so a tap would pick up the neighbouring
  letter. `sprites.png` and the tile sets are packed the same way. Either every
  atlas gains a margin - which moves every rectangle in every `*.xml`, skins
  other people made included - or the shadow comes from a silhouette rendered
  into a texture of its own, which is the second pass this item set out to
  avoid. Item 51 would repack the small textures anyway, and a margin is a
  question to settle in the same breath.

- **The shadow is not one silhouette.** `Level::render` draws the tile shadow and
  the object shadow from separate passes at the same offsets, objects opt out of
  it with `OF_NO_SHADOW`, and the text shadow has to cover the keycap frames,
  which carry no texture at all. A shader handed "the frame" would shadow
  everything on the screen, the GUI over it included.

- **What it should look like is a taste decision, not an optimisation.** The
  shadow today is two pixels down and to the right and hard-edged; a soft one
  changes the look of every screen in the game. `u_crt.cpp`'s halation is the
  precedent for both halves of that - two rings of four taps thresholded in
  linear light, and a slider rather than an imposition.


42. Clamp the vertex colour where it is free, not on the CPU  - **DONE**
------------------------------------------------------------------------
The game hands the renderer colours above 1 on purpose - the exploding bomb's
shine, the teleport swirl's red, the spark bursts - and relies on the clamp that
desktop GL applied before the texel multiply. The browser's emulation clamped
`colour * texel` instead, which ate every falloff, and a CPU clamp under `#ifdef
__EMSCRIPTEN__` stood in for it. The renderer's own vertex shader does it now on
every platform, `v_color = clamp(a_color, 0.0, 1.0)`, and `clampColor()` is gone
with the colour arrays it guarded (`rendering.md`).


43. One quad budget for all fonts, and a way to say "do not cache this"  - **DONE**
-----------------------------------------------------------------------------------
`QUAD_BUDGET` (8192 quads, 512 KB) is shared across every live font, evicting the
oldest entry wherever it lives, and a `cache` parameter on `renderText` that never
reaches the key exempts the credits, whose animated `charScaling` ran 0% of 244
lookups hit with 212 evictions; every other screen already hit 100%, so this is a
correct ceiling rather than a saving. The `SDL_GetTicks()` eviction stamp became
a counter, since the clock wraps at 49.7 days. The bigger half was `measureText`,
which walked the same strings and kept nothing; it is cached in two tiers now, so
a string that is drawn is measured for free and the help page went from 2448
walks to 66. `gui-text.md` has the caches.


44. Cache the GL state, or decide once and for all not to  - **DONE**, then superseded
--------------------------------------------------------------------------------------
A `GL::` state layer stood between the sprite batch and the renderer for a while,
and what it taught is worth keeping: the saving was never the redundant state
calls (28 of nearly five thousand a frame) but the batch flushes they caused - a
bind of the texture already bound broke the sprite batch around every shine, and
routing it through a cache took a night-vision level from 1.1 to 19 quads per
draw. Item 54's renderer keeps the record itself, compares the texture and the
blend per quad and flushes only on a real change, so the layer, its read-back
check and its `verify.py` checks all went with it.


45. The window creeps where the taskbar is not at the bottom  - **DONE**, unverified
-------------------------------------------------------------------------------------
`GetWindowPlacement`'s `rcNormalPosition` is in workspace coordinates and
`SetWindowPos` takes screen ones, so with the taskbar at the top or the left
every save and restore shifted the window by its height. `SetWindowPlacement`
takes the rectangle in the coordinates it came from, replays `showCmd` and puts
an off-screen window back on a screen. Two more came out of the same search: the
placement is remembered before a fullscreen switch, while the window is still
the one `config.xml` is about, and a maximize survives Alt+Enter twice because
`DIB_ResizeWindow` does nothing to a maximized window. All of it is inside
`#ifdef _WIN32`, so `Tools/syntax.sh` is the only check that has seen it;
`rememberWindowPlacement` logs both rectangles so that one line of `log.txt` says
whether a machine's work area starts at (0,0).


46. Open the loopback capture when a recording starts, not at every start  - **DONE**, untried on Windows
---------------------------------------------------------------------------------------------------------
The capture is open while a video is being made and at no other time:
`AudioCapture::start()` opens the device on a thread of its own and `stop()`
closes it, so a desktop that shows a recording indicator shows one for the
recording and not for the whole session. The game never waits for it: `start()`
returns at once, and what the device takes to open goes into the video as
silence, by the clock, in front of its first samples. Measured with PulseAudio
16.1, a null sink and the game's own output playing into it, the stream is there
2 ms after `pa_simple_new` is called and its first samples arrive 8 ms after
that - in `record.sh` the sound starts 20 ms into the video, as it did with the
stream always open, which is the MP3 codec's own delay. A stream opened per
recording also starts empty, so the backlog the old one was read continuously
against cannot arise: left unread for 2 s, a stream had 2.27 s waiting.

What the measurement also showed holds whichever way the stream is opened. With
no buffer attributes, as the game asks for none, a record stream's fragments
follow the sink, and a sink driven only by a player that asked for 2 s of buffer
delivers in 2 s fragments: the first samples came 1.8 s after opening, then 1.96 s
at a time. The game's own output asks for 60 ms and holds the sink at 20, so a
recording of the game never meets that; asking for small fragments instead would
pull the sound card's latency down for the length of every recording, and was
left alone.

Where the device will not open when a recording starts, the video gets a silent
track as long as its picture, and the log says why when it ends: the HRESULT
under Windows, PulseAudio's error under Linux. Tried by killing the server before
F12: 4.90 s of silence against 4.93 s of picture, and *Could not open the monitor
of the default sink (Connection refused)*. `LinuxBuild/test/record.sh` checks the
rest (`testing.md`).

**The try on Windows**, where the same was written without a machine to run it
on:

1. Record a video with F12 in a level with music, and stop it. `log.txt` has
   *Recorded the video's sound from: <device> (loopback)* at the end of it, and
   at the start of the game only *Recording audio by loopback, for each video
   while it runs*.
2. The video plays with its sound, in step with the picture: a bomb's bang with
   its flash.
3. Whatever Windows shows for a program that records sound - the volume mixer,
   a privacy indicator - shows the game only while a video is being made.


47. tellStream() reads the decoder thread's position without a lock  - **DONE**
-------------------------------------------------------------------------------
`StreamedSound` holds `p_streamLock` around every read, seek and tell of its
stream, so `Engine::stopMusic()` asking the position while the decoder thread is
still inside `ov_read` is no longer a data race: libvorbis keeps no lock of its
own. The format getters read constants and go without, and in the browser, which
has no decoder thread, the mutex costs nothing (c9726cf; the seek in 781456b).


48. adjustText can break a line inside a keycap whose key name has a space  - **DONE**
--------------------------------------------------------------------------------------
A key name can hold a space - `<k>Num Enter</k>`, which
`%BINDING{$A_SAVE_IN_HOTEL}` expands to - and the backward search for a break
point took it for one, leaving `<k>Num` at the end of a line and `Enter</k>` at
the start of the next, a frame drawn across a line break. `118f90b` taught the
search to skip a keycap's inside as it skips a tag, and a keycap that does not
fit to break before it at the last space outside one. `smoke.sh` holds it: the
hook's `wrap` lays three texts out at every width from 1 to 600, in both fonts
the GUI wraps with, upright and slanted, and no line may stop inside a keycap.
With the guard taken out, 1450 of the 7200 answers did.


49. CLAUDE.md is 194 KB, and every session reads all of it  - **DONE**
-----------------------------------------------------------------------
The first pass took 16% off by cutting retellings and moving the reasoning about
one file into that file; item 53 then split the rest into path-scoped rule files.
Verified by extracting every identifier, filename and number from the old file
and diffing against the new one.


50. OpenGL 2.0 is a requirement now, not a hope  - **DONE**
------------------------------------------------------------
Framebuffer objects, GL 2.0 shaders and vertex buffer objects are what the game
is built on; `GLExtensions::init`, `createFrameBuffer` and `createUpscalerGL`
end the program with a message where one is missing. Vertex buffers are core in
GL 1.5 (2003), shaders in 2.0 (2004), FBOs an EXT from 2004, and both software
rasterizers the tree is tested against carry all three. Gone with the fallbacks:
`-nofbo`, `-noshader`, `useFrameBuffer` and its twenty branches, the 640x480
window pin, `Hint::renderNoteFlat`, `Upscaler::isAvailable` and the options
dialog's reflow. The message is the part worth getting right: it names the
missing group and the `GL_VERSION` / `GL_RENDERER` / `GL_VENDOR` strings,
because the case it is written for is Windows with no GPU driver in play - a
fresh installation, safe mode, a VM, an RDP session - falling back to the GDI
Generic renderer, OpenGL 1.1, and seeing "GDI Generic" in that box turns a
support mail into a self-fix. `fatalError()` (`fatalerror.h`) is the one way the
game gives up, written once per platform.


51. Throw every small texture into one atlas so a bind stops breaking the batch  - **DONE**
--------------------------------------------------------------------------------------------
The renderer batches until the texture or the blend changes, and the texture was
what changed: 18 of a level frame's 24 draws, 26 of the menu's 29. `TextureAtlas`
puts the pictures that can share into pages of 2048 square, capped by
`GL_MAX_TEXTURE_SIZE` and added on demand up to four, and the draws a frame fell
to this:

    menu    29.0 -> 6.0      night   24.0 -> 14.0
    plain   16.4 -> 7.4      lava    24.2 -> 14.2
    toxic   21.0 -> 10.0

**The page size is not the largest the machine would give**, and that was
measured rather than assumed. The resident set - `data/` and one skin - is 32
pictures and 8.7 Mtexel, of which 6.2 can be packed; two 2048 pages hold that,
where one 4096 page would allocate 64 MB to keep 25 MB of pictures. llvmpipe
reports 16384 and SwiftShader 8192, so two pages is what every machine tested
gets; the GL 2.0 spec guarantees only 64, which is why it is asked at startup
(`GLExtensions::maxTextureSize`) instead of assumed.

**A picture says at its request whether it tiles**, because that is the one
thing which decides whether it can share. `Manager<T>::request` carries the
resource type's options, and `Texture::WrapMode` is three:

    WM_CLAMP   nothing samples outside the picture; gutter copies its own edge
    WM_WRAP    Renderer::tiledQuad cuts it; gutter copies the opposite edge; packs
    WM_REPEAT  GL wraps it, so it needs a texture of its own

Only the weather is `WM_REPEAT` - rain, snow and the two clouds, whose uv is
rotated with the scroll, so the cuts a split would need are not axis-aligned in
screen space and the pieces would not be quads. The lava's two 16x16 tiles are
`WM_WRAP` and sit in a page with the sprite sheet they were cut from: they span
exactly one copy at an offset, so `tiledQuad` cuts each into two or four pieces
that sample one copy each.

**The gutter is exact, not a fudge.** Linear filtering reaches one texel past
the coordinate it was given and there are no mipmaps anywhere in this game, so a
copy of the picture's own edge returns the same texel `GL_CLAMP_TO_EDGE`
returned, and a copy of the opposite edge the same texel `GL_REPEAT` returned.
Which of the two a packed picture gets is a live question with a wrong answer
that looks right, and item 60 is what decides it - the foot of that item has the
argument and the measurement.

**The arithmetic is exact**, because a page's edge is a power of two:
`px/pageEdge` and `origin/pageEdge` are both exact in float and their sum is
exactly `(px + origin)/pageEdge` - measured, 0 mismatches over 200,000 random
float32 cases, since scaling by a power of two commutes with rounding. All
twenty oracle scenes were byte-identical when the atlas went in.

**That is the formula being exact and not the picture.** What it does not give
is invariance when the origin *changes*, and a repack changes it - so does
adding a picture, which shifts what the packer does with the rest. Packing the
renderer's own block and disc moved five scenes by a pixel apiece (see the foot
of item 60). The atlas is not sampling-neutral for soft, sub-texel geometry, and
a byte-identical oracle after a packing change is a result worth being pleased
about rather than one to expect.

**Nothing had to be told a picture had moved**, and that is the property the
whole design rests on: uv is written in the picture's own texels everywhere in
the tree and turned into the page's in `Renderer::pushQuad`, the one line every
quad passes through. So the tile grid's cache, the font's and the lightning's
stay valid across a repack, and no `layerDirty` is set.

**Fragmentation is repacked, and only when the room is needed.** A rectangle
given back is joined to any neighbour it makes a rectangle with; where a
reservation still cannot be met from the pieces, `Engine::update` repacks at the
top of the next tick - a point where the renderer holds nothing - by copying
each rectangle with its gutter to its new page with `glCopyTexSubImage2D`, both
ends in GL's own coordinates so nothing is flipped, and telling each picture
where it now is. Without the joining a smoke run repacked seven times; with it,
once, settling at two pages.

**A test-hooks build checks the rule on every quad** (`Renderer::checkTiling`):
a quad may sample outside [0,1] only from a texture declared `WM_REPEAT`. It
found one the twenty oracle scenes do not - `Crossfade` kept the frame copy's
texel scale and rebuilt a bare ref from it, dropping the flag that says that
ref's negative y wraps on purpose.

What is left of the texture changes is the four weather pictures and the frame
copies. Cropping the art would shrink the pages further, but not safely as a
blanket pass: a free crop moves the origin of 11 of the 28 packable pictures,
seven of them sheets addressed by hardcoded source coordinates, and trimming
only the right and bottom recovers 40 percentage points of the 41.

52. Documentation that describes one file belongs in that file  - **DONE**
-----------------------------------------------------------------------------
The rule stands in `CLAUDE.md`: orientation and what spans files there and in
the rule files, the reasoning about one file's internals in that file.
`u_crt.cpp`, `u_sharpfit.cpp` and `audiocapture.cpp` were the moves; the survey
found that most of what looked like duplication was already in the code, so the
rest was deletion. The ceiling to work against is `verify.py`'s `comments`
check, 50% of `//` lines to code lines on files of at least 100 code lines; a
`/* */` block counts as code there.


53. The detail in CLAUDE.md belongs in path-scoped rule files  - **DONE**
--------------------------------------------------------------------------------
`CLAUDE.md` is the orientation and `.claude/rules/*.md` the detail, one file per
area, each loading itself for the globs in its front matter. The rules every
source obeys stay in `CLAUDE.md` as one-liners, since a path-scoped rule cannot
help before its file is opened, and `objects.md` repeats the drawing rules in
short form because every object source loads it and none of them loads
`rendering.md`.


54. One renderer in place of the sprite batch and immediate mode  - **DONE**
-----------------------------------------------------------------
One `Renderer` that every draw goes through, batching by itself and flushing
only where the texture or the blend changes - the two things that alternate per
quad - with everything rarer (scissor, colour mask, stencil, an offscreen target,
a 3D projection) a scope that flushes at both ends and restores what it found.
The transform is baked on the CPU in GL's own float arithmetic, the vertex is 2D
and 32 bytes, one GL 2.0 program serves textured and flat drawing alike through
a built-in white texel, and painter's order holds by construction. Raw GL
survives only in the files that own it, inside a `Renderer::DirectGL` bracket,
and the browser build links plain WebGL with no emulation, so a fixed-function
call anywhere is an undefined symbol at that link. `rendering.md` has the design
and `perf.md` the numbers it bought.

Done in four stages, each proved on the frame oracle (`testing.md`): the
oracle's nineteen scenes first, then the renderer under the level, then every
remaining `glBegin`, then the emulation cut out of the browser build. Where a
pixel moved, the cause is one of four, and each is a fact about the renderer
now: points became discs from the built-in texture; the lightning's trapezoids
split along the other diagonal than an array-drawn quad did; the editor's
smoothed lines became one-pixel hairlines; and a corner or an interpolated texel
on a rounding boundary lands one level over where the vertex stage's float order
differs from the fixed function's. Items 42 and 44 went with it, and item 51's
atlas came after it on the ground it laid; the tag `render-baseline` marks the
last immediate-mode binary.


55. The laser beam leaves the emitter half a pixel beside its ruby  - **DONE**
------------------------------------------------------------------------------
A parity problem rather than a rounding one. Both emitters trace from
`getShownPositionInPixels() + 7.5`, the centre of pixel 7, while a 16-pixel cell
has its centre on the boundary between pixels 7 and 8 - and that boundary is the
line the art is drawn about: the laser's ruby has its two strong columns at 7 and
8, and the light barrier's lens is symmetric to the pixel about it in all four
shipped skins. A quad lights a pixel whose centre falls inside it, so the core
lit column 7 alone and the beam left the emitter beside its ruby.

The drawing adds `BEAM_DRAW_OFFSET` (`object.h`, the reasoning in `object.cpp`)
in `Laser::onRender` and `LightBarrierSender::onRender`, and every cross-width
there is now an even number of pixels, which at that centre is the only kind
whose edges land on pixel boundaries: an odd width puts its two edges on two
pixel centres and leaves the fill rule to decide, and a width under one pixel
passes between them and draws nothing. The laser's core is 2, its glow 6, its
caps 4 and 6; the light barrier's core is 2, its glow 4, its caps 2 and 4.
Measured on the oracle's `lava` and `night` scenes, for a beam pointing left, one
pointing right and one pointing down: the core lit cell pixel 7 alone before and
lights 7 and 8 equally now, with the glow symmetric about them.

What must not be undone: the traced points are untouched, because the hit test
reads the same list - `isFreeAt2`, `reflectLaser` and the `destroyTime`
countdown. `Level::renderBeamShines` needed nothing, since it already re-bases
the beam onto the cell's centre: it subtracts the 7.5 the trace added, and
`renderShine` centres its disc on the cell.

56. Drive the character with the mouse  - **DONE**
--------------------------------------------------
Drag a character to the tile it should go to and it walks there while the
button stays down. The drag begins on the character - the same press that
wakes one up takes hold of it, and a drag from empty ground steers nobody. A
drag carrying the right button plants a bomb in the direction of the step, one
carrying both puts a bomb down there - the two things `Player::onUpdate`
already did for a direction with Shift or Ctrl held. And a click on what the
character is standing next to works it, which is how a switch is reached with
the mouse.

It is a device rather than a special case: `Engine::updateMouseDrag` sets six
virtual keys the way a joystick hat's four are polled, and `Player` still only
ever asks for the action. What the engine cannot know is where anybody is, so
`GameState::getMouseDragCells` hands it the active character's cell and the
cursor's, and only `GS_Game` answers.

Four decisions the work turned on. The keys are **held, never pulsed**: a
press landing while an action's repeat counts down goes into that action's
buffer and is played out later, so pulsing would stack steps up and walk on
after the player let go. **One axis moves at a time**, committed until it runs
out, so the path is two straight legs - a staircase is no faster, but it is a
path nobody would walk by hand on the keyboard, so allowing it would be an
advantage for nothing. **A direction the character cannot go is never
commanded** (`canMouseDragStep`, and `move()` itself in `simulate` mode): a leg
that has walked into something is over as surely as one that has run out, and
the other axis takes over and walks round the obstacle - held against the wall
instead, the key would keep the leg alive and the axis that could still move
would never get its turn. `simulate` takes every decision `move()` takes and
performs none of them, the recursion into the pushed object included, so a
chain of blocks against a wall answers no at whatever depth the wall stands
while a single block with room behind it still answers yes. Asking beats trying
because trying is not free: a walk into a switch *works* it, so a drag that
felt its way round an obstacle would flip whatever it brushed. And the
**buttons are latched** when the drag sets off: on the way into a
two-button grip there is a tick with only the right button down, which is the
gesture for a *lit* bomb.

That last rule is what the click is for. A switch or a magnet is solid and
fixed and does its whole job in `onTouchedByPlayer`, which is reached by
walking into it, so refusing blocked directions would have put them out of a
mouse player's reach. `GS_Game::bumpCell` has two guards - orthogonally
adjacent, and only where the character *cannot* go there, so a click is never a
step and never a push - and leaves the rest to `Player::move`, which is the
point: a click reaches exactly what a walk that way reaches. A panel falls out
of it for nothing, being walked onto rather than into; so does a switch behind
a solid tile, which `move` refuses to touch through.

Two more that fell out of the plan rather than into it. The drag binds as an
action's **third** source, because both real slots are taken on all six actions
and worth keeping, and a gesture is its own binding - so `tertiary` is set from
`main.cpp` and neither the options dialog nor `config.xml` knows it exists. And
the six keys sit directly behind the keyboard block so that their base is a
constant: `main.cpp` registers its actions before `Engine::init` builds the
table, and a base discovered during init is still `-1` when the binding is
made. That one shipped broken once, silently, which is why
`LinuxBuild/test/drag.sh` exists - it reads the character's cell and the state
of the lights out of the test hook, because these gestures steer the level and
no widget can be asked whether they worked, and it plays a level of its own,
because the geometry a drag has to walk round is the test.

Two things drop a drag: the menu opening (`Game.ShowMenu`, which Escape and the
on-screen button both go through) and losing focus, which now clears the held
mouse buttons as it already cleared the held keys, since no release arrives for
either. `input.md` has the rest, and the in-game help lists both gestures.

57. One floating-point type  - **DONE**
---------------------------------------
One type for everything the game measures, and it is `float`. The values are
pixels (at most 640), cells (40 by 25), fractions of a tick and colour
components, and a float's 24-bit mantissa holds all of them exactly or to a part
in sixteen million. `Vec2d` and `Vec4d` are gone, their typedefs with them, and
so is the seam they sat on: 274 `Vec2d`, 360 `Vec4d` and 14 `static_cast<Vec4f>`
down to none, 54 `static_cast<double>` down to two.

**Two mentions of `double` are left in the whole of `Blocks5/src`**, and both are
the same thing: `EM_ASM_DOUBLE` and the lookahead beside it, where a JavaScript
number is an IEEE double and nothing else will do. The game's own arithmetic has
none.

Two changes got the last of them out. The wall clock became an **integer**:
`getExactTimeUS` counts microseconds since the first call, because every caller
reads the difference of two readings and a count cannot drift at all, where a
float of seconds steps by 244 us an hour in and a double only pushes that out
instead of removing it. Windows has `QueryPerformanceCounter`'s int64 and POSIX
`tv_sec`/`tv_nsec`, so two of the three platforms never see a floating-point
value; the browser converts once from `emscripten_get_now`, which is a JS number.

And every growing animation is formed from that integer: each is `rate * clock +
base`, a straight line in an exact counter, and `clockPhase`, `scrollOffset` and
`wrapTextureOffset` (`util.h`) are where that happens. All three are `float`,
which was measured rather than assumed: the clouds' one-texel-a-tick step comes
out exactly 1.0000 for as long as twelve hours in a single level, 0.5 to 1.5
after a day, a stutter after three, and `Level::time` restarts at every level.

Only the texture offsets reduce. A sine's argument does **not**: `sinf` and
`cosf` reduce against the real pi themselves and land 3e-08 from the true value
at any clock, where a `fmodf` by a float 2*pi first divides by a constant that is
1.7e-07 out and drifts with the turns discarded - 2.0e-03 after an hour in a
level. A texture offset is the opposite case: its period is exactly
representable, so the reduction is exact, and the wrap is what the shader needs
rather than the CPU. Nine call sites use the three: the five weather and title
scrollers, the lava's scroll and its two wobbles, and the CRT filter's flicker
and crawl.

The last class was invisible to a search for the word `double`. An unqualified
`sin(x)` on a float is the **C** function: `<cmath>` puts the float overloads in
`std::` and `<math.h>` puts only the double ones in the global namespace, so the
call widened to double, went through the double routine and narrowed back. 164
call sites across 33 files now read `sinf`, `cosf`, `floorf` and their cousins,
`Vec::length` takes `sqrtf`, and no object in the game refers to a double libm
function any more. `Tools/syntax.sh` gained the matching gate: a double handed
to a float now fails the run exactly as an integer handed to one does.

`Mat4` is `float` throughout. It still keeps the order of operations of the GL
and GLU calls it stands for, which costs nothing and makes the two readable
against each other, but not their precision - the only entries that differ are
`gluPerspective`'s depth row, `m[10]` and `m[14]`, while `m[0]` and `m[5]`,
which put a corner on the screen, read neither near nor far and are identical.

`static_cast<float>` went the other way, 201 to 225, and that is the gate
working rather than the change failing: an integer widening to a `double` is
silent in C++, but to a `float` it is MSVC's C4244 and GCC's `-Wconversion`, so
every int-to-float site the change created had to be written out. This is
`Tools/syntax.sh`'s gate reaching further, as the plan expected. TinyXML's 21
`QueryDoubleAttribute` became `QueryFloatAttribute`, the one edge where the
conversion could invert a test rather than round a number: it returns a status
code where `Attribute()` returns a pointer, and a site converted without
noticing that silently stopped reading `sounds.xml`.

Nine of the oracle's nineteen scenes moved, none by more than 8 channel levels
of 255, all of it speckle dominated by single levels. Three causes, and each is
now a fact about the game rather than a defect. `pointJitter`, the
`fract(sin(x) * large)` hash the beam shines take their per-point size from,
resolves 1/1024 in float against the double's 1/2^36, so it draws different but
equally uniform values - measured over 200 points of each of 2001 seeds: rms
0.5772 against the ideal 0.5774, deciles flat within 3%, neighbours correlated
at -0.002. That is `night`, `select`, and the `cube` that captures them. The
credits' stars round to a different subpixel. And a literal reading `0.1f` where
it read `0.1` moves a phase by a part in 10^8, which is the lava, the star wipe,
the toxic grid, the CRT filter and the options dialog, 8 to 40 pixels each.

The renderer's own corner baking stayed `float` on the same standard, measured
rather than assumed: against a sum promoted to `double` and rounded once, the
two differ for 41% of corners but by at most 0.000488 px, so 0.89% survive the
1/256 subpixel grid the rasterizer snaps to and no oracle scene moves a pixel.
It is four calls a quad in the renderer's hottest arithmetic, so the exactness
is not worth buying (`rendering.md`).

**A few values went back to `double` later**: `Object::shownPosition` with its
`interpolation`, and `Cannon::shownDir`. Their last bit decides something in the
logic, and in `float` some levels ran a tick differently from 1.1.2
(`objects.md`).


58. A collected item should go to the character, not just fade - **DONE**
--------------------------------------------------------------------------
A diamond, a bomb, a syringe or a gas mask vanished on the spot: `onCollect`
calls `disappear(0.2f)` and `Object::render` multiplies the alpha by
`deathCountDown`, so ten ticks later it was gone from where it lay. Nothing
carried the eye from the item to the character who now had it, and the two
counters at the bottom left flashed for a pickup the player never saw move.

It flies now, over those same ten ticks, turning and shrinking on the way out.
`Object::render` has a `collectFlight` branch beside the `falling` and
`teleporting` ones, and it hangs off the fade that was already there:
`1 - deathCountDown` is how far along the flight is, so nothing new is counted
and the two halves cannot come apart. What moves is the **shown position
alone** - the item was taken the moment `onCollect` returned, the cell is free,
and the order `Level::update` sorts and paints in reads the logical position,
so none of it is visible to anything that decides anything.

**Three numbers, all of them taste**, at the top of `object.cpp` with which way
to turn each: `COLLECT_EASE` (2.0) is the power the flight is eased with, 1
being a straight line and higher hanging longer where the item lay before
arriving faster; `COLLECT_SHRINK` (0.4) is how much of its size it has left at
the end; `COLLECT_SPIN` (180) is the turn it makes, in degrees, and 0 is none.
The turn is about the middle of the cell and not the corner the matrix stands
on, or the item swings away from the player it is being drawn into.

**Two things it had to get right**, both named in this entry before it was
done. The target is read every tick rather than snapshotted, because the player
walks on during the flight and an item aimed at where they were drifts off
behind them - and it is read by **UID** (`Level::getObjectByUID`, new and used
by this alone) rather than held as a pointer, since ten ticks is long enough
for a player to be blown up inside them and `removeOldObjects()` to delete it.
A collector that goes simply stops moving the target, and the item finishes on
the last place it was seen. Nothing in the flight draws a random number.

**Where it starts is the one thing this entry had wrong.** Not `onCollect`:
three classes override it and `StdObject`'s turns a second gas mask down,
leaving it lying, so a flight begun there would send an item that was never
taken. It begins where the collect is *noticed*, in `Object::update`, under
`!isAlive()` - `disappear()` being the one thing every accepting path does, the
bomb's own `onCollect` included.

No oracle scene catches it, as this entry said: a collected item is as
transient as `Damage` and `Projectile`, which no palette level can place. All
twenty scenes are byte-identical, which is the whole of what a check can say
here; the look went to the author.

59. The help screen's text runs out of its box - **DONE**, by one line
-----------------------------------------------------------------------
Page 1 did not fit. The frame around the text is `help.xml`'s deactivated
`EditBox`, and at 580x355 it held **23 lines** of the GUI font's 15 px, with the
text set 5 px inside it at either end. The page draws **24** - 23 hard lines in
`languages.txt` plus the *Goal* paragraph wrapping to two - so the last row,
"Window/fullscreen", was sliced in half by the bottom edge and its `Alt`+`Enter`
keycaps stood in the strip the OK button sits in. Nothing clips, so the text
simply spilled. Measured the same in **both languages**: German is the longer
one everywhere else in this file, but that paragraph happens to wrap to two
lines in each, and the German page is cut at the identical row.

The fix is the window, grown by exactly one line and nothing else: the frame
355 -> 370, everything below it down 15, the window 440 -> 455. The text keeps
its 5 px above the first line box and gets 5 px below the last, which is what
it always had at the top and never had at the bottom.

**That was the last line the screen can absorb**, and the arithmetic says so:
455 of 480 leaves 12 px above the window and 13 below (`<Center />` truncates an
odd half). Another line would be 470 in 480. So the entry the next added row
makes is not this one again - it is one of the two structural answers, kept
here for then:

- **Break the pages at the box.** Lay the text out, measure, and start a new
  page where the next line would cross the frame. The page count then follows
  the text instead of `Help::handleClick`'s hardcoded `page < 6`, and a section
  that fits stays exactly one page, so five of the six would not move. Worth
  knowing before doing it: the document is lopsided - page 1 carries 23 hard
  lines where pages 2 to 6 carry 8, 9, 7, 14 and 5 - so re-flowing the lot
  would fit it in about half the pages, at the cost of the authored breaks.
- **Clip the page element and give it a scrollbar.** Listed here once as the
  safety net under the first, and it is not one: with pagination by line a page
  cannot overflow, since a single line is never taller than the box. Two
  navigation models on one screen for a case that cannot arise.

**What guards it now**, since a fixed box means the next row overflows as
quietly as this one did: `smoke.sh` walks all six pages in both languages and
asserts each fits, and it is the *game's* answer it reads rather than a second
implementation of the wrap - the dump reports every `GUI_StaticText`'s laid-out
size, measured through the element's own font (`GUI_StaticText::measureDrawnText`,
which `onRender` and `containsPoint` now share). That is what makes it follow a
language switch and a rebound key, which no static check over `languages.txt`
could. Proved by running it against the old geometry: "English help page 1 is
360px of text in 345px of box - 15px past the frame", and the same for German.

How these connect
-----------------
   19 (controls) <--> 22 (tap radius): the pad answers the keys, 22 the buttons

   22 (tap radius) <--> 40 (pad labels): a button a finger has to find, by size
                      and by what it says; 40's symbols wait on the bindings
                      being pushed to the page, which publishLanguage() started

   36 (shadow detail) <--> 41 (one-pass shadows): 36 makes the sample count a
                      setting, 41 removes the count altogether, so 36 is worth
                      doing only while 41 is out of reach

   41 (one-pass shadows) <--> 51 (atlas): both repack the small textures, and a
                      blur margin is a question to settle in the same breath

   30 (skin sounds) <--> 32 (hint sound, done): the paper sound belongs to the
                      skin that brings the paper, so 32 is 30's first caller

    8 (performance) --> 54 (the renderer, done) --> 51 (atlas): what is left
                      of a frame is the texture changes, which 51 removes

   38 (gestures) <--> 39 (editor strokes, done): both are code that was correct
                      only because a mouse never teleports

   38 (gestures) <--> 56 (mouse drag): one recogniser for a drag, whether it
                      scrolls a list or steers Bob

   54 (the renderer, done) <--> 57 (one float type): the renderer computes in
                      floats already; 57 brings the game up to meet it

What left the tree along the way: `sdl.dll`, `sdl_image.dll`, `libpng15-15.dll`,
`zlib1.dll`, the four ffmpeg DLLs, `oalinst.exe`, `vcredist_x86.exe`,
`hq2x32.obj`, ten import libraries and the `msinttypes` shim; and with item 54
`gl_immediate.cpp`, `gl_compat.cpp`, `glstate.*`, `quadarray.*` and GLU. What
ships now is three executables, **one** DLL that needs nothing but Windows, and
the data.

60. Crop the art to the rectangles that are actually drawn  - **DONE**
----------------------------------------------------------------------
Item 51's pages were 6.2 Mtexel of pictures of which a good half was never
sampled: the sheets are powers of two with the art in one corner, and the
backdrops were 1024x512 for a 640x480 picture. Cropping the sources to what the
code addresses took the packable set from **5.30 M to 2.88 Mtexel, 46% off**,
and with it a session now runs on **one 2048 page and no repack at all**, where
it took two pages and a repack before. Twenty-eight files, 1.91 MB of PNG to
1.73 MB on disk.

**All twenty oracle scenes are byte-identical across the crop**, which is the
whole proof: a cut that had taken a texel something draws would have moved a
pixel. That includes the hint note, the one picture sampled at other than 1:1 -
it rolls and scales, so its edge texels are weighted rather than hit dead on.

**What "used" means here is what the code can address, not where the picture is
opaque**, and those differ in both directions: some buttons carry a deliberate
transparent margin, and `E_HexDigit` samples two rows that no skin has art in
(below). The sizes below come from the declarations that own them -
`tileset.xml`, the four font XMLs, the `u`/`v` on every `<Image>` in the dialog
XMLs - and from the source rectangles in the code, measured against an
instrumented run of all twenty oracle scenes, `smoke.sh` and `drag.sh` as a
cross-check.

**Every crop keeps the origin at (0, 0) and trims right and bottom only.**
Moving an origin would shift every hardcoded source coordinate in the tree, and
nothing would say so: seven of these are sheets addressed by literal
coordinates.

| `data/` | stored | used | fixed by |
| --- | --- | --- | --- |
| `buttons.png` | 512x1024 | 260x640 | menu/game/leveleditor/selectlevel.xml |
| `campaigneditor.png` | 1024x512 | 640x480 | backdrop over the screen |
| `credits_font.png` | 512x512 | 503x392 | `credits_font.xml` |
| `donate_button_de/en.png` | 128x64 | 100x43 | `menu.xml` button w/h |
| `donate_de/en.png` | 512x512 | 398x270 | `menu.xml` StaticImage |
| `font.png` | 512x256 | 509x186 | `font.xml` |
| `gui.png` | 256x256 | 192x240 | nine-slice frames, widget glyphs |
| `icons.png` | 256x128 | 220x100 | `help.xml`, `leveleditor.xml` |
| `languages.png` | 256x64 | 144x48 | `options.xml` |
| `lava_edges.png` | 128x64 | 80x48 | `lava.cpp`, twelve pieces |
| `lightning.png` | 256x16 | 248x16 | `lightning.cpp` (measured) |
| `logo.png` | 512x512 | 512x286 | the splash, `LOGO_PARTS` in `gs_loading.cpp`, and `NEVER_PACK` |
| `menu.png`, `selectlevel.png` | 1024x512 | 640x480 | backdrops |
| `misc.png` | 256x256 | 218x176 | rewind OSD, 218x64 at (0,112) |
| `tooltip_font.png` | 512x128 | 507x105 | `tooltip_font.xml` |
| `window.png` | 32x32 | - | the window icon, not a texture |

| `levels/skins/*` | stored | used | fixed by |
| --- | --- | --- | --- |
| `background.png` | 1024x1024 | 640x**560** | 640x480 backdrop *plus* the 640x80 HUD strip at v 480..560 (`GS_Game::onRender`) |
| `hint.png` | 512x512 | 300x400 | `hint.cpp` NOTE_WIDTH/HEIGHT |
| `hintfont.png` | 512x256 | 508x247 | `hintfont.xml` |
| `particles.png` | 128x128 | 112x80 | nine 16x16 cells on a 32-pixel grid: every `positionOnTexture` in the tree |
| `shine.png` | 128x128 | whole | |
| `sprites.png` | 256x1024 | 256x**720** | the object sheet, and exactly where its art ends |
| `tileset.png` | 128x128 | whole | `tileset.xml`, all four skins |
| `rain`, `snow`, `clouds`, `noise` | | **do not crop** | the first three tile, so the period is the size; the noise is sampled whole |

**Two things found on the way, each its own small item.**

`E_HexDigit` read each of its four inputs as a *number* rather than as a logic
level, and an `E_Value` or an `E_PulseSwitch` carries 0 to 7 - so the four
summed could reach 105, and `32*(value%8), 640 + 32*(value/8)` is then four
hundred rows below the sheet. Measured before the fix, the palette alone drove
it to rows 704 and **736**, where no skin has art. Reading each input as a level,
the way the gates' `&&` and `||` already do, bounds the sum at 15 by
construction; the deepest row `E_HexDigit` now reaches is **720**, which is
exactly where the art ends.

That was said of every quad when it was written, and it was not true of one.
`Renderer::checkTiling` and the probe the crop was measured with both sat in
`Renderer::pushQuad`, and the credits' star field goes through
`Renderer::quads3D`, which neither covered: it picked its row with
`random(0, 23)`, and `random` is inclusive at both ends, so one star in
twenty-four asked for row 736 and drew nothing. A 22 there is what makes 720
true of every path rather than of the instrumented one - and checkTiling now
runs on the 3D path as well, against the picture's edge rather than the page's,
so the next one of these is a failed run and not a shipped frame.

`title.png` was requested in `GS_Loading::loadGraphics()` and drawn nowhere -
no code path, no `<Image>`, no localized filename - and never released either.
It is the artwork `background.png` was built from rather than anything the game
shows; the picture the loading screen draws is `logo.png`. Both the file and the
request are gone, and half a megatexel with them.

**`particles.png`, derived rather than probed.** The table above carried it as
"measured only", because a runtime probe reports a lower bound: it sees the
cells a run happened to draw. From the code the answer is the same and is an
upper bound. Every `ParticleSystem::Particle` in the tree - thirty-four
assignments over fifteen files - sets `positionOnTexture` to one of nine
constants with a `sizeOnTexture` of 16x16, and `ParticleSystem::render` writes
exactly that rectangle: `size` scales the quad's half-axes and `rotation` builds
its corners, so neither reaches the uv. All three systems take the same picture
(`level.cpp`), so there is no second sheet to account for. Nine cells on a
32-pixel grid, the furthest at (96, 64), is 112x80 - and an alpha map of the art
lights those nine and nothing else. `blocks_02`, `blocks_03` and `blocks_04`
carry an empty `default_particles.png`, the marker that means "the default
skin's", so `blocks_01` and `space` are the only two files there are to cut.

What had to be checked rather than argued is the gutter. The crop's right and
bottom edges are edges linear filtering reaches across, and after the cut the
atlas holds a clamp copy of the edge texel where the removed texel stood. They
are the same bytes, compared RGBA-exact in both skins. That is not the same as
"transparent either way": the fire system draws `BM_ADDITIVE`, where a texel at
alpha 0 still adds its colour. 7.4 ktexel off a loaded skin, which is nothing
beside item 60's 2.4 M - what the cut buys is the caveat, not the memory.


**The crop is also what fixed the gutter's wrap mode, and the answer is not the
one the history suggests.** This was tried, merged and reverted, so it is written
down rather than left as a closed pull request.

`GL_TEXTURE_WRAP_S` and `GL_TEXTURE_WRAP_T` are set nowhere in this game's
history. The 2014 import has eight `glTexParameteri` calls and all eight are the
min and mag filters; `95660bb`, the last commit before the renderer work, has
none either. Every texture ran at GL's default of `GL_REPEAT`, and the clamping
in `Texture::applyWrapMode` arrived only with `a37ff2e`, for WebGL 1's
non-power-of-two rule. So a gutter carrying the opposite edge reads as the
faithful one and a clamping gutter as the impostor.

It is the other way round, because of the crop above:

    sprites.png  pre-crop   256x1024   last row 1023: max alpha   0
    sprites.png  post-crop  256x 720   last row  719: max alpha 231

`GL_REPEAT` was harmless in 2015 because every sheet had a transparent margin to
wrap into. Cropping to what the code addresses removed exactly those margins, so
a wrapping gutter now pulls real art across an edge. At v = 0 of the credits star
sheet's first cell it blends `(0, 159, 0, 134)`, opaque green, where 2015 blended
`(255, 255, 255, 0)`, nothing at all. The oracle moves eight of the twenty scenes
on it - `credits.png` by 82 of 255 over 462 pixels, and `star`, `lava`, `toxic`,
`night`, `manager`, `select` and `cube` by two to nine. The gutter is not the
unvisited corner it sounds like either: rotated and scaled quads reach an outer
edge routinely, the credits stars through `quads3D`, the crossfades, and the
night vision's noise sampled whole.

So **the clamping gutter preserves the behaviour 2015 had, while wrapping would
restore the mode it ran in together with a bleed it never suffered**, and all
three wrap modes keep their place - `WM_WRAP` for pieces that genuinely tile,
whose opposite edge is their own art.

Padding the sheets back out by a texel is the obvious rescue and does not work.
The pad's colour matters as much as its alpha, because the sampler averages RGBA
before anything blends: 2015's margin was a uniform `(255, 255, 255, 0)`,
transparent *white*, against which row 0 filters to about `(179, 129, 129, 120)`
where a transparent-black pad gives `(52, 2, 2, 120)` - the same alpha over a
pink edge or a dark red one. It is not two files either, since 39 of the 62
pictures have a non-transparent last row or column. And it would not collapse the
modes: with a margin in place a clamping gutter still returns row 0 unchanged
while a wrapping one fades it.

What padding plus a wrapping gutter *would* restore is real, and it is a question
about how the game should look rather than about correctness: in 2015 the
outermost row and column of every sheet were faded, because they blended into the
empty margin. They have been crisp since `a37ff2e`, before the atlas existed.


61. Switch the update check in the options  - **DONE**, untried on Windows
--------------------------------------------------------------------------
The check is off unless switched on, and the switch is `<CheckForUpdates>` in
`config.xml`: a box in the options dialog, *Check for updates at every start*.
The check runs in the background - a thread under Windows, `curl` or `wget` as
a process of its own under Linux (`updatecheck.cpp`) - and the main menu gives
the answer: the version is a button tucked into the top left corner, *v1.2.0*
over *Check update*, *Checking ...*, *Up to date*, *ERROR!* or *UPDATE!*: two
lines in every state, the version over a status of one, so that nothing moves.
A click asks, ticked box or not; with a new version out the button flashes and
a click opens the download page instead. It is disabled while it asks. Under
*Check update* and *ERROR!* its tooltip says that a click asks the website, and
under *UPDATE!* it names the new version and the download page. Where
nothing can ask - in the browser, and under Linux with neither tool installed -
the plain label of before stands in its place, the version and nothing else:
`menu.xml` holds both and `GS_Menu::onEnter` hides one. The options' box is
hidden there too, and nothing names the missing tools.

Ticking the box is the player's consent, so its line ends in a button to the
privacy policy and its tooltip says what is sent (`legal-de.html` and
`legal-en.html`, shipped with the game, also a line in the main menu and a link
in the setup).

The setup does not ask, since one answer would hold for everybody on the
computer. The `.update_checker` files of the versions before 1.2.0 switch
nothing on: they said on unless the player had turned the check off, which is
no consent. They are deleted, and so are the two `.bat` files that wrote them - in an
installation by `[InstallDelete]`, in the user directory at the first start of
1.2.0. A player who had the check on reads once, in a toast over the main menu
after the CRT offer, that it is off and where to turn it on.
`LinuxBuild/test/update.sh` drives every state against a server of
its own.

**Still open: a try on Windows.** None of the Windows half has run: the
container it was written in has no Inno Setup, and `Tools/syntax.sh` only
compiles the game. One sitting covers it, best on a machine with 1.1.x
installed and played, so that the update in place is tried as well:

1. **The setup compiles**, asks nothing about updates, and shows *Legal notice
   and privacy policy* (*Impressum und Datenschutz*) at the bottom left of its
   pages, readable in the light and the dark look, which opens the page in that
   language.
2. **Installed over 1.1.x**: `update_checker_enable.bat`,
   `update_checker_disable.bat` and `.update_checker` are gone from the
   installation folder.
3. **A 1.1.x player** has a `.update_checker` of their own in
   `Documents\Blocks 5`. After the first start of 1.2.0 it and the two `.bat`
   copies beside it are gone, whatever it said, the version button says *Check
   update* and the options box is clear. Where it said `1`, a message at the top
   of the menu says once, after the CRT offer, that the check is off.
4. **The legal page** opens from the line at the bottom right of the main menu
   and from *Privacy* in the options, also out of the fullscreen.
5. **The check itself**, WinINet on a thread of its own: started in the
   installation folder as `blocks5.exe -updatecheckversion 1.0.0`, the game has
   the button flash *UPDATE!* with the website's version in its tooltip, and a
   click opens the download page through `Blocks 5 Website.url`. Where a check
   fails, `log.txt` says why: WinINet's error code, or the HTTP status the
   server answered with - anything but 200 is no answer.
6. **Uninstalling** takes `stdout.txt` and `stderr.txt` along
   (`[UninstallDelete]`), so the installation folder does not stay behind for
   them.


62. File names under Windows' UTF-8 code page  - **DONE**, untried on Windows
-----------------------------------------------------------------------------
Windows' region settings offer UTF-8 as the code page (*Beta: Use Unicode UTF-8
for worldwide language support*), and the ANSI calls this MultiByte build makes
then take every name as UTF-8, where the game's are Latin-1: a level saved as
*Bär* got a broken name, *Bär* and *Bör* could become one file, and a name with
an umlaut already on disk was listed as its UTF-8 bytes. Where `GetACP()` says
UTF-8, `FileSystem::platformName` and `gameName` now convert as they do in the
browser, the game folder and the user directory are left as Windows handed them
over, and the Manager's file dialogs convert what goes in and what comes out
(`filesystem.md`). `LinuxBuild/test/dialogs.sh` tries the conversion natively,
where `B5_UTF8_NAMES` switches it on in a hooks build.

**Still open: a try on Windows.** Under Windows it has only been compiled, with
mingw. One sitting covers it, with the box ticked under Region, Administrative,
*Change system locale ...*, Windows restarted, and best under a user name with
an umlaut, so that the Documents folder has one too:

1. **The game starts and keeps its settings**: `config.xml`, `log.txt` and the
   progress are where they were, in `Documents\Blocks 5`, and no second folder
   appears beside it under another spelling of the name.
2. **A level saved as *Bär*** in the level editor shows as `Bär.xml` in
   Explorer, is listed as *Bär* in the game and loads, and one saved as *Bör*
   is a file of its own. The same for a campaign.
3. **A level named by Explorer** - copied into `Documents\Blocks 5\levels` as
   `Grün.xml` - is listed as *Grün* and loads.
4. **The Manager's dialogs**: a level imported from a folder with an umlaut in
   its path comes in, as `Gr_n.xml`, its stem reduced as for every import; the
   export's dialog offers *Bär.xml* under that name, and the level arrives
   where it was saved, in a folder with an umlaut too.
5. **With the box cleared again**, after a restart, everything saved meanwhile
   is still listed and loads under its own name: Windows keeps names as UTF-16
   whatever the code page.


63. A sound for game over  - **DONE**
-------------------------------------
`gameover.ogg` plays once as the menu comes up after the last player has died:
in `GS_Game::onUpdate`'s `allDead` branch, in the tick `leaveCountDown` reaches
1, beside the click on `ShowMenu`. Both restarts set the count back to 50, so a
player who dies again hears it again. No pitch spread, as for `finished.ogg`,
its counterpart: a spread would draw from the level's generator. The recording
went through the stock's treatment (`audio-video.md`), which here was the 5 ms
fades and nothing else, and `sounds.xml` does not name it: the mix is the
author's to set.


64. Measure the mix headroom against its own ceiling  - **DONE**
----------------------------------------------------------------
`MASTER_HEADROOM` is 0.38, picked by a true peak no higher than -1 dBTP: at
0.45 seven of ten recordings of the menu demo went over it, the worst to
+0.05 dBTP where an explosion lands on the music. The demo's worst peak stands
16.5 dB above its loudness, so the -14 to -16 LUFS the comment also names
cannot be had together with the ceiling; 0.38 comes to -18.0 LUFS.

The method, for when a sound is added or the mix changes: the native build with
`B5_ALSOFT_DRIVERS=pulse`, playing into a PulseAudio null sink made with
`format=float32le`, recorded off its monitor with `parecord --format=float32le`
and read with `ffmpeg`'s `ebur128=peak=sample+true`. The float sink is the
point: OpenAL Soft hands its float output on unclamped, its limiter off, so a
sample beyond full scale arrives as one, where an integer sink would clip it
and hide how far over the mix goes. And the mix is linear, so one set of
recordings gives any headroom's figures by scaling.


65. Modal dialogs: a blurred background, and windows that pop up  - **NOT DONE**: it does not fit the game
----------------------------------------------------------------------------------------------------------
**Decided against by the author before anything was built**: like item 41, it
does not fit the game's look. What stood in the way is kept below, should it
come back. The round buttons' captions, which it would have calmed, got a soft
dark backdrop of their own instead.

The wish was: while a modal dialog is up - the game's menu and the
game-over menu, the level editor's menu and its settings, the options, the
help, a question - what lies behind it goes from sharp to blurred over a
fraction of a second, and the window itself pops up rather than appearing from
one frame to the next. It would also settle the round buttons' captions, which
do not read against a busy level: behind a blurred and slightly darkened level
they stand on a calm ground.

What is in the way:

- **Where to cut.** The GUI is one tree drawn in order after the game state
  (`Engine::render` calls `GUI::render`, then `GUI::display`, which at full
  opacity walks `p_root->render()`), and a pane in front is simply drawn later.
  There is no modal flag: a pane is a hidden 640x480 `Element` that, once shown
  in front, takes every press its children do not (`getElementAt`). The blur
  falls between everything behind the frontmost pane and the pane itself, so
  the walk needs a place to stop: draw up to the pane, take the frame, draw it
  back blurred, then the pane and what is above it. A `<Modal />` in the dialog
  XML, where the pane is declared, would say which panes blur.
- **Taking the frame** is there: `Engine::captureFrame` into a texture from
  `createFrameCopyTexture`, drawn back through `getFrameCopyRef` - what the
  crossfades and `GUI::render`'s own fade use (`rendering.md`).
- **The blur is not.** The renderer draws everything but the night vision with
  one program, `texture2D * colour`. A blur is a program of its own, two passes of a
  separable Gaussian at half or a quarter of 640x480, which a phone affords;
  raw GL lives only in the files that own it, so it goes into `renderer.cpp`
  or a file that `verify.py`'s `RAW_GL_FILES` names with its reason. Behind
  some dialogs nothing moves - the level stands still under the game's menu -
  but the title demo runs on behind the main menu's options and help
  (`p_titleLevel->update()` every tick), and the level under the game-over menu
  goes on updating while all are dead. So either the blur runs every frame
  there, or what is behind freezes as the dialog opens.
- **The transition.** Blurring once and fading from the sharp copy to the
  blurred one over 200 to 300 ms reads as the blur growing, and costs one blur
  rather than one a frame. Counted in ticks, not by the clock, or `frames.sh`
  gets a different picture on every run; its scenes that show a dialog then
  freeze at a tick past the fade.
- **The pop-up.** A window shown scales up from about 0.9 and fades in over
  about 150 ms, eased out, around its centre: a transform on the renderer's
  stack in `GUI_Window::render`, with the hit test left on the window's real
  rectangle, so that a click during the animation lands where the window
  will be.
- **The way out.** Closing is immediate today: `hide()` clears `visible` and
  the focus in one tick, and the tree calls it some sixty times, so the
  out-transition belongs inside `hide()` rather than at every caller. The
  blur running back to sharp and the window shrinking away need a third state
  between shown and hidden: closing, in which the pane and its window are still
  drawn for the length of the transition and hidden in every other respect -
  out of the hit test and of the touch picker's pane in front, without the
  focus, and not shown to the test hook, whose harnesses check that a dialog
  went the moment they close it. What lies behind takes presses at once, so no
  animation ever holds a player up. A pane opened again while it closes takes
  the transition up where it stands and runs it forward rather than starting
  over, as the hint note's roll reverses midway. A game-state change ends it on
  the spot, and so does a crossfade: Restart starts the rewind and hides the
  menu in one tick, and the crossfade's one capture of the old frame would
  hold a dialog half gone. A GUI tree deleted with its state takes its closing
  panes with it.


66. gui.psd: the captions' backdrop patch
-----------------------------------------
For the author. `gui.png` carries a cell that `gui.psd` does not: the soft
patch the round buttons' captions stand on over a level (`<TitleBackdrop />`,
`GUI::renderBackdrop`). It is the 48x48 cell at (144, 96), right of the
checkered one: white, 46 texels square at (145, 97) with a transparent texel
left all round, its alpha a smoothstep ramp across times one down, over 22
texels a side around a 2-texel core. Copying that cell out of `gui.png` into
`gui.psd` at the same place carries it over as it is.

Until then an export of `gui.png` from the PSD drops the patch, and the
captions lose their backdrop without a word: the patch draws nothing, and
nothing fails. The `editor-menu` scene of `frames.sh` is what would show it,
run against a build from before the export. Should the patch be repainted
rather than copied, `BACKDROP_RAMP` and `BACKDROP_CORE` in `gui.cpp` say where
its ramps end.


67. The tileset PSDs: the rock's inner corners, the recoloured tiles
--------------------------------------------------------------------
For the author. The `tileset.png` of `blocks_01`, `blocks_02` and `blocks_03`
carries four tiles that no `tileset*.psd` beside it has: the rock's inner
corners, `O` at (0, 96) with its notch bottom right, `T` at (80, 96) bottom
left, `Y` at (32, 112) top right and `o` at (112, 112) top left. Each is the
centre piece `V` with the edge bands of the two neighbours it joins wrapped
round the notch. Copying the four cells out of `tileset.png` into a PSD at the
same places carries them over as they are.

Until then an export of `tileset.png` from a PSD drops them, and every inner
corner in a level turns into a wall nobody can see, 246 of them in twelve levels
of the Blocks campaign: the cell is transparent and the tile is still solid
(type 1). `space` is left as it was. Its rock cells are placeholders, and its
`tileset.xml` has no `o`, so that palette cell stays blank there and cannot be
picked.

The same holds for the tiles the 20th anniversary edition recoloured in
`tileset.png` alone: `M` of `blocks_01`, `B`, `C`, `D`, `E` and the sixteen
rock pieces `O` to `Z`, `i`, `j`, `k` and `o` of `blocks_02`, and `B`, `C`, `M`,
`e`, `x` and the sixteen rock pieces of `blocks_03`. An export from a PSD puts
the old colours back, the olive shadow of `blocks_01`'s `M`, the moss, the brown
rock in the ice, the violet, the olive corner of `blocks_03`'s `M`, its flat
white ice and the salmon bricks with white mortar, so these cells go over the
same way.

So do the destroyable walls of all three, `n` at (48, 0), `C` at (16, 64), `G` at
(16, 80) and `k` at (96, 112). In `tileset.png` alone they are the solid `m`, `B`,
`F` and `V` with a crack in the middle. An export from a PSD brings the worn walls
back, of which `G` and `k` of `blocks_01` and `blocks_02` are hard to tell from the
solid ones.


68. Record each level's solve time and show it in the level selection
---------------------------------------------------------------------
The author's wish: the game remembers how long each level took to solve, and the
level selection shows it for the level on display. Nothing is built yet.

**The clock counts the level's ticks, never the wall clock.**
`GS_Game::onUpdate` steps the level only while nothing stops it
(`!paused && (!menuVisible || allDead)`), so a count kept beside
`p_level->update()` leaves out by itself the pause, the menu with the options
and the help under it, and a window in the background, which pauses through
`onAppLoseFocus`. The level runs on behind the game-over menu, but a run with
nobody left ends in a restart, which sets the count back, or in leaving, which
records nothing. A machine that falls behind drops game time rather than
catching it up (the main loop caps `timeToProcess` at 250 ms), so the clock
slows down with the game and never runs ahead of it. Stored as milliseconds of
game time, 20 to a tick as `Level::time` counts them, it stays true should the
logic rate ever change.

**`Level::counter` and `Level::time` cannot be that clock as they stand.**
`Level::clear()` zeroes both on every load, and a restart from the hotel is a
load (`game.p_level->load(game.p_saveGame)` in `GameGUI::handleClick`), so the
time would start over at the hotel. `GS_Game` needs a count of its own beside
`p_saveGame`: zeroed by `loadLevel` and by Restart, saved with the level under
`$A_SAVE_IN_HOTEL` and put back by Restart from hotel. A level finished after
going back to the hotel then shows the time of the path that reached the exit,
as if it had been played straight through.

The level runs and takes keys from the tick it loads, while the crossfade into
it is still on screen: 0.85 s of cube from the selection, 3 s of zoom from the
level before, the rewind or the slices after a restart. Starting the clock at
the load is therefore fair, since a move counts from that tick as well. A clock
that waited for the crossfade would hand out free moves.

**The record is one attribute in the progress database**,
`<LevelCompleted level="6" time="154320" />` in `progress.xml`. Every version's
parse asks for `level` alone, so a database with times still reads in all of
them, and one without times reads as solved with no time. That is also what the
unlock chord writes (Ctrl+Shift+F7, `GS_SelectLevel::onUpdate`) and what an old
file brings in. `ProgressDB::Progress` maps a campaign to a `std::set<uint>` of
solved levels and becomes a map from level to time, which keeps `size()` and
`find()` for the callers that only count or ask: `getNumLevelsCompleted`,
`wasLevelCompleted`, the bonus check in `GS_Game::loadLevel` and
`Campaign::isBuiltInCompleted`. `markSolved` takes a time with each level, and
two callers have one to give: the finish in `GS_Game::onUpdate`, and
`GS_Menu::mergeImport`, which marks another database's levels solved and so
carries its times over. Where both sides have a time the shorter wins, and any
time beats none, so `markSolved` writes when a level is new or got faster, where
today it writes only for a new one. `ProgressDB::read` trusts nothing, since the
Manager imports the file, and a time that is not a positive number reads as
none.

**Every build without this item drops the times.** Today's `ProgressDB::write`
writes `level` alone, from a parse that never read a time, and 1.1.x writes its
whole copy in memory back the same way at every level finished
(`ProgressDB::save` in the 2014 import). A player who goes back to an older
version loses them all the next time it writes the database. There is nothing to
do about that but know it.

The single levels and a trial run from the editor record nothing, as they record
no progress (`ownLevel` in `GS_Game::onUpdate`).

**Showing it.** `GS_SelectLevel` already holds the database in `progress`,
re-read in `onGetFocus`, where a played level returns, so the times come along
with no read of their own. `onRender` draws each level's stamp in the bottom
right corner of the preview, 39x39 and centred on (580, 240), and the time of a
solved one (`getLevelStatus` 2) belongs with it. Where exactly is for the author
to judge on the screen. The room is in two places. In the dark strip under the
preview the time shares the line with the caption, whose title `fitText` would
then cut shorter by the time's width. Beside the stamp it stands over the
level's picture, where `GUI::renderBackdrop`'s soft patch is what lets a caption
read over a busy level. A bare `2:34` needs no translating. A sentence around it
is a `$ID` in `languages.txt` with a placeholder for the number, as `%FILE%` is
for a file's name, so that each language puts it where its sentence wants it. A
level solved without a time shows the stamp alone, as now.

Two things to decide:

- **Which time.** The default above is the best run: Restart starts the clock
  over, and a replay that beats the record replaces it. Keeping the first solve
  for good instead is a line in `markSolved`. The other reading is the effort,
  everything spent on a level until it was first solved, restarts and earlier
  visits included. That one never changes afterwards, and it has to survive
  leaving the level and closing the game, so the database would have to hold
  levels not yet solved, which it never has.
- **Precision.** Whole seconds read as a puzzle's time and tenths as a race's.
  The milliseconds stored allow either.


69. Go on after the browser has dropped the graphics context
------------------------------------------------------------
For after the release of 1.2.0. A browser may take the WebGL context away,
mostly on a phone while the tab is in the background, and every texture, shader
and buffer goes with it. The page then says so and asks for a reload
(`webglcontextlost` in `WebBuild/shell.html`), which costs the running attempt
at a level. How often it really happens nobody has measured.

It can go on instead. The browser gives the context back, empty, if the handler
calls `preventDefault`, as ours does, and says so with `webglcontextrestored`.
Until then the main loop has to stand still, and after it everything has to be
made again. What is there for that already:

- the pictures: `Manager<Texture>::reload` reads them all again, as the level
  editor's Refresh does (`Level::loadSkin(true)`), but the atlas has to drop its
  pages first (`TextureAtlas::exit`), or they go back into dead ones
- the frame and the pool of textures to draw into: `Engine::destroyFrameBuffer`
  and `createFrameBuffer`
- the filters: `Engine::destroyUpscalerGL` and `createUpscalerGL`

What is missing:

- the renderer's shaders, its two buffers and its built-in picture, all made in
  `Renderer::init`, and its record of what GL holds
- what is drawn or worked out once and then kept: the lava (`Lava::bake`), an
  open hint note (`Hint`) and the GUI's picture (`GUI::render`)
- the copies of the frame: a running crossfade has lost its old picture and
  should end at once, and the credits have a copy of their own for the trails

Chromium's `WEBGL_lose_context` drops and restores a context on command, so a
script in `WebBuild/test` can compare a picture from before with one from after,
in the menu, in a level with lava and an open note, and with the CRT filter.

This is for the browser alone. On Windows the context lasts as long as the
window: SDL's flags never change, and Windows keeps the graphics memory through
a suspend. Only a driver that crashes or is updated takes it away, and OpenGL
reports that to nobody who has not asked for it with a newer extension
(`WGL_ARB_create_context_robustness`), which SDL 1.2 cannot do.
