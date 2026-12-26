---
paths:
  - "Blocks5/src/{level,object,stdobject,presets,electronics,pin,particlesystem,player,gamestate,crossfade,walkorder}.{cpp,h}"
  - "Blocks5/src/{e_,gs_,cf_}*.{cpp,h}"
  - "Blocks5/src/{activatorblock,arrow,barrage,barrage2,barrage2panel,barrageswitch,bomb,cannon,cannonpanel,cannonswitch,conveyorbelt,damage,diamondmachine,electricitypanel,electricityswitch,elevator,enemy,exit,eye,fire,hint,hotel,laser,lava,lightbarriersender,lightning,lightpanel,lightswitch,magnet,mirror,panel,projectile,rail,teleporter,teleportspiral,toxicgas,toxicwaste}.{cpp,h}"
  - "Blocks5/data/cat*.xml"
  - "Blocks5/data/level_*.xml"
  - "Blocks5/levels/*.xml"
---

# Game states, levels and objects

**Game states** are a stack. Each derives from `GameState` (`gs_*.cpp`: Loading, Menu, SelectLevel, Game,
LevelEditor, CampaignEditor, Credits) and is registered by constructing it — the base constructor calls
`Engine::registerGameState`. Transitions go through `setGameState`/`pushGameState`/`popGameState` by string
name with an optional `ParameterBlock` context, applied at a safe point by `processGameStateChanges()`, not
immediately.

**Level and objects.** `Level` (`level.cpp`, 78k, the second biggest) holds two tile layers plus a vector of `Object*` and a
spatial hash (`hashObject`/`getAllObjectsAt`). `Object` (`object.h`) is the base for everything dynamic;
behaviour is driven by an `OF_*` flag bitmask (`OF_MASSIVE`, `OF_GRAVITY`, `OF_DEADLY`, `OF_ELECTRONICS`, …)
plus virtual `onUpdate`, `onRender`, `onCollision`, `move`, `reflectLaser`, …. `StdObject` covers the plain
sprite cases (blocks, diamonds, grass), so most simple types need no new class. `Level::update()` is the tick
order: sort the objects into the walk order (`walkorder.h`, the order `Level::render` paints in, sorted here
again so that a tick walks the same order whether or not a frame was rendered since the last one) →
remove/add pending objects, the new ones at the end → `frameBegin()` on all → `update()` on all →
`Electronics::updateAll()` → particle systems → AI-trace decay → exit check.

**The logic keeps the timing of 1.1.2, to the tick.** Levels are built on it, the campaign's and the
players' own, and a machine that runs by itself has to go on running as it does there. What looks like
harmless rounding is part of that. The eased `shownPosition` never quite arrives, and the tiny rest it
leaves decides which of two objects in a row is walked first, so it moves a beam or a glance by a tick. A
cannon fires once its barrel is within 0.1 of its aim, which a quarter turn reaches after exactly 30 steps
of 0.03, give or take the rounding. So `Object::shownPosition` and its `interpolation`, and
`Cannon::shownDir`, are `double` where everything else is `float`, and have to stay that. The order in which
a tick walks the objects is the other half of it, since the first of two that want one cell gets it:
`walkorder.cpp` writes out the sorting algorithm of 1.1.2, which decides between objects of equal rank,
`Level::addNewObjects` gives out the batch numbers it goes by, and `Level::update` sorts before it adds the
new objects, not after. The fades and counters in `float` have been counted through and end on the tick they
always did, the teleport because it is tested half a step early. `LinuxBuild/test/logic.sh` runs levels made
for all of this and compares every tick with a recording of the real 1.1.2: run it after any change to an
object, `level.cpp` or the circuits, a drawing depth included, because that decides who is walked first as
well. What differs from 1.1.2 does so on purpose: a second direction held waits for its way to be free
(`Player::walkByKeys`, `input.md`), an item Bob passes on a quick turn is his (`takeFromPasser`), the devil's
four ways are equally likely, and a hotel save keeps a lit fuse, a cannon's aim and reload, and where
everything was on its way to its cell. An insect turning right round stands exactly between the two ways, so
there too the rounding decides, but `Enemy::shownDir` is `float` all the same: the insect draws every step at
random, and no level can count on its turns.

