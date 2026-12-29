---
paths:
  - "Blocks5/src/{renderer,renderstate,screenregion,level,texture,textureatlas,tileset,sprite,particlesystem,lightning,distortion,lava,glextensions,engine,crossfade,hint}.{cpp,h}"
  - "Blocks5/src/cf_*.{cpp,h}"
  - "Blocks5/src/vec.h"
  - "Blocks5/src/renderlayer.h"
  - "Blocks5/src/fatalerror.{cpp,h}"
  - "Blocks5/src/util.h"
---

# Rendering: the GL floor, the renderer, its bracket, the files that own raw GL

**The renderer is under the whole game** (ROADMAP 54 is the redesign that put it there). Everything the
game draws — the level, the GUI, the game states, the crossfades, the
credits, the weather, the distortion grid, the hint's note — goes through `Renderer` (`renderer.h`), the present
draws through a `PresentProgram` of the filter's, and raw GL survives only in the files that own it, which
`verify.py`'s `RAW_GL_FILES` lists with a reason each: the renderer itself, the texture upload, the engine's
framebuffer, render target, readback and present, the present filters, and the entry-point loader. Of the
fixed function only the vertex stage is left, natively and where a driver's vertex shaders are slow (below),
and the browser build links against WebGL alone, with no emulation in between.

**The floor is GL 2.0 with framebuffer objects, and it is a floor, not a hope.** Buffers are core in GL
1.5 (2003), shaders in GL 2.0 (2004), framebuffer objects an EXT from 2004; both software rasterizers
tested against, llvmpipe and SwiftShader, carry all three, and in WebGL 1 they are core — so
`GLExtensions::init` resolves all three and stops where one is missing, and `Renderer::init`,
`createFrameBuffer` and `createUpscalerGL` add the failures a resolved entry point can still produce, a
program that will not link and a framebuffer that will not complete. The message is written for a new
machine in a particular state, not an old one: Windows with no graphics driver in play — fresh
installation, safe mode, a VM, an RDP session — hands out `opengl32.dll`'s GDI Generic renderer, OpenGL
1.1, so the box names the missing group with `GL_VERSION`, `GL_RENDERER` and `GL_VENDOR` and says to
install the driver, which turns a support mail into a self-fix.

**`fatalError()` (`fatalerror.h`) is the one way the game gives up**, at the start and while it runs. Its
window holds a whole mail to the author, `log.txt` included, that the player only has to copy and send, and is
written once per platform: a dialog of `resources.rc` under Windows, zenity or kdialog under Linux (the pair
the file dialogs reach for), a DOM overlay in the browser. Both languages stand in the call, not in
`languages.txt`, which may not be loaded yet or be the file that is missing. The Linux half uses `fork`/`execlp`
rather than `system()`: an argument handed straight to the program needs no quoting and can carry no command.
`execlp` returns only where the program is missing, so the child's `_exit(127)` is how the parent knows to try
the other. The address stands alone in `mailaddress.h`, because a privacy guard can refuse an assistant every
file that holds one.

Where the graphics are at fault it is called through `graphicsError()`, which puts under the message what the
player can do: on a desktop that is the driver, in a browser also the browser itself and its hardware
acceleration. `Engine::init` asks for the browser's WebGL itself, because SDL returns a display without any, and
the first GL call then throws, which the player sees as a black page. `WebBuild/test/nographics.js` tries that
and a refused shader. `missingFileError()` is for the game's own files (`filesystem.md`).

**A crash ends in the same window, from a new process**, `blocks5 -crashreport`, because nothing in the crashed
one is to be trusted. Under Windows the `__except` in `main.cpp` starts it after writing its stack trace, and an
unhandled exception filter does for the threads that decode music and make videos; a Debug build has neither,
which leaves the crash to the debugger. Under Linux a signal handler does both, on a stack of its own and with
the `clone` system call: `fork()` waits for `malloc()`'s lock, which a crash inside `malloc()` still holds. In
the browser there is no second process, so `pre.js` listens for the `WebAssembly.RuntimeError` and asks the
stopped game for the window. `LinuxBuild/test/fatal.sh` and `WebBuild/test/report.js` try all of it (`testing.md`).

## The renderer

**A quad handed to `Renderer` is baked and queued, and one `glDrawElements` puts the queue up at the next
flush.** Baked means the transform is applied to the four corners on the CPU, the uv is multiplied by the
texture's `1/w, 1/h`, and the colour rides along per vertex — 32 bytes a vertex, 2D. The queue is a stream
VBO and a static index buffer of six indices a quad, `GL_TRIANGLES` because WebGL has nothing else, 16384
quads a draw at most. A flush happens where the next quad's *state* differs from the stream's — the state
is two things, the texture and the blend mode (`renderstate.h`), because those are what alternate from
quad to quad — where a scope begins or ends, where the stream is full, where the frame ends, and where
something raw needs the screen in order. The test hook reports every one of those by reason
(`batch.byReason`), which is the instrument every later tuning decision is made with. One GL 2.0 program
draws everything but the weather, the lava and the night vision: `texture2D * colour`, the colour clamped to 0..1 in the
vertex stage on every platform, and no `discard`.

