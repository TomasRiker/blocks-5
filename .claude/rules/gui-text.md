---
paths:
  - "Blocks5/src/gui*.{cpp,h}"
  - "Blocks5/src/font.{cpp,h}"
  - "Blocks5/src/{help,whatsnew}.{cpp,h}"
  - "Blocks5/changelog-*.txt"
  - "Blocks5/data/*.xml"
  - "Blocks5/data/languages.txt"
---

# GUI, fonts, text and localization

**Text is cached as laid-out geometry, keyed on what it was laid out with.** `Font::renderText` looks a
string up in a cache — the glyph quads and, in a batch of their own, the keycap frames, which carry no
texture — and draws them three times: twice as a shadow, once as the text. The key is the string plus every
option the layout depends on (`tabSize`, `charSpacing`, `lineSpacing`, `charScaling`, `italic`), and
deliberately not `shadows`, which changes nothing built. **That key is what lets `setOptions` leave the
cache alone**: a caller may change those five every frame, as the credits animate `charScaling`, and a cache
emptied on every change throws away every cached string in the GUI each time. Measured on the help page: median frame's render half **3.1 →
2.5 ms**; menu 1.7 → 1.5, editor 0.9 → 0.8.

**The cache is budgeted in quads, and the budget is shared.** `QUAD_BUDGET` (8192, half a megabyte of glyph
geometry), not a count of entries per font, which is the wrong unit twice: an entry is a
`std::vector<QuadVertex>` at 64 bytes a character, so thirty-two keycaps and thirty-two wrapped help pages
are the same number and two orders of magnitude apart, and four fonts holding 32 each is not one budget
but four. Eviction takes the oldest entry of any live font, from a registry `Font` keeps of itself, so a
font barely used stops holding what a busy one needs. The stamp is a counter and not `SDL_GetTicks()`, which
wraps at 49.7 days and then makes every standing entry look newer than every fresh one — a cache that evicts
what it has just built, for ever.

**`renderText` takes a `cache` flag for a string whose layout will not be asked for again**, a parameter and
never part of the key (which would double every entry asked for both ways). One caller uses it: the credits' ending,
whose `charScaling` is `0.75 + 0.25 * alpha` and animated, so both draws build a key no frame will reuse.
The plain version of that screen holds the scaling at 1 and therefore caches like everything else, which
is the shape of the flag — it belongs to the call and not to the screen.
Measured over six seconds of credits, **212 evictions → 0**. Everywhere else the cache was already working:
across the five oracle scenes plus the help page every lookup hits, with zero evictions, and the most it
ever holds is 825 quads / 52 KB. The memory was never the problem; the unit and the missing ceiling were.

**Measuring is cached too, in two tiers, and the first costs nothing.** `measureText` is asked about twice
as often as anything is drawn — `fitText` runs a binary search with one per probe, `adjustText` one per
keycap. A laid-out string carries its own dimensions, so everything both measured and drawn is
measured free: every GUI widget, each asking its caption's size in the
`onRender` that draws it. The second tier is for strings nothing draws — the runs `adjustText` wraps, the
candidates `fitText` probes — and holds dimensions and no geometry, which for those would be 64 bytes a
character that never reaches the screen. Measured, every measure in the five oracle scenes was a walk and
none is; the help page goes from 2448 walks to **66 of 2376**, and those are the deactivated `GUI_EditBox`
behind the page asking for character positions every frame.

**That path is uncached on purpose.** The positions depend on the `offset` the caller passes, which is no
part of the key, and there is one per byte of the string; the four callers are the edit boxes, of which one
is on screen at a time.

**The dimensions cache is budgeted in bytes of key** — an entry is two numbers, so what one costs is how
long its key is — and nothing comes near it (the help page holds 22 entries and 1.1 KB). `DIM_BUDGET` is
64 KB, a ceiling for the one shape that could grow without one: stepping through a campaign, where every
level measures a fresh set of `fitText` candidates and a folder of single levels has no length anybody
promised.

**Two orderings inside it are load-bearing.** The dimensions are measured *before* the geometry entry is
inserted, because `measureText` reads that same cache and an entry standing in it but not yet measured would
answer with whatever was in the field. And `lookUpText` holds a *copy* of its key across the build, because
`cacheKey` returns a reference into one buffer per font and the measure builds a key of its own into it.

**GUI** (`gui.cpp`, `gui_*.cpp`) is a retained-mode tree loaded from XML dialogs in `data/`
(`menu.xml`, `leveleditor.xml`, `options.xml`, …). Elements are addressed by dotted path —
`gui["Menu.CrtPane.Crt.TryIt"]` — and wired with `sigslot` (`connectClicked(this,
&GS_Menu::handleClick)`); a game state that connects signals must derive from `sigslot::has_slots<>`,
which `GameState` already does.