**Drawing from an `onRender` goes through the renderer**, and `.claude/rules/rendering.md` has the whole
of it. The short form: a sprite drawn with `Engine::renderSprite` is queued, not drawn, and so is a
`Renderer::inst().line()`, `polyline()`, `point()`, `rect()`, `quad()` or `triangles()`, which is what a
beam, a wire, a shot, a balloon and the hint's note mesh are; there is no `gl*` call in an object and
no way to make one, since `verify.py`'s `raw_gl` check keeps them to the files that own raw GL; the
texture is `Renderer::inst().setTexture(p_texture->ref())` for the sprites of a pass, or a
`RenderState` of the object's own for one draw; a class whose ancestor already put bits in
`renderLayers` — every `Electronics` part — adds with `|=`, since assigning wipes them, and the mask may
name a layer the object does not draw this frame but may never omit one it does; and nothing in a
render path calls `random()`. `layer_bits` and `render_layers` catch the layer mistakes.
ROADMAP 54 is the redesign that put everything through the renderer and took the GL emulation out from
under the browser build.

**Nothing in the render path draws a random number**, and the reason is not the one it looks like. **The loop
renders once a pass, not once a tick**: after the pass's ticks it draws the frame at `timeToProcess / logicRate`
of a tick further on (`Engine::renderFrame`), so a 60 Hz screen gets 60 pictures a second from 50 ticks, a
slow machine fewer pictures than ticks, and a fast one with no vsync up to one every `MIN_PASS_MS`. What a
draw really costs is the *shared generator*: a shipped build has no per-frame reseed (the one in `render()` is inside
`BLOCKS5_TEST_HOOKS`), so every draw the renderer makes shifts the sequence the logic then reads, by an amount
depending on how many frames the machine dropped and how much was on screen. `Object::glowJitter` is one
value in [-1, 1] redrawn in `frameBegin()`, and `noiseOffset1`/`noiseOffset2` (the night vision's noise) in
`Level::update()` — both once per tick, the same place and for the same reason the flash decays there.

**A frame between two ticks is a prediction, never an interpolation.** `Engine::getTickFraction()` (and
`Level::getTickFraction()`) says how far past the last tick the frame stands; whatever moves by
itself is drawn that far towards where the next tick would put it if nothing new happened: the eased
`shownPosition` and the glide on a copy (`Object::getDrawnPosition`), death, fall and teleport fades, a
collected item's flight to where its collector is drawn, the cannon's barrel and shots, the devil's hop, the
insect's turn, the hint note's flight and roll, the particles, the weather and lava clocks
(`clockPhase`/`scrollOffset` with `extra`), the crossfades, the
credits and the bouncing pause text. A level that did not run in the engine's last tick (paused, a menu
over it) keeps the fraction its last frame had, so the picture stops where it was rather than jumping back
by up to a tick's movement. The editor, a preview and a harness's one frame a tick get 0. Interpolating from the tick before would cost a tick of delay between a key and the screen. The
fraction is 0 outside a render, so a tick reads exactly what it always read, and every prediction is
guarded so that a fraction of 0 draws bit for bit what the tick alone would — which is what keeps the frame
oracle byte-exact. `Object::update` keeps the easing it always had and the prediction repeats it in const
helpers (`easeShown`), because `shownPosition` is logic: an elevator reads it. A render path may predict;
it never writes anything a tick reads.

**One draw tells the tick something, and it is no random.** A change of light closes a cover over the
level, switches the night vision under it and opens it again, and the switch must not come before a frame
has shown the cover closed, or a machine that drops frames would show the old light turning into the new.
So `Level::render` sets `lightCoverDrawn` once it has drawn the whole cover, and `Level::update` waits for
that before it sets `shownNightVision`, which is what the frames draw. It decides what is drawn and when,
and nothing of the game: `nightVision` itself changes in the tick the switch is worked.