**Every program takes its vertices the same way, natively maybe without a vertex shader.** A vertex is a position,
sets of two or four numbers, which are places in pictures, and a colour. The one vertex shader, written to fit each
program (`writeVertexStage`), only passes them on, so whatever else a corner needs is worked out on the processor, the
weather's scrolling included. That way OpenGL's fixed function can take the shader's place, which it does for a program without
one, in every context but a core profile's. An old driver may run vertex shaders on the processor: an Intel HD Graphics
on GL 2.1 takes 1.3 us for a quad with one, and 0.4 without. So `Renderer::chooseVertexStage` times both ways at the
start and leaves the shaders out where they are far slower. `log.txt` has the times and the way taken, and
`-vertexshader` and `-novertexshader` force one, under which `frames.sh` has to give the same pictures.

**The GPU sets off before the frame is complete.** Left to itself, a driver may hold the draws back
until it has collected enough of them or the frame is swapped, and the GPU idles meanwhile. So `Renderer::sendOff`
hands over what there is after the walls, after the particles, at the frame's end and before the CRT filter's last
pass, natively only. Each of these flushes the queue as well, so more of them would cost draws.

**Flat geometry is textured too.** The renderer owns a 32x32 texture with a white block and a soft disc.
A rectangle, a line, a keycap frame or a beam samples the centre of a texel inside the block — the centre,
so that linear filtering has one texel to weigh and the sample is exactly white — and a point stretches
the disc over its own size, which is what `GL_POINT_SMOOTH` made of `GL_POINTS`. "Texturing off" is
therefore a texture like any other, the flat things share one draw among themselves, and the GL enable is
no longer state the batch is drawn under. A line is a quad per segment, half the width to either side,
with a wedge on the outside of a turn so a laser, a wire or a shot has no notch where it bends —
`Renderer::polyline`, `line`, `point` and `rect` in place of a `glBegin`.