**A click goes to the element under the cursor *now*.** `GUI::update()` recomputes `p_elementAtCursor`
at the **top** of the function, before the enter/leave dispatch and before the button handling — not at
the bottom, which would dispatch every click to whatever had been under the cursor at the end of the
*previous* logic tick. With a mouse that is invisible: you cannot click where the pointer is not, and
between arriving over a button and pressing it there is always at least one 20 ms tick. A finger has no
such gap. The other half is in `Engine`: a finger lands with no `SDL_MOUSEMOTION` before it, so both
button events take the position from the event too, not only the motion event. Either half alone
changes nothing; the pair is what makes a tap land.

**A mouse-move event has to mean the mouse moved**, which is not the same question as whether
`cursorPos` changed. That position comes from `Engine::getCursorPosition()` and therefore through the
CRT filter's barrel distortion, so anything that changes the warp moves the cursor in game space with
the hand perfectly still — and the one control that changes the warp is the curvature slider, dragged
with the mouse. The synthetic `onMouseMove` set a new slider value, the value set a new curvature, and
the loop closed: measured with the hand held on the handle, the slider took 249 values in six seconds,
flipping between 0 and 1 at the logic rate. The step is what makes it reach that far — `getOverscan()`
is deliberately zero at curvature 0 and its full 1.3% the moment the slider leaves the stop, which a
third of the way out is a pixel and a half, and the bar turns 1.7 pixels into one unit. So
`GUI::update()` asks for both: the window's own cursor position (`Engine::getRawCursorPosition()`) must
have changed **and** the game-space one must have landed on another pixel. `noMoveCounter`, which times
the tooltips, reads the same answer.

**A finger is not a point.** Its press goes through `GUI::pickTouchTarget` before any element gets it.
Where the element under the finger takes a press - enabled or not - the press stays there, so a tap that
hit is never reinterpreted and one on a greyed-out button does not slide onto its neighbour. Otherwise the
search walks out pixel by pixel to the finger's reach, nearest first, and asks `getElementAt` at every
one, so z-order, a pane in front, a modal one over everything and every overridden hit shape come out
exactly as for a mouse, with no second copy of any of them. The nearest element that takes a press wins -
by distance, not by how much of the disc it covers, which a list would win against the button beside it
every time - and where a second is about as near (within the margin) nobody wins: a guess between two is
worse than the dead tap a mouse makes there. A label and the control it labels count as one
(`getPressReceiver`), so a finger between the two is not torn between them.

**Nearest first is what makes it exact.** The first pixel of a target the walk meets is that target's
nearest, so every distance, every tie and the point a press lands on are exact. A sampled search - rings
of points a couple of pixels apart - knows each distance only to within its spacing, and on a large screen
that is more than the margin itself: 4 reference pixels are under two game pixels in a 1080p fullscreen at
100%, so the sampling would decide the ties. Measured against an exact reference over every pixel of four
screens, rings two pixels apart decided 0.15 to 2.2% of the points otherwise; in the editor 1501 presses
that the rule gives to the level or the palette became dead taps, 1247 of them a single pixel off the
level.

**A greyed-out target counts as near as it is.** It cannot win, so a finger nearest to it gets the dead
tap a press on it would get; and it is a rival within the margin like any other. Left out of the search, it
let a near miss of itself slide onto its neighbour - 1 pixel off the options' greyed-out *Reset
selected*, the press went to *Reset all*, which resets every key.

The element the press went to keeps it while the finger stays within reach - a button fires on release
only while it believes the cursor is on it, and a finger that wobbles, or one that only came near, would
otherwise cancel its own press - and lets go once the finger slides out of reach or the element is
hidden or covered, as a mouse dragged off a button does. That is asked every tick, not only when the
finger moves: a pane opening over a button that a still finger rests on would otherwise leave the button
pressed under it, to fire when the finger lifts. The engine's cursor is never moved: only the element,
and the points it is told. The press lands on the element's nearest pixel, and **the rest of the gesture
is moved by as much**, for that element until the finger lifts (`GUI::pointFor`): the element sees a
mouse that pressed where the press landed and moved as the finger moves. That is what keeps a stroke the
editor took from its toolbar onto the level's bottom row going along that row as the finger slides on,
where the finger's own points leave the level after the first cell. What reads the engine's cursor
instead sees the finger where it is: the cell the game's drag walks to, the cell the editor highlights.

**A finger beside the picture is on nothing.** A window can be wider or taller than the picture, and in
the browser the canvas goes on into the black bars, where the pad's buttons stand. `Engine::windowToGame`
puts a point there on the picture's edge, which is right for a mouse - the edge is as near as it gets -
but a finger's reach searched from there finds whatever stands near the edge however far off the finger
is: at 740x360 the reach is 21 game pixels, and a tap in the right bar that missed the pad would press
Quit, whose square ends 21 pixels from the edge. So a finger's press outside the picture
(`Engine::isOnPicture`) goes to nothing until it lifts, a finger that slides off the picture is out of
reach of what it pressed, and the browser opens no sheet for either.

**A press's own tick moves nothing.** `GUI::update` hands the elements no movement in the tick a press
arrives. A finger lands with no move before it, so its press comes together with the jump from wherever
the last one lifted, and a window pressed on its title bar took that jump for a drag: a finger landing
under the options' title bar threw the window from y 7 to -120, its title bar off the top of the screen.
For a mouse that tick holds only the motion that came before the press, since a motion after a button's
edge waits for the next tick (`input.md`), so a window dragged by its title bar loses none of the drag.