**`Level::renderBeamShines` cannot take the object's `glowJitter` alone**: one value for the whole object makes every point of the beam breathe in unison, which reads as the beam
pulsing rather than light scattering along it. `pointJitter(seed, index)` hashes the per-tick value with the
point's index — `fract(sin(x) * 43758.5453)`, no state — so the jitter differs point to point as it always
did, and the beam draws nothing from the shared generator.

One jitter per object and not one per use: an object's own draws in a frame move together, which nothing can
see, while different objects stay independent, which is what reads as a field of lights. It is drawn for
*every* object rather than only the ones that glow, because a draw from the shared generator has to happen the
same number of times whatever is on screen, or a frame stops being reproducible from a seed. An object never
updated — an editor palette, a level select preview — keeps the 0 it was built with, exactly the brightness
the caller asked for.

**Three seeded streams, not two.** `Engine::render` and `Engine::update` each reseed from `testSeed()` and the
scene's tick — the odd half and the even half — which makes a frame reproducible however many renders fit
inside one 20 ms tick. A **level load** falls between ticks, where neither reaches, and a level's objects draw
from the generator in their constructors: a `Diamond` is `setAnimation(4, 5)` over an `anim` starting at
`random(0, 100000)`. Unseeded, the phase every object starts on continues a sequence whose length depends
on how many frames the machine managed on the way there, and the same diamond stands on a different
animation frame from run to run. `Engine::seedForLoad` is the third stream, called from the `Level::load` both overloads come through, offset
`0x40000000` clear of the tick's two. It is declared without a guard because `BLOCKS5_TEST_HOOKS` does not
reach `level.cpp`, and is an empty function in a normal build.

**All of it is night-vision-only**: `Level::renderNightVision` walks `RL_LIGHT`, and `Level::render` calls it only
`throughGoggles` - not in the editor, and by `shownNightVision`, the night vision as drawn, which a change of light
switches under its cover - so a level without night vision draws no shines at all. The one place a per-frame random
is still right is `CF_Rewind`: a tape's snow, tracking jitter and seam shift belong to an analogue signal
synchronised to nothing — which is also why a rewind transition cannot be captured by a byte-exact oracle.

**Something that reacts lights up.** `Object::flash()` sets `flashAmount` to `FLASH_STRENGTH`; `frameBegin`
decays it by `FLASH_DECAY` per tick and `Object::render` draws the object's own sprites over themselves once
more, additively — about 25 ticks, half a second. It is the acknowledgement a switch gives when
pressed, and the two counters at the bottom left give the same one when a diamond or bomb is collected:
`Player::addInventory` is the single funnel both go through, so it calls `Level::flashHudIcon` there, and
`GS_Game`'s HUD pass draws the preset a second time under the same additive blend. The two constants live in
`object.cpp` and are `extern` so the icons cannot drift away from the objects.

**Three positions, and only two are the game's.** `position` is the cell, `shownPosition` eases towards it
once a tick and is read by the logic too (collecting, the beams' hit tests, the elevator snap, the
sort), and the *drawn* position (`getDrawnPosition`, `Object::updateGlide`) is the shown one evened out
into a steady pace while an object walks step after step. An elevator keeps a pace of its own
(`steadyInterval`), so it is drawn at one from its first step on, where everything else eases into a lone step.
What it carries is drawn along with it (`Object::rideElevator`) rather than at a pace of its own. Nothing but
drawing may read the drawn one:
`Object::render`'s translation, `Pin::getScreenPosition` for the wires, the beam emitters' and the hint's
undoing of that translation, a beam as drawn (each traced point keeps its place relative to the objects
it took its x and y from, `BeamAnchor` and `Level::getDrawnBeam`), the collect flight's start and target, and the particles an object
throws off where it is drawn (its debris when destroyed, a bomb's smoke and blast, the enemy's cloud, a
cannon's smoke, a sleeping character's Zs). A draw that pairs the object's
translation with a shown position puts the two a fraction of a cell apart for as long as a walk lasts.