**The rare state is a scope, never a field.** Colour mask, subtracted alpha and scissor are RAII
objects (`ColorMaskScope`, `SubtractAlphaScope`, `ScissorScope`): each flushes on construction, applies through the renderer at
the next flush, flushes on destruction and puts the previous value back, so a restore cannot be forgotten
and nesting is the C stack — a scissor inside a scissor clips to their intersection. The night vision and the credits mask channels,
and the night vision subtracts alpha; a window, an edit box
and a list clip their contents, the level select its preview. Drawing inside a scope is ordinary batched
drawing, and a clear obeys the scopes as a draw does. A render target of another size
(`Renderer::beginTarget`, inside `Engine::beginRenderToTexture`'s framebuffer switch) pushes the
projection, an identity transform and no scissor, and `endTarget` puts all three back.

**Filling pixels is what an old graphics chip is short of, so nothing goes over the whole screen for a picture that
covers part of it.** `ScreenRegion` (`screenregion.h`) takes boxes and gives back a few rectangles that cover them and
never overlap. `Engine::borrowFrameCopy` copies such rectangles, `Renderer::wipe` and `rects` clear and draw them. Four
use it: the level's background, drawn only where neither the panel nor an opaque tile lies over it, which in most levels
is nowhere, the floor and the walls, the copy `Distortion` reads, and the GUI, which in a level is no more than the Menu
button. And `GS_Game` clips the level where the panel hides it. Level 28, with lava, rain and a dim
light, fills 1.4 million pixels a frame this way, and 2.3 million if each of them takes the whole screen.

**A particle's quad is no larger than what shows of the particle.** The rim of a soft sprite is too faint to change a
pixel, and the more a particle has faded, the wider that rim is. `Texture::getBoxesByAlpha` works out from a sprite's
pixels which box of it has at least a certain alpha, and `ParticleSystem::render` draws only the box that can still
change a pixel by half a step of 255. That halves the pixels of the rain's splashes and of the lava's glow. So a
particle system's texture has to keep its pixels, and one from `Texture::createFromPixels` asks for that when it is
made, because it has no file to read them from again.

**The GUI keeps its picture from one frame to the next**, in a texture of its own that `GUI::display` lays over the game
at the GUI's opacity, and is drawn again only when something in it has changed. No widget has to report that, be it for a
tooltip or another language: every frame the GUI is drawn inside a `Renderer::RecordScope`, where the quads go
into a `Recording` and not onto the target, and that is compared with the recording the picture was drawn from. What the
quads cannot show is another picture in the same place of a texture, so the recording holds how often each texture had been
written into by then: whoever uploads, copies or draws into one tells `Renderer::textureWritten`. Whatever a widget draws
has to be quads of the 2D batch, because nothing else gets into a recording. The one exception is a text field's caret,
whose blinking would have the picture drawn anew in every tick: `GUI::renderCaret` notes where it is, and `GUI::display`
draws it on top.

**The CRT filter leaves out the panel's rows by the same means** (`upscalers.md`). While the frame is drawn, the renderer
records what reaches into its rows from `WATCHED_ROWS` on, and the filter compares that with the frame before
(`Renderer::getWatched`). A draw by a program of its own or in 3D that reaches into them makes the recording incomplete,
and an incomplete one is like no other. A native test-hooks build reads the rows back before every present and logs an
error when they changed although the recording did not (`TestHooks::checkWatchedRows`), and `smoke.sh` fails on it.

**The frame is not cleared for a game state, which draws over all of it**: natively the last picture is still in it. A
skin's background may be transparent, and `BM_OVER_BLACK` keeps that from showing through, and the frame's alpha at the
1 that the night vision and the distortion grid go by. A test-hooks build fills the
frame with magenta first, so a hole that a state leaves shows in `frames.sh`.

**Nothing uses a stencil, and the framebuffer has none.** An Intel HD Graphics on GL 2.1 (driver
8.15.10.2900) completes an FBO with a packed or a stencil-only renderbuffer and then fails every stencil
test on it, so the two things that masked with one now mask without. The star wipe draws the new frame
inside the star as triangles whose uv is their own screen position (`Renderer::transformed`). The lava's
program multiplies it by what its edges leave of it, which is softer as well.

**The transform is baked in `float`, in GL's own arithmetic, and that is what makes a frame byte-exact.**
`Renderer::push`, `pop`, `translate`, `scale`, `rotate` and `loadIdentity` keep a 2D affine stack of
`float` entries, as GL's matrix stack was; a translate composes as Mesa's `glTranslated` does — the
products first, the old translation last — and a rotate takes its radians and then `sinf` and `cosf`,
which is why a right angle has a cosine of -4.4e-8 and not 0: the radians round to `float` before the
trigonometry, and forming them in `double` first moves a point at a 320-pixel radius by 0.000163 px. A corner is then summed in `float` and rounded at every step, the arithmetic GL's own
vertex stage does with a float matrix. Promoting the entries and rounding the sum once instead is the
exact way and buys nothing measurable: over 20 million rotated and scaled transforms the two differ for
41% of corners but by at most 0.000488 px, so 0.89% survive the 1/256 subpixel grid the rasterizer snaps
a vertex to and no oracle scene moves a single pixel — against four calls a quad in the renderer's
hottest arithmetic, paid for on every phone. The projection is the one matrix left to the GPU, as a
uniform; `Mat4::ortho` (`vec.h`) builds the same numbers `gluOrtho2D` did. The same `Mat4` stands in for
every other matrix the game once asked GL for — `gluPerspective`, `gluLookAt`, the in-place translate,
scale and rotate, the left-to-right sums in a product — keeping each call's *order* of operations, which
costs nothing and makes the two readable against each other, but not its precision: `Mat4` is `float`
throughout where GL and GLU were `double` in places. Where that reaches is `gluPerspective`: at the 90
degrees every caller but `CF_Zoom` asks for, its cotangent is exactly 1 either way and only the depth row,
`m[10]` and `m[14]`, can differ; at `CF_Zoom`'s narrower angles `m[0]` and `m[5]`, which put a corner on
the screen, can differ in their last bit or two as well. The four 3D crossfades and the credits' stars hand
`Renderer::quads3D` a matrix built that way with the projection in it, and the rain, the snow and the
clouds hand `Renderer::weather` one for each layer, built from the picture's texel scale.

**`quads3D` takes one matrix per call, so what differs per piece decides the draw count.** A crossfade's
geometry moves under one matrix and is one call. The credits' four hundred stars each have a model
transform of their own, which made them four hundred calls of one quad — so `GS_Credits::renderStars`
puts the four corners through that transform itself (`Mat4::transformPoint3D`) and hands the lot over
under `projection * view`: 403 draw calls a frame to
4, the median render 3.39 ms to 2.44 under llvmpipe, and a floor rather than the figure, since a software
rasterizer pays for fill where a driver and a phone pay per call. It is the same bake the renderer does
to every 2D quad, one level up. Anything else that grows a per-piece matrix belongs here too; what it
costs is the last bit, since the corner is then rounded by the model matrix and again by the draw's,
where it used to be rounded once by the product — 197 of the oracle frame's 307200 pixels, by at most 3
of 255.

**Nothing in this game depth-tests, so the order geometry is handed over in *is* the depth order.**
`GL_DEPTH_TEST` appears in no source in the tree, and the framebuffer has no depth buffer at all. Everything on screen is an alpha-blended quad painted over whatever was queued
before it, so anything whose pieces can overlap each other has to be submitted back to front, and the
sort that does it belongs in the code that owns the list rather than in the render path — a render that
sorts is a render writing to what it draws, and it pays per frame for an order that can only change per
tick. Three do it: `Level::sortObjects` puts the objects in the walk order (`walkorder.h`) before `Level::render`
paints; the hint note's `ROLL_TURNS` stops at half a turn because past that the unrolling cylinder's own
bands overlap in an order no submission can fix; and `GS_Credits::updateStars` sorts the four hundred
stars by distance from the eye.

The credits shipped without that sort, and the shape of it is what the rule is for: the list was walked
in reverse *birth* order, which reads like depth and is not. A star is born 150 to 200 ahead of the
camera with an offset of up to 80 in a random direction, so it is 70 to 280 away at birth while the
camera gains one unit a tick on it — measured, 52% of all pairs were the wrong way round through the
lead-in, whose four hundred are all born in its first tick and so in no order at all, and 21 to 27%
once stars were being recycled, with about half of the adjacent pairs wrong throughout.

What one swapped pair costs is worth knowing, because it decides where this class of bug is visible at
all. Under `BM_NORMAL` the two orders differ by exactly `a1 * a2 * (S1 - S2)` per pixel — the two alphas
multiplied, times the difference in colour — so the error vanishes wherever the geometry is faint and is
the whole picture wherever it is opaque. That is why the note's half turn is a hard limit and the star
field's disorder went unnoticed for years: a star fades as `1 / (1 + 0.001 * distSq)`, which is 0.01 at
the far end, and only the ones that have come close enough to approach 1 can be caught at it. The
oracle's frozen credits frame moves by 46 of 307200 pixels, by at most 3 of 255 — so no oracle scene
would ever have found this, and none of them is at fault: the oracle only asks whether two runs agree.

**Three shapes are not quads, and each is one with a rule.** A triangle is a quad whose fourth corner
repeats the third, so the second triangle of the split has no area — the hint's note mesh, the star
wipe, the scrollbar arrows. A one-pixel line is `Renderer::hairline`, which lights the pixels llvmpipe
lit for GL's own line, measured rather than derived: along the line a pixel whose centre lies in the
half-open span from the start point to the end, across it the pixel containing the coordinate, a
boundary going to the lower side in GL's coordinates — the column to the left, the row below on the
screen. `hairlineRect` is the four of a loop drawn separately, so that the corner two of them share is
lit twice, as GL lit it. The editor's marching ants are `dashes`.

**The index buffer splits every quad from its first corner to its third, and the choice shows.** A quad
whose attributes are not affine across it — the lava's four alphas, the lightning's trapezoids — is two
different pictures along the two diagonals. Mesa uses this diagonal for a `glBegin(GL_QUADS)` quad and
the other for a quad out of an array, so the oracle's frames hold both, and the renderer can draw only
one. It keeps the `GL_QUADS` diagonal because those quads are the many; the lightning is the one array-drawn
non-affine quad in the game, and its bolt moving by up to twelve levels inside is the accepted cost.

**`-flushall` is the bisecting tool.** It makes the renderer flush after every quad, so every quad is
drawn under the state that stood when it was handed in; the picture must be byte-identical to the
batched one, and where it is not, the difference bisects to the draw that was queued under the wrong
state. `?flushall=1` is the same switch in the browser.

## The bracket, and the files that own raw GL

**Raw GL stands inside a `Renderer::DirectGL` bracket wherever it runs while the renderer may hold quads.**
That is two files, `texture.cpp` and `engine.cpp`: a texture upload replaces what a queued quad samples, a
framebuffer switch moves where the queue lands, a copy or a read of the frame wants what is queued on it
first, and the present follows the overlays. The bracket's constructor flushes, so that what the raw code
reads or replaces is on the target; its destructor makes the renderer forget what GL holds, so that the
next flush applies everything again. "Restore" means invalidate, never reconstruct. `direct_gl_scope` is
the check, and it reads those two files with the block, chain and preprocessor rules a C++ object obeys;
`glGetError` and `glGetString` are queries and stand outside. The other owners need no bracket: the
renderer's own file is what the bracket exists for, the loader runs before the first quad, and the present
filters run inside `presentFrame`'s bracket.

**GL's texture binding is the current texture at all times except inside a flush.** `Renderer::setTexture`
binds for real, so that a `glTexImage2D` right after it lands in that texture, and a flush that bound the
stream's texture binds the current one back afterwards. The frame copies — `Engine::captureFrame` into a
texture from `createFrameCopyTexture`, drawn back through `getFrameCopyRef` in the game's own pixels —
bind for themselves inside `Renderer::copyFrame`, which flushes first because the copy reads the frame.
Every other GL texture the game makes comes from `Texture::createGLTexture`, so the upload stays in the
one file that owns it.

**A native test-hooks build reads GL back after every draw.** `Renderer::checkRecord` compares the
binding, the four blend factors and the blend enable, the program, both buffer bindings, the colour
mask, the alpha's blend equation, the scissor enable and its box against what the renderer applied, and
`frames.sh` fails on any line it prints. A wrong record is a wrong picture rather than a slow one, and a
message in a log nobody reads is not a check. Not in the browser, where that is a WebGL `getParameter`
per draw and would swamp `perf.js`; what it looks for is the tree's own code, the same on both platforms.

**In the browser every draw reaches WebGL as it was issued.** The build links against Emscripten's plain
WebGL library — no `-sLEGACY_GL_EMULATION`, no shim of the tree's own — so the renderer's `glDrawElements`
and the present's `glDrawArrays` are the WebGL calls a phone pays for, one to one, and a fixed-function
call anywhere in the tree fails the browser link as an undefined symbol. `web.md` has the rest.

## The tile grid, the sprites, the passes

**The two layers of tiles are finished pictures**, each in a texture out of the engine's pool, the walls' with their
shadows in it. `Level::bakeTiles` draws them with `BM_BAKE` when a tile has changed (`layerDirty`), the graphics have been
loaded anew (`Texture::getNumLoads`) or the details setting has moved the shadows. `Level::renderTiles` lays them down
under the caller's transform, the floor without blending (`BM_REPLACE`) where nothing of the background shows. That fills
the walls once and not three times and takes a dozen quads for up to 2500 tiles, for a difference of 2 in 255 at most. The
objects' shadows come before the walls' and not in between, which makes no difference as long as shadows are black. Only
the editor's palettes are drawn tile by tile.

**A level frame is a few draws, and the passes merge.** `Level::renderObjects` walks the objects of one
layer and each hands its sprites to `Engine::renderSprite`, which is `Renderer::sprite`; nothing between
two passes flushes unless the texture or the blend changes, so the objects' passes and the particles run
together. Measured with the oracle: a night-vision level draws 24
calls a frame where it drew 55, the lava level 24 where it drew 86, the level select 28 where it drew 80,
the options dialog 71 where it drew 209 and the Manager 58 where it drew 253 - a dialog's strings and
frames now share a draw wherever they share the skin. On a real phone batching is worth six times what
any desktop number says: the sprite batch that
preceded the renderer took a full level from **57 ms a frame to 9** against the same build with the
batching off, and that measurement is the reason the redesign exists; read every browser number as a lower
bound on what a phone gets.

**A sprite is drawn at the size it was given, odd numbers included.** `halfSize` and `otherHalf` split an
odd size rather than halving it, which spanned `size` texels over `size - 1` pixels and resampled; and
mirroring swaps the two `u` coordinates rather than applying a scale of -1, which on an asymmetric quad
shifts it a pixel. The only odd sizes in the tree are the 39x39 level-status stamp in
`gs_selectlevel.cpp` and `Menu.Donate` at 100x43 in `menu.xml`.

**Browser colour is the desktop's.** Every colour reaches WebGL as a float attribute of the renderer's
and is clamped in the vertex stage, the desktop's fixed-function clamp on every platform:
`Level::renderShine` hands in `deathCountDown * 5.0` from an exploding bomb and the spark bursts run a
particle's red past 5, and both come out as the desktop draws them; the GL emulation the browser ran on
until stage 3 computed `clamp(colour * texel)` instead and made a soft glow a hard-edged blob, which was
ROADMAP 42, and `clampColor()` is gone with its two callers.

**A render layer is a pass, and it has a name.** `renderlayer.h` holds the twelve `RL_*` that `Level::render`
walks in order, each a single bit, so an object's set is the OR of the ones it draws on.
`Object::getRenderLayers()` is a plain member behind an inline getter and deliberately **not** virtual:
asking costs a load, and — the real reason — a subclass cannot then answer differently from the `onRender`
it inherits. The mask may name a layer the object is not drawing this frame and may never omit one it is, so
`say()` and `flash()`, which draw from `Object::render` rather than `onRender`, add their bit and never
remove it.

`Level::renderObjects` skips an object whose bit is clear, which is most of them on most passes. **That is
worth almost nothing in milliseconds and was measured before it was built** — 27,720 no-op matrix
operations a frame cost 1.0 ms, so the 2,772 the old unconditional bracket spent were worth 0.1 ms. It earns
its place as names, and did so immediately by making a dead pass visible: `renderObjects(735, …)` walked
all 84 objects with a matrix bracket and a virtual call each, and no `onRender` had ever handled 735.

**Two `verify.py` checks guard the layers, each for a bug that compiled and ran.** `render_layers`: when the
values moved, every surviving magic number — `layer == 939`, `layer != 18` — became the wrong layer, and C++
compares an enum to an int without a word, so five such lines built on all three platforms and were never
true: the sprite texture stopped being bound for the lava passes, the wires lost their offset, the speech
balloons stopped appearing. `layer_bits`: `Electronics` sets `RL_WIRE` in its own constructor and draws
every connection on that pass, and all thirteen parts then ran `renderLayers = RL_MAIN` in theirs, which
runs after the base and wipes the bit — **not one wire was drawn anywhere in the game** for months, and the
only symptom is a picture with something missing. The check knows which ancestor put bits in `renderLayers`
and reports a subclass that replaces rather than adds.

**Two more police the renderer's convention, over the whole tree.** `raw_gl`: every `gl*`, `glu*` or
`glExt*` call stands in a file that owns raw GL, and every owner still holds one, because a raw draw
anywhere else lands underneath everything queued before it — the object that broke the rule looks right
while its neighbours do not — and a raw state change fools a record that is only as good as its
coverage. `direct_gl_scope`: in the two owners whose raw GL runs mid-frame, the call stands in a
`Renderer::DirectGL` bracket. The first is also what keeps WebGL's missing primitives out: a display
list, a wide line, `GL_QUADS` or the alpha test is a `gl*` call, and there is nowhere outside the owners
to write one.

**The editor's five palettes are the oracle for the first kind and blind to the second.** `cats.xml` holds
an instance of 60 of the 65 types `instancePreset` knows, so walking them draws all but two of the
`onRender`s in the tree — `Damage` and `Projectile`, which the game spawns during play and no palette can
place — and four of the five are byte-identical across such a change; the fifth, `Cat1`, has two
ConveyorBelts that start their band at `random(0, 6)` in the constructor, so `frames.sh` seeds it
(`B5_SEED`) and opens its editor scene on that tab. But `Cat4` holds the parts and nothing in it is
*connected*, so the `plain` oracle level carries a clock wired to a light bulb — the one thing that makes
the wire pass visible to a byte-exact comparison.

**There are no display lists anywhere, and `raw_gl` keeps it that way.** They were a second way of keeping
geometry beside these arrays, and one WebGL does not have — so every place that used one carried a browser
path under `#ifdef __EMSCRIPTEN__`; added back, one would compile on Windows, link on Linux and fail the
browser link, where no emulation stands in for it. The three that
used them are the tile grid, the font and `Lightning`, whose two passes are built when the bolt is
generated and drawn unchanged for the forty frames it takes to fade — only colour and alpha move.
`QuadVertex` in `renderer.h` is where the three meet.

**Anything that reads the rendered frame must bind the FBO itself**, and `Engine::encodeFrame` is the second
half of that rule: it binds the frame buffer before `glReadPixels` rather than reading
`GL_COLOR_ATTACHMENT0` of whatever stands bound. Its two callers inside the main loop — the screenshot key,
in the `frameRendered` block above the `unbindFrameBuffer()` that precedes the present, and the video
recorder, right behind its own `renderFrame()` — have it bound already, but the test hook asks from the *frozen* branch, where nothing has rendered
and the last present left the window's own viewport standing. What came back there was the frame rasterized
at 2x under a 1280x960 viewport, of which a 640x480 read takes one quarter — and a doubled quarter is
perfectly reproducible, so **the frame oracle compared it for as long as it existed**. `frames.sh` fails any
capture whose every row *and* column pair is a copy, the shape of an integer upscale whatever caused it.

`Engine::renderFrame` binds it for every frame. Between frames the *screen* is bound, left from the
previous present, and in the browser WebGL clears it before every frame. That is what once made every
screen transition start from black: the crossfade's one-shot capture of the old image read the default
framebuffer. `captureOldImage()` calls `bindFrameBuffer()` first and runs before anything draws again,
after the ticks that started the transition, so the FBO still holds the last frame shown, which is exactly
the screen being faded out.

**The weather is one draw, and the light goes into it** (`Renderer::weather`). `Level::render` and
the menu hand over a list of layers, as many for each effect as the details setting allows, and the program adds
them up where blending would go over the screen once for each. There are nine such programs, for one to three
effects of one to three layers. A light with a colour can only come in as the constant of the blend (`BM_CONSTANT`),
which takes clouds that are opaque all over and nothing else in the sky. Otherwise it is a quad under
`BM_MULTIPLY`, as every light is where there is no weather.

**The lava is one draw as well** (`Level::renderLava`, `Renderer::lava`). Its back is two pictures that fade into each
other in slow waves, its front a third one that swells and fades, and both end in a soft edge where the lava does. With
blended passes that takes a texture as large as the frame for each layer, six times as many pixels and four changes of
the target. The program adds the three up, each with a share that every corner has for itself, and
multiplies the sum by the alpha of a fourth picture, in which `Lava::bakeEdges` has worked out what the pieces of
`lava_edges.png` leave of a cell, for each of the 256 ways in which the eight cells around it can be lava or not. A cell
has a quad for every flow direction at its corners. Their shares at a corner, the mean of the cells around it
(`Lava::mixFlows`), add up to 1, so cells that flow in different directions agree along their edge. The quads have to add
up for that, since blending them over each other would not agree where three directions meet: the first one hides the floor
for all of them, and the others have no alpha.

**The night vision is one draw over a copy of the frame** (`Level::renderNightVision`), by a program of its own
(`Renderer::nightVision`). The frame's alpha says how dark it is. It is 1 all over by then, because everything
drawn into the frame leaves an alpha of 1 as it is, so there is nothing to wipe first. Every light takes its share
off it (`Renderer::SubtractAlphaScope`), and what glints (`RL_SPARKLE`) is drawn into the picture and lights it alike, so
that it is seen by its own light. The program reads both from the copy and writes the brightness as a shade of green,
darkened by the alpha and under two layers of noise. Blends could do that too, all but the brightness, because a blend
keeps the three colours apart, but they would go over every pixel four times: under llvmpipe on one core the night vision
takes 6 ms this way, lights included, and 8 to 9 that way. Its quad and its copy are the screen's, so every pixel is
made from the same one of the copy, whatever the camera shake does. It covers the screen under the panel too,
because a skin's panel may be see-through: the space skin's has round corners.

**What bends the picture goes through `Distortion`** (`distortion.cpp`), one grid for the toxic haze, the hot air
over lava and fire and the explosions' shock waves alike: `Level::renderDistortion` calls `begin`, an `add...` for each
effect that is going on, and `render`, which copies the parts of the frame that are read, once, and draws the cells
that bend, once. A new effect that bends is one more `add...`, never a copy and a grid of its own. What it costs is
the cells, not the copy: under llvmpipe the copy takes 0.1 ms and the field's 4000 cells take 5, so a cell that
nothing moves is left out. Only the haze needs them all, and larger ones for it would save too little to be worth a
second grid. The cells share their corners (`Renderer::mesh`), because a driver may run the vertex shader on the
processor: an Intel HD Graphics on GL 2.1 takes 1.3 ms for a thousand quads with four vertices each. The hot air,
which is there all the time in a level with lava or fire, leaves out the inside of a lake and is off at low details.

The copy (`Engine::borrowFrameCopy`) is of the screen, with the camera shake in it, so a grid drawn under the
level's transform and read in the level's coordinates would show the shake twice: a corner's uv is
`Renderer::transformed` of where it reads. A corner that is not moved reads its own place, which puts every
pixel's centre on its texel's, so a cell drawn without a bend leaves the picture as it was, byte for byte. What
is read stays on the part of the field that is on the screen, since the shake uncovers the background beside the
field and the copy holds nothing beyond the screen. All of it is drawn after the light and the night vision and
before `RL_OVERLAY`, the panel and the GUI, so none of those bends. The quads blend by the copy's alpha as well,
which is 1 there: everything opaque drawn under `BM_NORMAL` or `BM_MULTIPLY` leaves it so, and so does the weather.

**A scrolling texture offset is reduced to one period, and that is a phone bug.** `scrollOffset`
(`util.h`) reduces all five scrollers — the menu's title clouds, the level's rain, snow and clouds, and
the lava — and `wrapTextureOffset` the three with a wobble added on top, because each scrolls by an offset
that has been growing since the level began. A texture coordinate reaches the fragment shader as a
*varying* at that shader's float precision, and the renderer's fragment shader asks for `highp` only where
`GL_FRAGMENT_PRECISION_HIGH` says the browser has it; a phone without it gets `mediump`: ten mantissa
bits, which a desktop GPU implements as fp32 and the phone actually honours. The step it quantizes to is
**offset/2048 texels**, so the clouds — moving one texel a tick — drift smoothly for about forty seconds
and then go visibly steppy, and the rain, at twenty texels a tick, crosses the same line in two seconds.
Nothing is wrong on any desktop, which is what makes it hard to see.

Subtracting whole periods is **exact** under `GL_REPEAT`: it moves the finished coordinate by a whole
number and samples the same texel. Verified against the real matrix order — bind's `1/w,1/h`, the scale,
the translate and the rotate — for the four weather scrollers, deviation 0.000e+00 at offsets up to
900000. The period is the *texture's* own size, since a skin brings its own art.

**The reduction runs off the clock, not off a value that has been kept.** Each scroller's offset is
`rate · clock + base`, a straight line in a counter that is an exact integer — `Level::time` and
`GS_Menu::time` in milliseconds, `Lava::anim` in ticks — so `scrollOffset` forms that line and reduces
it in one step from the integer the caller still holds. A wobble bounded by its own sine is added
afterwards and the sum reduced again, which is exact for the same reason.

All of it is `float`, and the limit that puts on it is measured rather than assumed. The clouds scroll
one texel a tick, and that step comes out **exactly 1.0000 for as long as twelve hours in one level**;
after a day it is 0.5 to 1.5 and after three it collapses to a stutter of 0 to 2. `Level::time` starts
again at every level, so the float costs nothing a player can reach — this is a game, and a `double`
here would buy only a tidier number in a probe.

**The lava is the one whose period is not the texture**, and getting it wrong is a jump of half a tile.
Its four cousins scroll through the matrix they hand `Renderer::weather`; `Lava::writeQuads` writes the texels
into its quads' uv itself, from the tile's place in the level, on the 128x128 textures `Lava::bake` makes at
skin load out of the sprite sheet's two 16x16 lava pictures — a period of 128. Every level has textures of its
own, but the pixels are worked out only once for each picture, or that would be most of a level's load. The
front scrolls at half the speed, though, so a jump of 128 moves it
by half a period and only 256 moves it by one. `SCROLL_PERIOD` is therefore twice the texture, also
exact for the back at two periods. The `wobble` beside it is `2·sin(0.1·anim)`
and `3·cos(0.05·anim)`, and each of those reduces at a **turn** rather than at the tile: neither wobble
period divides 256, so reducing what feeds them by the tile would jog the wobble every time it came round,
while a turn cannot move a sine at all. Measured over `anim` 0..900000, both signs and both axes, the
sampled fraction agrees to 4e-12 of a texel; a wrap at 16 puts the front out by exactly 0.5.

**A phase is emphatically *not* reduced**, and `clockPhase` (`util.h`) exists to say so where a reader
would otherwise reach for the obvious. `sinf` and `cosf` reduce their own argument, against the real π
to as many bits as it takes, and land 3e-08 from the true sine at every clock value this game can
reach. Reducing by a `float` 2π first reduces against a constant that is itself 1.7e-07 out, and the
error grows with the turns thrown away: measured against the exact sine of the same float, 3.9e-05 one
minute into a level, **2.0e-03 after an hour**, 0.14 after three days. The library is better at this
than its caller. A texture offset is the opposite case and does reduce, because its period, a texture's
size in texels, is exactly representable, so `fmodf` divides by the right number and is exact; and
because the wrap is what the *shader* needs, not the CPU.

The counters are what runs out in the end: `Level::time` is `int` and undefined after **24.9 days** in one
level, `GS_Menu::time` and `Engine::time` are `uint` and wrap at 49.7; all three reset on entering a level
or the menu. The three helpers serve the five scrollers and the lava's two wobbles. The CRT filter runs
on the wall clock, which nothing resets: its flicker reduces the millisecond clock as an integer, before
it becomes a float, since its fastest term is the one a float second stops resolving first, and its
scan-line crawl is the one value kept, moved by each present's share of the clock, because its slope
follows a slider and slope times clock would throw the lines about whenever the slider moved. With those
in place and the wall clock an integer, **`double` is gone from everything that is drawn** — what is left
in the tree is `EM_ASM_DOUBLE` and the lookahead beside it, where a JavaScript number is an IEEE
double and nothing else will do, and the few values whose last bit the game's logic reads (`objects.md`).

## The atlas

**Most pictures share a GL texture, because most draws were a texture change** — 18 of a level frame's 24,
26 of the menu's 29. `TextureAtlas` (`textureatlas.h`) packs them into pages of 2048 square, capped by
`GLExtensions::maxTextureSize()` and added on demand up to four; a guillotine packer places them biggest
edge first, and free rectangles are joined back together when they make one. Two pages hold the resident
set — `data/` and one skin, 8.7 Mtexel of which 6.2 can be packed — where one 4096 page would allocate
64 MB to keep 25 MB of pictures. Draws a frame when the atlas went in: **menu 29 to 6, plain 16.4 to 7.4,
toxic 21 to 10, night and lava 24 to 14**. Two later changes took them further and the figures are worth
re-reading rather than carrying — measured on the oracle at seed 12345, **menu 5.0, plain 3.3, toxic 5.0,
night 11.9, lava 18.0**. What moved them is the lava's masking pass, skipped where a level has no lava,
and the renderer's own block and disc going into a page: the first flushes the renderer in every level
that runs it, and the second stopped every crossing between flat and textured drawing from
ending a batch.

**A picture says at its request whether it tiles**, because that is what decides whether it can share.
`Manager<T>::request` carries the resource type's options and `Texture::WrapMode` is two: `WM_CLAMP`,
nothing samples outside it; `WM_REPEAT`, GL wraps it at the *texture's* edge, so inside a
page it would read whatever was packed next door — a texture of its own. `Texture::NEVER_PACK` beside
the mode keeps a picture out for a reason that is not wrapping: the loading screen's `logo.png` is drawn
once and never again, and a quarter of a megatexel is the wrong thing to hold a page slot for — or to
leave a hole in one when it goes. Only the weather's pictures and the lava's three bakes are `WM_REPEAT`, and both
are drawn by programs of their own, which end a batch anyway.

**Every picture gets a texel of gutter, and it is exact rather than a fudge.** Linear filtering reaches one
texel past the coordinate it was given and there are no mipmaps anywhere in this game, so a copy of the
picture's own edge returns the same texel `GL_CLAMP_TO_EDGE` returned. **The arithmetic is exact**, because a page's edge is a power of two:
`px/pageEdge` and `origin/pageEdge` are both exact in float and their sum is exactly
`(px + origin)/pageEdge` — measured, 0 mismatches over 200,000 random float32 cases, since scaling by a
power of two commutes with rounding. All twenty oracle scenes were byte-identical when the atlas went in.

**That is exactness of the formula and not of the picture, and the difference has bitten twice.** What the
formula does not give is invariance when the *origin changes*, and a repack changes it — so does adding a
picture, which shifts what the packer does with the rest. Putting the renderer's own 32x32 block and disc
into a page moved five scenes: one pixel each in `night`, `lava`, `toxic` and `star`, 28 in `credits`, by
one or two of 255. A bisect kept every other part of that change and marked the picture `NEVER_PACK`, and
all twenty scenes came back identical, so the page is where it comes from and not the code around it. The
evidence points at `Renderer::point`, which lays a 16x16 texel disc over a 2 to 6 pixel quad: the vertex uv
is exact either way, but in a page it is a small delta riding on a large origin and the rasteriser
interpolates *that* across the primitive. **The atlas is not sampling-neutral for soft, sub-texel
geometry**, and a byte-identical oracle after a packing change is a result to be pleased about rather than
one to expect.

**And the clamp gutter is right even though this game never clamped.** That reads backwards, so it is
written down: `GL_TEXTURE_WRAP_S` and `GL_TEXTURE_WRAP_T` are set nowhere in the game's history — the 2014
import has eight `glTexParameteri` calls and all eight are the min and mag filters, and `95660bb`, the last
commit before the renderer work, has none either. Every texture ran at GL's default of `GL_REPEAT`; the
clamping in `applyWrapMode` arrived with `a37ff2e`, for WebGL 1's non-power-of-two rule. So a gutter that
wraps looks like the faithful one, and it was tried.

It is not, and item 60 is why. `GL_REPEAT` was harmless in 2015 **because the sheets had transparent
margins to wrap into**, and the crop deleted exactly those margins:

    sprites.png  pre-crop   256x1024   last row 1023: max alpha   0
    sprites.png  post-crop  256x 720   last row  719: max alpha 231

A fragment at v = 0 of the credits star sheet's first cell blends `(0, 159, 0, 134)` — opaque green art —
where 2015 blended `(255, 255, 255, 0)`. The oracle moves eight of the twenty scenes on a wrapping gutter,
`credits.png` by 82 of 255 over 462 pixels, and `star`, `lava`, `toxic`, `night`, `manager`, `select` and
`cube` by two to nine. Rotated and scaled quads reach an outer edge routinely — the credits stars through
`quads3D`, the crossfades, the night vision's noise sampled whole — so this is not a corner nobody visits.

The clamp gutter therefore preserves the behaviour 2015 *had*, while wrapping would restore the mode it ran
in and a bleed it never suffered.

**Nothing has to be told that a picture moved**, and that is what the whole design rests on: uv is written
in the picture's own texels everywhere in the tree and turned into the page's by the renderer alone, in
`UVMap` (`renderer.cpp`) and in `quads3D`, from the `uvOrigin` its `TextureRef` carries. So the font's cache and
the lightning's stay valid across a repack. A rectangle given back
is joined to its neighbours; where a reservation still cannot be met from the pieces, `Engine::update`
repacks at the top of the next tick — a point where the renderer holds nothing — with `glCopyTexSubImage2D`
page to page, both ends in GL's own coordinates so nothing is flipped. Without the joining a smoke run
repacked seven times; with it, once.

**A test-hooks build checks the rule on every quad.** `Renderer::checkTiling` fails a quad that samples
outside its own picture from a texture not declared `WM_REPEAT`, and `frames.sh` fails on the line. It
found one the twenty oracle scenes do not: `Crossfade` kept the frame copy's texel scale and rebuilt a
bare `TextureRef` from it, dropping the flag that says that ref's negative y wraps on purpose.

**Against the picture and not against [0,1], which stopped being the same thing when the atlas arrived**:
a page is one texture holding thirty pictures, so a quad can run a long way outside its own without ever
leaving the page. That is what `TextureRef::uvExtent` is for, and written the page-relative way the check
was green while a credits star sampled row 752 of a 720-tall `sprites.png` — the bug ROADMAP 60 records,
which shipped. It runs on `Renderer::quads3D` as well as on `queueQuads`, because that star field is drawn
by the 3D path and the check covered only the 2D one. Proved by injection: with the old `random(0, 23)`
put back, the `credits` scene reports `a quad samples texel 192.0, 752.0 of a picture 256 x 720`.

`Texture::applyWrapMode` tells GL the mode, and WebGL 1 forces its hand for a
non-power-of-two picture: it is complete only sampled with `GL_CLAMP_TO_EDGE` and without mipmaps, and
otherwise every access returns pure black, silently and with no GL error. So a `WM_REPEAT` picture that is
not a power of two is clamped with a warning — deliberately under Windows too, where NPOT with `GL_REPEAT`
would work, because a 300x200 rain that tiled for its author and not for his players is the worse failure.
The game's own art is all power-of-two; this exists for imported skins alone, and only for the weather,
since nothing else needs `GL_REPEAT` any more.