**A dragged window keeps 20x20 pixels of its title bar on the screen** (`GUI_Window::onMouseMove`), so it
can always be taken hold of again. `LinuxBuild/test/smoke.sh` drags the options into every corner.

The reach (16) and the margin (4) are in reference pixels - the CSS pixel, and the 96-DPI pixel Windows
hands a program that declares no DPI awareness, the window's DPI asked rather than assumed - converted by
`Engine::getReferencePixelScale`, so they are about one physical length on a phone and on a tablet. Both
are feel, for the author to tune on a device. Which press is a finger's, `Engine::wasFingerPress` says
(`input.md`). A mouse's press is never moved, nor a pen's under Windows; in the browser a stylus the
page is handed as touches is a finger to Emscripten's SDL and gets the reach, which a precise tap never
notices, since a hit stays a hit.

**A finger drags a list or a text; a mouse does not.** A finger has no wheel and a scroll bar is 16 pixels
wide, so a list scrolls under a finger dragged on its items and a multi-line edit box under one dragged on
its text, as on a phone. An element that does that says where: `GUI_Element::pansAt`, as `isClickTarget`
says where it takes a press - a list on its items, an edit box on its text, their scroll bars being
children that take their own presses. **A finger's press there is held back from the element**
(`GUI::update`), because whether it is a tap or the start of a drag only its moves can tell, and a list
that selected on the press would select an item with every scroll and set off whatever its selection does -
a campaign's preview loaded in the select screen, the Manager's buttons changed. A finger that lifts within
the slop (8 reference pixels, Android's) tapped: the element gets the press, where it landed, and the
release together in that tick, so a list selects on release, and a double tap is two of those within the
double-click time, counted from release to release. Further, the finger pans: from then on the element
hears `onPan` for every move and never the press. It follows from the edge of the slop and not from the
press, or a list would jump by the slop the moment it started to follow; it moves by as much as the finger
and its scroll bar clamps it, so a finger that went past an end and turns back moves it back at once. The
gesture stays with the element wherever the finger goes, as a mouse's press stays with its element.

**Let go of while it moves, the element glides on**, at the speed the finger lifted at - measured over the
last 100 ms of its way, or its last step where that took longer, and none if it held still for the last
60 - and slows down until it stops or reaches an end, where `onPan` says it did not move by a step the
glide's main way. Only that way: each axis is rounded on its own, so a slanted glide has steps that are
sideways only, which a list does not follow and which are no end. `GUI` runs the glide. Any press stops
it, and a finger's on the gliding element only catches it: lifted, it taps nothing. A key or the wheel
stops it too, since what they do to a list would be fought by a glide. The slop and the glide's three
constants are at the top of `gui.cpp` and are feel, for the author to tune on a device. **Both are
measured by the clock the ticks stand for, not in ticks** (`Engine::getInputTime`):
Windows and the browser read the finger once a frame, so in a frame that runs three ticks or more - under
twenty frames a second - one tick sees the finger move and the others do not, and counted in ticks every
flick would read as a finger that had stopped. And where the finger is read once a frame, a frame that
took long - a hitch - hands the end of a slow drag to one tick, and its step would read as a flick. The
speed counts only the ticks the finger moved in: the ticks of such a frame before the one that sees the
move read the finger where it was, and would put the whole step inside the last 100 ms.

**A tap still pending lets go once the finger no longer holds the element** - covered by a pane, or out of
reach - as a held button does: a list would otherwise select behind the pane, and a second tap click its
submit button there. **And a new press ends the old gesture first.** A release and the next press of one
button arrive in one tick only where the input went in at once rather than tick by tick (`input.md`),
while the window was inactive or the test hooks held the clock, and the button having been down before
them says the release came first - SDL posts every edge - so the old gesture ends before the new press is
decided: a pan as a tap, or a glide the new press may catch, at the point it was last followed to, since
the position that tick reports is the new press's; a press handed over with the release it would have had
a tick earlier. What held it is asked first, as every tick asks it, so that what a key covered since lets
go without its click or its tap. Down again at the end of the tick, the release is spent there; up, the
new press was let go of in the same tick, and the release is its tap's as well. Handled the other way
round, two taps in one such stretch would be one. Handed on where the button is down, the release would
end the new gesture in the tick it began, tapping a list that was to be dragged, letting go of a glide
just caught, and clicking a button on its press while the one before stayed pushed. A press, its release
and a press again with nothing down before are one press, the last: a tick hands over one.

**A release that never comes fires nothing.** The button found up with no release, or pressed again with
none between, means the release went by unseen - the window lost the focus, after which SDL 1.2 under
Windows posts none for a button let go of in another window, or the browser cancelled the touch - and the
GUI lets go of what the press held as if the pointer had left it first (`GUI::dropGesture`): a button
does not click, a list does not select, a pan neither taps nor glides, a slider stops following the
mouse, and the element under the pointer is entered afresh at the next tick. Held on to, a slider pressed
before the focus went would follow every move of the mouse with no button down. A cancelled touch
reaches the game as the lift SDL needs, marked as none (`web.md`).

What an element does with a step is its own and takes one line: it moves its scroll bar by it,
`GUI_ScrollBar::scrollBy`, which clamps, says whether anything moved and so stops a glide at an end - the
list by the finger's vertical step, the edit box by the same. **The edit box pans up and down only**: no
drag is quite straight, and where a line is wider than the box its text would wobble sideways under every
one; the horizontal bar and the caret reach the end of a long line. A tap there puts the caret where it
landed, so a finger no longer selects text by dragging - Shift with the arrows does, on a keyboard.

A mouse keeps what it had: its press on a list selects at once, and dragging it over a list scrolls
nothing, as a desktop list never did; dragged over a text it selects.

**A field a finger types into says so: `takesText`**, yes for an active `GUI_EditBox` or
`GUI_MultiLineEditBox` and no for everything else. A finger's tap on such a field is where a touchscreen
has to bring up a keyboard, which the game cannot draw: under Windows the GUI asks for the system's touch
keyboard when a finger's press goes to a one-line field or its tap to a multi-line one, or a pen's press
to either - a pen pans nothing, so its press is handed over at once - and sends it away once the focus has
left the text fields - a field's own scroll bars, which hand its keys on
to it, count as inside it (`GUI::fingerFocused`, `input.md`); in the browser the page asks
`GUI::textFieldTapped` at the finger's lift and opens its text sheet for a tap (`web.md`). A tap on a
label (`for=`) counts as one on its field, since that is where the press ends up. **What the press went
to decides, on both, and not where the focus ends up**: a finger on a note in the level editor opens the
note's editor with the focus in its text, and asks for no keyboard - the browser could open no sheet for
it, the press having gone to the level - until the text itself is tapped. A finger's drag on a multi-line
box asks for neither - it pans the box, and the finger was not reaching for a keyboard - and nor does a press
that only stops its glide, which taps nothing; a one-line field asks Windows at the press, since nothing
there pans. A mouse's click asks for neither, a mouse having a keyboard beside it. A new element that
takes typed text and does not say so is one a phone and a Windows tablet cannot type into.

Things about the widgets worth knowing, because getting any of them wrong is quiet:

- **`check()` is the user's click and fires `changed`; `setChecked()` is the display catching up and
  does not** — and `setChecked` must touch only `checked`, never the in-flight `newChecked`.
  `gui_checkbox.h` says why both halves matter and what each one broke.
- **Escape and Return belong to the dialog.** `GUI_EditBox` and `GUI_ListBox` forward both to the parent
  when they have nothing of their own to do, which lets a dialog implement Escape = Cancel and Return =
  OK while focus sits in a text field or a list. `GUI_EditBox` forwards every other key that types
  nothing as well, a function key or a Ctrl chord other than its own four, so a dialog's shortcuts work
  while a name is being typed: the level editor's menu takes F5, F10, Ctrl+S and Ctrl+O from its name
  box. The multi-line box keeps them, since no dialog around one has a shortcut to give.
- **A click lands before a character within its first three pixels and after it from the fourth**, in
  both edit boxes: each measures its characters where they are drawn and adds the same two, so a click
  means the same in either.
- **A Ctrl combination is handled and done.** Both edit boxes take Ctrl+A, C, X and V ahead of the key
  switch, by the letter `keyLetter()` reads off the key's label (`input.md`), and return rather than run
  on into the character insert: what unicode such an event carries is the platform's choice, and under
  X11 it is the letter itself — measured, Ctrl+A selected everything and typed an "a" over it. Without
  Ctrl the letter is text like any other and goes to the insert.
- **An element that does something with a press says where: `isClickTarget`.** It is what a finger that
  missed may be moved onto. The controls say yes, a label (`for=`) too, a window only on its title bar,
  where a press starts a move, and an element that only carries a tooltip says what its parent says there.
  The two surfaces that take presses themselves say where they do - the game on its level, the level
  editor on its level and its palette - which is also what keeps a finger on a level from being moved onto
  the button beside it; and both act on the `position` they are handed, not on the engine's cursor, which
  is where the finger is rather than where its press landed. A new element that takes presses and forgets
  to say so is a surface a finger slides off onto the nearest button; one that says yes where it does
  nothing turns near misses of its neighbours into dead taps.
- **A checkbox or radio button is hit on its caption too.** The caption is drawn by the toggle itself,
  where `GUI_Element::getCaptionPosition` puts it, and `containsPoint` — a virtual on `GUI_Element`,
  which `getElementAt` calls instead of testing `size` inline — counts that strip as part of the
  control. The width is *measured*, not assumed: a fixed strip would steal clicks from whatever sits to
  the right, and options.xml sets radios side by side with little room between them. An empty `<Title>`
  measures zero, so a toggle that delegates its caption to a `<For>` label is unaffected.
- **A caption stands 6 empty columns after its box, centred on it**, in every font and every dialog
  (`CAPTION_GAP` in `gui_element.cpp`). What is centred is the line box, half a row up where it cannot be
  exact, since the shadow adds a row under the letters. That half is rounded down, not towards zero, which
  would put a caption taller than its box half a row down instead. The one label a toggle cannot draw
  itself is the update check's, which wraps: a `for=` text that `options.xml` places by the same two
  rules, its two lines centred on the box together, and that moves by hand when they change.
- **A text beside a control is centred on it as the control's own text is**: its line box centred and
  rounded down, `(h - lineHeight) / 2` below the control's top, which is where an edit box and a button put
  their text, so a label stands on the line of the text in its box. Beside a 20-pixel edit box or button
  that is 2 in the normal font, beside a 16-pixel slider 0 in the normal font and 3 in the tooltip font.
  Nothing places a `<StaticText>` by its neighbour, so the dialog files hold it, and a label moves by hand
  with its control.
- **A box is 16 pixels square**, checkbox and radio button alike, since the skin's check mark and dot are
  drawn for 16. The code takes whatever size a dialog gives and stretches the skin's frame to it, so the
  dialogs alone hold the 16.
- **Any element can carry `for="Name"`**, as `<label for>` does in a browser — it lives on `GUI_Element`,
  not on the text class, because a label is not always text: the two language flags in `options.xml` are
  `<StaticImage>` and belong to their radio button exactly as the word beside it does. A checkbox or
  radio target gets the whole set of mouse events forwarded (enter/leave included, since a toggle only
  fires on mouse-up if it believes the cursor is over it); anything else — an edit box, a list — just
  gets the focus, because forwarding a position measured against the *label* would drop an edit box's
  caret in an arbitrary place. The attribute is read in `GUI_Element::load`, which is not virtual:
  `readAttributes` is, and no subclass chains up to the base version, so a `for=` parsed there would
  work on some element types and silently vanish on others. It acts through `GUI_Element`'s own mouse
  handlers, which a button, a box, a list or a window overrides — on those it is carried and ignored.
- **A `<StaticText>` label can size its own hit area.** Give it `w="-1" h="-1"` and it matches the text
  it actually draws, re-measured per frame so it follows a language switch; a hand-written width would
  be a guess that is wrong in the other language. `w`/`h` of 0 — the default — is still never hit. An
  image needs none of this: it already has the size of the sprite it shows. What "the text it actually
  draws" is — localized, bindings expanded, wrapped to the element's width — is `getDrawnText()`, and
  `measureDrawnText()` is how big that is. Three callers need the same answer and a second copy of the
  rule would be a second answer: the render, the hit test, and the test hook, which reports the size so
  that a page grown out of its box fails an assertion instead of being noticed in a screenshot
  (`testing.md`).

**Three functions compute where a tab lands, and they have to agree.** `buildText` draws, `measureText`
sizes and `adjustText` wraps, and a tab advances to the next multiple of `options.tabSize` in all three —
which is only obvious in the first, whose cursor is a `Vec2i`, so `x += t; x /= t; x *= t` snaps by
integer division. Written the same way over a float cursor the three steps **cancel**: `(x + t) / t * t`
is `x + t`, and a tab merely adds its own width. `adjustText` had a third answer again, counting a tab as
an ordinary character — `charInfo['\t']` is 66 wide in this font, neither the stop nor nothing.

What a disagreement costs is a wrap in the wrong place, and nothing else: the line is *drawn* at the real
stop, so the page looks as though it broke early for no reason. A help row of a label, two tabs and a
value was measured 42 px wider than it is drawn, which was the whole margin one word needed. The `help`
oracle scene is what catches it, since it is the tree's only tabbed text that gets rendered.

**A break that moves a tab down measures what moved where it lands.** Everything else moves down by
exactly where the space it follows stood, so `adjustText` carries the rest of the line by that much; a tab
runs to a stop of its own line instead, and a tail holding one is measured anew. `smoke.sh` wraps a row of
the help table at every width from 160 to 600, and carried by its glyph's width, as the backward search
did, the tab ran the row over in 110 of the 882 upright answers. Below 160 the row's own stops lie past the
width, and a tab is no place to break, so a line there still runs over; the help page's columns stand well
inside its box.

**Text written to a fixed place has to be measured first.** `Font::renderText` neither wraps nor clips,
so a level whose title is longer than the space kept for it draws over whatever is beside it — in the
select screen across the description column and off the right edge, in the status bar across the Menu
button. `Font::fitText(text, maxWidth)` cuts it down and ends it in three dots; `Font::adjustText` wraps
instead, which is what the multi-line help pages want. Both skip over `<h>…</h>`: it draws nothing, so
it must not count toward a line's width, and a hard break landing inside it turned the markup into
visible text. The two callers keep the level *number* and the *filename* whole and shorten only the
title, since those are what tells two levels called *Unnamed Level* apart: the caption is measured once
with an empty title to learn what the frame costs, and the title gets the rest. A second pass over the
finished caption is the backstop for a filename so long that even the frame does not fit.

The cut may not land inside `<h>…</h>`, so `fitText` drops a half-cut tag entirely and closes whatever it
left open. **`<h>` ends with the string it began in**, and both `measureText` and `buildText` enforce
that with a counter: the option stack they push on belongs to the `Font` and not to the text, so markup
could never have carried across a call anyway. Without the counter an unclosed `<h>` leaves its options set
for the rest of the run and an extra `</h>` pops the *caller's* entry or `top()`s an empty stack — a level
titled `</h>Hello` crashed the game, and a level title is a file from a stranger.

**`measureText`'s position array is indexed by byte**, one entry per byte of the string and one behind it
— `text.length() + 1`, always. The bytes of `<h>` and `</h>` get an entry each even though they draw
nothing, all carrying the cursor the tag stands at. That is what the three callers need and already
assumed: the edit boxes look a position up under the same byte index their caret uses, and
`GUI_MultiLineEditBox` reads `[i + 1]` to size a selection. One entry per loop pass instead left the
array short — two per `<h>`, three per `</h>` — so a caret at the end of such a text read past the
vector.

**`<k>…</k>` is the keycap**, and the font draws the frame. It cannot go in the glyph batch — it carries
no texture — so the rectangles are collected while the text is laid out and put up as a batch of their
own, **before** the glyphs (`Font::drawText`, ROADMAP 33). A keycap's box is only as tall as the line it
stands in, and a font whose capitals reach the top of their box — which a small one cannot always avoid,
see the two paragraphs below — leaves the frame's top edge running across them; drawn first, the same
overlap passes behind the letters and stops being visible. Both batches go through the two shadow passes
with the glyphs; a keycap without the same shadow would look pasted on.

**The frame is drawn on exactly rows `capTop`..`capBottom` of a glyph cell**, two optional `<Font>`
attributes, and nothing about it is derived from the line. `lineHeight` and `offset` describe the line a
font is *set* at, and the ink is free to sit elsewhere in either direction: the note's font ends its
letters five rows above the foot of its line box, so a frame drawn on the line box sits under the word
instead of around it — while the tooltip font's letters are *taller* than its line, since `Backspace`
reaches a row above the capitals and a row below the baseline and a ten-row line has room for neither.

**That second case is why the frame carries its own height rather than the line's.** A frame fixed at the
line height and merely centred cannot be placed in a font whose ink does not fit inside the line: only
the sum of the two attributes is read, so every pair with the same sum gives the same frame and the next
sum moves it a whole row — always one row too high or one too low, with no third option. Saying the frame
outright is also what makes `verify.py`'s `font_metrics` check a straight comparison against the measured
ink. They default to the line box, which is what `font.xml` and `credits_font.xml` measure out to anyway.
Three files carry them: `tooltip_font.xml`, at rows 1..12, and the two skins that bring a `hintfont.xml`.

**Data, and not the image measured at every start.** Where a font's letters sit is a constant of the art,
and a statistic recomputed at load would move every keycap in the game by a pixel because somebody redrew
one glyph — silently, with nothing in any diff to point at. `verify.py`'s `font_metrics` check is the
other half of writing it down: it reads the first and last inked row of every printable character out of
the font's PNG, takes the **mode** of each — the top of a capital and the line the writing sits on, where
a brace reaches higher and a comma lower than anything a key is ever called — and reports a font whose
frame would cut into its letters or sit off to one side, naming the two numbers to write. Same arrangement
as the committed `.ico`. (`read_png` in `WebBuild/make_icon.py` learned the narrow bit depths for it —
`credits_font.png` is a two-colour palette at one bit.)

**A keycap is an atom to `adjustText`.** A box cannot be broken across two lines, so the whole `<k>…</k>`
run moves down together, the way any typesetter treats an inline box — and the renderer is then never
asked to draw half a frame. That is why the run is measured rather than walked character by character:
the padding either side belongs to its width. A key name can hold a space - *Num Enter*, *Page Up* - that is
no place to break, and none is taken: the walk remembers the last space of the line as it passes it and
passes a keycap whole, where a search backwards from the end would have to tell a key name's spaces from
the line's. `smoke.sh` wraps three texts at every width from 1 to 600 to hold that (ROADMAP 48).

**The right side of the frame carries the slant.** An italic glyph leans right — its top is drawn its
lean further along than its foot, while the cursor advances by the upright width — so a frame that ends
where the cursor does cuts the last letter of the key name. The advance after `</k>` grows by the same
amount, or the following word would move into the frame instead; the left side needs nothing, since the
first letter's foot still stands on the cursor.

**The slant is an angle, not a number of pixels.** `Options::italic` is the lean of a glyph cell 25 rows
tall, `font.xml`'s, and `Font::leanFor` gives every font the same angle on its own cell, rounded to whole
pixels: 4 in `font.xml` and in the notes' 22-row fonts, 2 in the tooltip font's 15 rows, 5 in the credits'
32. Four pixels in every font would lean the tooltip font's letters twice as steeply as the credits'.
Rounded once, and not drawn as a fraction, because the measure and the keycap's frame are whole pixels,
and a fraction drawn but not measured would stick out past the end of its line. Nothing sets it but a
heading in ink, which asks for 4: letters this small lose their shape in a slant.

**A heading, `<h>`, is upright and yellow** (`Font::HEADING_COLOR`, which `GUI_ScrollText` takes for its own
too), multiplied by the colour its text is drawn in, so that it fades with it: its letters are a batch of their
own beside the others (`Font::StringCacheEntry`), and the keycaps in it stay in the text's colour. A font in
ink has the one colour, so there `<h>` slants by 4 instead.

**`adjustText` counts the slant as `measureText` does.** A slanted letter reaches its lean past its upright
width, so a letter fits where cursor, width and lean do, and a keycap is measured in the slant it stands
in - inside `<h>` the heading's (`Font::getHeadingItalic`), which the walk knows by counting the
`<h>` and `</h>` it passes. Without that, a slanted text was wrapped up to its lean wider than the width it
was given: 624 of the 7200 answers of `smoke.sh`'s sweep held such a line. The sweep holds the
other half of the rule too: where what follows the last space, moved down, still leaves the next letter or
keycap no room - a word wider than the line - the break comes right in front of it, as for a word with no
space before it, rather than letting the line run over.

**Between keycaps that belong together stands a half space** — `HALF_SPACE` in `font.h`, half of that
font's own space and a space in every other respect: measured like one, and a line breaks at one and
replaces it exactly as a break replaces a space. Each keycap already stands off its own frame, so a full
space either side of the slash leaves it adrift between the two keys instead of the pair reading as one
binding, and the same holds for the plus of a chord: `<k>Alt</k>·+·<k>Enter</k>`. It is a byte rather than
an element like `<k>` because breaking is a matter of characters: `adjustText` remembers the last one it may
cut at as it passes it, and an element would have to be taught to be a break as well as to be skipped over.

The byte is the **middle dot**, `\xB7` — the character an editor shows a space as, and the third of this
file's meaningful bytes beside `§` and `¶`. It has to be printable because the chords are written out by
hand in `languages.txt` (a `%BINDING{…}` cannot say *Alt*), and a control character there would be
invisible to whoever edits the line. `Engine::getBindingMarkup` writes the same byte around its slash. The
plus that joins a key to a *word* keeps its full space — `%BINDING{$A_PLANT_BOMB} + direction` — so the
help table shows the hierarchy: tight where keys bind to each other, loose where prose follows.

**A keyboard has two Enter keys and the game tells them apart nowhere.** Everything reading the SDL key
itself takes both: `isReturnKey` (`util.h`) for confirming the options dialog, the level editor's settings
and Alt+Enter for the fullscreen; both keys by name where playing the selected level, leaving the credits
and putting the note away ask `wasKeyPressed` or the event, and in the widgets' own `switch`. The named
actions never needed it — a binding has a primary and a secondary, and
`$A_SAVE_IN_HOTEL` has used both since it was written. Both are called `Enter` in both languages — `Enter`
and `Num Enter` — which is the prefix the other seventeen keypad keys already carry. It is what a PC keycap
prints (a German board prints the hooked arrow and no word at all) and the word every neighbouring language
borrowed. `Return` was SDL's own name for the key, and since the fallback capitalises SDL's name, the
English entry for it was replacing nothing.

**Short messages are the Engine's, not a game state's.** `Engine::showToast(type, text, duration,
suppressSound)` slides a bar in at the top edge, holds it, and slides it out again — green for `TOAST_OK`,
red for `TOAST_ERROR`, 2 s and 4 s by default, with `teleport_failed.ogg` on an error unless the caller
says otherwise. It is drawn at the very end of `Engine::render`, after `GUI::display`, so it sits over the
GUI, the editors' panes and everything else. Everything with something short to say goes through it — both
editors, the menu, the browser build once its fullscreen is gone (`window.md`), and four failures that would
otherwise reach only the log: a skin missing or unloadable (`Level::loadSkin`, one message per skin *name*
rather than one per missing file), a music track that cannot be opened (`Engine::playMusic`), a level that
will not load (`Level::loadErrorLevel`, where all three of `Level::load`'s failure paths already met), and a
campaign that will not load (`Campaign::load`).
Each names the bare filename: the full path leads through an archive and its password and tells nobody
anything.

Two callers opt out. `Campaign::load` takes a `quiet` flag for `isImportableArchive`, which only asks
whether an imported file *is* a campaign — a skin that is not one is not a broken campaign. And
`loadErrorLevel` says nothing for the editor's palette levels (`cat<N>.xml`), which belong to the game and
are not a file anybody asked for. In the select-level preview the skin and level messages come without the
sound, because stepping through a broken campaign would otherwise beep at every keypress.

Several messages stack: the newest takes the top edge and pushes the older ones down a bar each. One that
has run out slides up by exactly one bar height, which puts it off the screen if it was on top and *behind*
its younger neighbour if it was not — hence the draw order, oldest first. Position and opacity move
together, 0.1 s each way and not counted against the hold time, because the bar is not fully opaque. Asking
twice for the same text and type does not stack two copies; the hold time becomes the longer of the two and
the sound plays again, because the sound answers the click and not the message.

**Language on first start** is the system's, not English. `Engine::detectSystemLanguage` asks
`GetUserDefaultUILanguage` on Windows, `navigator.languages` in the browser and `LANG` elsewhere, and
answers only `de` or `en` — every ID in `languages.txt` has an English body and a German
one and nothing else, so detecting `fr` would give a wholly English game that merely believed otherwise.
The one `§fr:` and `§es:` in that file are its own header explaining what the tags mean. It runs at every
load of the configuration, and its answer stands where `config.xml` has no `<Language>`. Nothing ships a
`config.xml` template — not the installer, not the web build — because a template's `<Language>` would
overrule the detection for every player alike.

**The dialogs share one layout.** The content stands 10 from the body's edge on every side, with 10 between
its groups and down to a row of buttons 30 high. The body begins at y 20 below the title bar, so the content
begins at y 30. The frame is a line one pixel wide all round (`GUI_Window::onRender`), so of the light body
9 pixels show on every side. No window is taller than 476, since its title bar begins 4 above it. In the options and the
level settings, which take most of the screen, a label stands 5 above what belongs to it and the rows of a
group 2 apart, and each window has the y that centers it with its title bar. A list is as high as its rows
and 4 more, so that no sliver of the next row shows. OK stands at the bottom left and a second button at the
bottom right. A question has the answer that does it, such as Yes, at the left, and the one that leaves it,
No or Cancel, at the right. Its buttons stand one empty line below the last line of its text, 15 like the
gap between two paragraphs. So the text has as many lines in German as in English, and where it varies the
window is sized by it (`GS_Menu::askConfirmation`). The buttons are 135 wide, but where they stand in
columns with others above them (the options, the editor's menu, the Manager). The help and What's New are
the same window but for what is between: the same box for the text, the text 7 and 5 pixels into it
(`GUI_ScrollText`, `help.xml`), and OK in the same place. A button's image is as large as the button unless
`<Image>` says `w` and `h`, which puts a smaller one in its middle, as on the arrows of the help.

**Localization.** Any user-facing string starting with `$` is an ID resolved against `data/languages.txt`
by `Engine::localizeString` / the free `loadString` helper. In that file a `$ID` line is followed by
per-language bodies tagged `§en:`, `§de:`, `§fr:`, `§es:` — that prefix is the section sign, 0xA7 in
Latin-1, not the pilcrow. The file is UTF-8 with a byte order mark, and so is `changelog-de.txt`:
`FileSystem::readTextFromFile` reads both and hands over the Latin-1 the game and its fonts work in. A
separate character, `¶` (0xB6), inserts a newline inside a body. Missing translations fall back to English.
Level titles, tooltips and menu captions in XML all use these IDs.
`%FILE%` in a body stands for a file's name, which the code puts in after localizing - the Manager's
questions (`filesystem.md`) - so that each language decides where in its sentence the name goes.

**The changelog is written for people and shown by the game** (`WhatsNew`, `whatsnew.cpp`): `changelog-en.txt`
and `changelog-de.txt` beside the exe, the newest version first, each a `Version x.y.z` with a rule under it and
points beginning `- `, indented by four where they stand under another. `GUI_ScrollText` wraps them to the
window, so the lines of the file mean nothing. A file that is missing or holds no version ends the game with
`missingFileError`, as one missing from `data.zip` does. `verify.py`'s `changelog` check holds both files to that
form and to the same points. When it comes up by itself is in `filesystem.md`.

**No string names a key.** A message that writes "(F5)" or "Return/Enter" into its text is a lie to everyone
who rebound anything, so `%BINDING{$A_RESTART_LEVEL}` stands there instead and expands to whatever that
action is bound to now: both keys separated by a slash, one on its own, or the word for unassigned.
`%BINDING_OPTIONAL_RIGHT{…}` is the same with a leading space and *nothing at all* when the action is
unbound, which is what a button caption naming its own shortcut wants — "Restart Level" and not "Restart
Level ". `Engine::expandBindings` does it once, on the finished text, which is why `localizeString` is a
shell around `localizeStringRaw`: the raw half recurses through the `$ID` lookup and the English fallback,
and expanding on the way out of each would be the same work several times over. `verify.py`'s `bindings`
check reads every marker against the `registerAction` calls in `main.cpp`, because an action that does not
exist expands exactly like an unbound one and would otherwise be found by a player.

**`VirtualKey::niceName` is what a player reads**, as against `name`, which is SDL's, and `id`, which
config.xml holds and can therefore never be translated. It is a `$ID` and not finished text because the
language can change while the game runs. The table in `engine.cpp` spells each id out rather than composing
it from the key name, so that `verify.py`, which collects `"$…"` literals from the source, catches one that
`languages.txt` does not have; a key with no entry keeps SDL's own name with the first letter raised, which
is all `F5` needs. A joystick keeps a device word in front, localized separately, because `B3` beside a
keyboard key would say nothing about where it is.