**A collected item flies to whoever took it**, instead of going out where it lay. `Object::render` has a
`collectFlight` branch beside the `falling` and `teleporting` ones, and it rides on the fade that was
already there: `disappear(0.2f)` runs `deathCountDown` from 1 to 0 over ten ticks, so `1 - deathCountDown`
is how far along the flight is and nothing new is counted. It is **a transform in `Object::render`
alone** and moves no position, not even the shown one — the item was taken the moment `onCollect`
returned and the cell is free, so none of this is visible to anything that decides anything.
`COLLECT_EASE`, `COLLECT_SHRINK` and `COLLECT_SPIN` at the top of `object.cpp` are the three numbers.

**What burns up is drawn into the fire first.** Fire and lava destroy an object in the tick it steps onto their
cell, when it is still drawn almost a cell away. So `Object::burnUp` only starts the countdown, `updateGlide`
goes on drawing the object to its cell although it is dead (anything else that dies stays where it was drawn),
and `goUpInFlames` adds the sound and the particles there. The object is gone in the same tick either way.

**An object's light fades with its sprites**, however it goes: `Object::render` puts `Level::setShineScale` round
`onRender` with the alpha the sprites get, so no class fades a shine by `deathCountDown` itself, or it would
fade twice. A fall and a teleport dim it further, and a fall shrinks it as well.

**A teleported object is drawn as a spiral, and that is no transform but a mesh.** `rebuildSprites()` notes
`getShownTeleporting()` on the object's `Sprites`, and `Engine::renderSprites` hands any that carry one to
`TeleportSpiral`, so every picture an object puts up, Bob's gas mask, the flash and the shadow included, winds
without a subclass knowing of it. `Object::render` adds a beam of light on both cells and the sparkles. The
beam stands inside the spiral, so `onRender` runs twice in that one pass, for the coils behind it and for
those before it (`Sprites::setCoils`), which an `onRender` that draws more than its sprites on `RL_MAIN` would
show twice. The object's own light stays on its cell but fades out there and in on the other, through
`Level::setShineScale` round `onRender`. In night vision the beams add theirs to `RL_LIGHT` and the sparkles
are drawn again on `RL_SPARKLE`, for which `teleportTo()` puts both bits in the mask of objects that never had
them. Dust in the beams goes up and comes down with the object, on whichever cell that is. The swirl on the
floor, drawn on `RL_FLOOR`, is there only while the object leaves, since that beam is the one that draws
something in. Where the target was taken, its beam closes as the object turns back, and the dust there only
drifts. None of it is a particle system's: everything about it follows
from `teleporting`, which only `Object::update` moves, and `teleportFailed`, and an arrival is the departure
backwards except that it winds the other way: that is what keeps it turning clockwise from above, like the
pad's swirl. The look is the constants at the top of `teleportspiral.cpp`.

Two things it has to get right. The target is read **every tick** rather than snapshotted, because the
player walks on during those ten ticks and an item aimed at where they were drifts off behind them — and
it is read by **UID** through `Level::getObjectByUID`, not held as a pointer, since ten ticks is long
enough for a player to be blown up inside them. A collector that goes simply stops moving the target. And
the flight starts where the collect is *noticed*, in `Object::update`, and not in `onCollect`: four
classes override that one and `StdObject`'s turns a second gas mask down and leaves it lying, so the test
is `!isAlive()` — `disappear()` is the one thing every accepting path does.

**The exit appears in a line of light that widens into it**, and that is picture only: `Exit::appear()` lets
the player out from the same tick on. Like the teleport it has no particles. All of it follows from the exit's age,
which is why `Exit::getAge()` is all its drawing asks for. The look is the constants at the top of `exit.cpp`.
The light goes round the middle of the cell and glows with the exit's own sprite, never with a shape of its own for
a door, since a skin may draw the exit as anything.

**The diamond machine** (`diamondmachine.cpp`) takes a block apart into sparks in its own colours, sampled
texel by texel through the debris mechanism, and brings more sparks back in to build the diamond; an aborted
conversion runs them backwards. The file carries the derivations — the travel formula the outward cloud and
the inward aim are both solved from, why `n` is the number of *moves* rather than the lifetime, and how the
abort (`DiamondMachine::abortConversion`) mirrors lifetime and damping. The block fades to
`CONVERSION_GHOST` over the conversion, and the outward sparks are dust rather than embers, so `OUT_BRIGHT`
and `OUT_END` are both 1 and only the opacity falls. Two things reach outside that file and break easily:
**`Particle::id`** is the one field that stays 0 everywhere else in the game, since the machine stamps its own
sparks per conversion and finds them again through `ParticleSystem::begin()`/`end()`; and `Particle` has a
constructor that zeroes every member, because the forty-nine callers of `addParticle` build one on the stack
and set only what they need, so a field none of them knows about would arrive as a random number. The sprite
must be the neutral white disc at (32,32) in `particles.png` — a particle is multiplied by its texture region,
and (32,0) is a pre-coloured orange that turned every cyan spark olive.

**The hint note** (`hint.cpp`) flies a 300x400 sheet of paper to the middle of the screen and unrolls it. The
geometry, shading and draw order are derived in that file, around `ROLL_TURNS` (0.50 — half a turn is a hard
painter's-order limit, not taste), `ROLL_BANDS` (48), `ROLL_LENGTH` (0.30), `PERSPECTIVE`, `VIEW_OFFSET_X`
(300), `SHADE_EDGE` (0.75) and `FADE_UNTIL` (0.5). What is worth knowing from outside:

- Paper and text are baked *together* into one texture (`Engine::acquireOffscreenTexture` +
  `beginRenderToTexture`) so the writing belongs to the sheet and flies, turns and rolls with it. It is
  composed with `glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`,
  which leaves the colour premultiplied, so it is drawn again with `(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`.
- **The writing is ink where the font says so.** A `hintfont.xml` naming `inkColorR/G/B` is handwriting,
  its glyphs white with the pen in their alpha, thinner along a stroke than where the ink pools:
  `bakeNote` writes it in that colour with no shadow, and the keycap frames follow, a frame taking the
  text's colour. A font naming none, `space`'s, writes white with a shadow at (1,0) and (0,1).
  `blocks_01`'s frame (`capTop`/`capBottom`) runs on rows 3..17, a row clear of its letters on both
  sides: frame and letters are one ink, and on the letters' own rows the one would run into the other.
- **The texture belongs to the Engine, not the note**, and that is not tidiness: the Engine deletes it with
  the framebuffer object, which `Engine::exit` destroys while the GL context still stands, and a note only
  hands its texture back for the next one. It is a **pool** because two notes overlap while one fades out, and
  sharing one texture meant a full render-to-texture, an FBO switch and a read-after-write stall per visible
  note per frame.
- **At rest the sheet is drawn at exactly 1:1 on whole pixels**, which is what `SNAP_RESIDUAL` is for: an
  exponential ease never arrives, so scale, angle and position are rounded once the residual is under half a
  pixel over the screen diagonal. Measured off a screenshot, 17% of outline pixels carried the font's own
  colour before, 58% after.
- **Whether it rolls at all belongs to the artwork**: a marker file `hintscroll.txt` beside the `hint.png`
  that is *actually loaded* — contents ignored, existence counts, resolved by `getSkinFilename` so it follows
  `default_hint.png` to wherever the picture really came from, and answered through `Level::isHintScroll()`.
  The way the note goes follows it: the paper rolls up first, the twenty ticks it took to unroll, and a
  panel has nothing to roll and goes the moment the note closes.
  Beside the image and not an attribute in `tileset.xml`, because `<Level skin0=… skin11=…>` picks each slot
  separately and a flag in the tileset would describe a different file. It must be **named** in the packing
  scripts rather than swept up as `*.txt`, since `password.txt` is deliberately packed unencrypted in a second
  pass; in `pack.sh` the name is tested for first, because `packInto` drops only *patterns* that match nothing
  and a plain filename survives an empty glob, which broke the `space` archive once.
- **Return, Escape, Space or a click on the field put the note away** without walking off the field, and do
  nothing else; every other key is the game's, and an arrow walks off, which closes the note too, so running
  past a note never stops. `Object::dismiss()` is a virtual answering false everywhere except a hint currently
  showing something (`isDisplayShown()`, which the test hook reports as `note`), and `Level::dismissDisplay()`
  asks the objects on the player's own field. A key asks it from `GS_Game::takeKeyPress`, before the actions
  and the GUI have seen the key, and a click from `GameGUI::onMouseDown`, which only a click on the field
  reaches - so Escape opens no menu and a click wakes nobody and works no switch, while the Menu button still
  opens the menu (`input.md`). A note put away stays away until the character leaves its field, or it would
  open again on the next tick.
- The mesh is `Renderer::triangles`, two a band in the order a triangle strip lays them, so every band's
  diagonal runs the same way. Nothing in the tree draws a `GL_QUAD_STRIP`, which WebGL does not have, and
  nothing new may: a strip is triangles handed to the renderer.
- **The editor's preview follows the caret**: inside a `\xA7xx:` section of the text box it shows that
  language, ahead of the first marker the active one - `languageAtCursor` in `gs_leveleditor.cpp`,
  handed to `Hint::setPreviewLanguage`, which the preview layer alone reads, so a note in a running
  level never bakes in it. `Engine::localizeString(text, language)` swaps the language for the one call,
  the way the English fallback does inside, so the key names the bindings expand to follow it as well.
- `Hint::onCollect` is deliberately empty, existing solely to stop `Object::onCollect` making the note
  disappear. **The two sounds are in `onUpdate`, by its clock, and not there**: `Object::update` calls
  `onCollect` on every tick a player stands within six pixels of the centre, and since the note never
  disappears, that is every tick of a visit. `hint.ogg` plays in the tick the note opens (`activeTicks` at
  0, where the flight target is decided), `hintscroll.ogg` in the tick the paper sets off, unrolling or
  rolling up, and the second only under `isHintScroll()`, because the panel a skin without the marker
  draws is flat and rolls nothing. Neither spreads its pitch: a spread draws from the level's generator
  and would move every random number after it, the oracle's `hint` scene included. The rustle's instance
  is kept, and a motion cut short - a reversal, or the object removed - slides it to zero while the new
  motion gets its own; a motion that runs to its end lets it play out. To zero and not paused, because a
  paused instance is never reaped (`diamondmachine.cpp` has that trap written out). And a bake that fails — out of texture memory, a lost context — draws nothing that frame rather
  than falling back to a flat sheet; `bakeNote` runs again on the next.

**Presets are the object factory.** `presets.cpp` maps a type-name string to a constructed `Object` in one
long `if/else if` chain (`instancePreset`), plus a `texCoords` table for the editor's sprite. Adding a type
means: write the class (if `StdObject` won't do), add sprite coords and a branch in `presets.cpp`, override
`saveAttributes` to round-trip its XML attributes, and place an instance in the right `data/cat<N>.xml` so it
appears in the editor palette (the palettes are themselves Levels, `p_cat[0..4]`).

**Electronics** (`electronics.cpp`, `pin.cpp`, `e_*.cpp`) is a small wire-level simulation layered on objects:
parts expose input/output `Pin`s, connections are saved separately from ordinary attributes
(`saveConnections`/`loadConnections`), and `Electronics::updateAll` propagates values each tick with an
undefined state for inputs that were never connected or have not settled. An input whose source is
destroyed keeps the value it had last, as in 1.1.2 (`Pin::disconnect`).

**Level file format.** A level is XML: `<Level>` attributes for size, skins, weather, light colour,
diamonds needed and music; one `<Layer>` per tile layer containing `<Row>` strings where each character's
raw code is the tile ID (space = 0); then a flat list of `<Object type="…" x="…" y="…" …/>`. Campaigns
(`campaign.cpp`) are an ordered list of level filenames, shipped zipped in `levels/campaigns/`.
