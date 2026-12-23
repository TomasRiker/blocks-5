# What 1.1.2 does, tick by tick

`../logic.sh` and `WebBuild/test/logic.js` run the levels in here and compare
whatever happens in them with what the released 1.1.2 did. For each level:

    <level>.xml     the level, an ordinary one for the level editor
    <level>.keys    Bob's keys, a line "<tick> $A_RIGHT" or "<tick> $A_PLANT_BOMB $A_RIGHT"
    <level>.txt     the record: what 1.1.2 changed in which tick

A record has a line for each tick in which something changed, and its last line
says how many ticks it covers:

    106: +Diamond 3,19; -Block 3,19
    140: Box 14,4>13,4; Elevator 13,4 dir=3; Elevator 14,4>13,4
    334: -IceBox 7,11; E_LightBarrierReceiver 20,5 out=0
    560: end, 49 sparks

`+` and `-` are objects that appear and are gone, `>` is a step from one cell
to another, and the rest are states: a teleport under way, a fall, a lit bomb,
a circuit's output, and of the level the diamonds, the power, the light, the
tiles and whether it is finished. The sparks are those of the teleports. They
touch nothing, but each of them takes random numbers, so with one more or less
everything random after it goes another way. `TestHooks::logicLog()` writes the
same lines from today's game.

## When a level differs

The test names the first tick that differs and what happened there in 1.1.2
and now. Look at that one: whatever differs later may be a consequence of it.
The change under test did it, whether that was a rounding, another type for a
number, another place in the source or another drawing depth, which also
decides who moves first. **The record is not what gets adjusted.** Only where
the game is meant to play differently from 1.1.2 does a level or its record
change, and then the text below says so.

## The levels

These are there for things that went wrong before and that no other level sees:

| level | what runs in it | what it holds |
| --- | --- | --- |
| `teleport` | blocks that go round and round, queues in front of a target still taken, two that swap places | the 49 and 50 ticks of a teleport, `Object::update` |
| `mirrors` | mirrors, lasers and boxes that ride on elevators in rows 3, 6, 9, 12, 16 and 24 | `Object::shownPosition` and `interpolation` in `double` |
| `rows` | mirrors that slide on ice up to something that begins to fall in the same tick, in rows 3, 6 and 12 | the same for blocks, activators and mirrors, which set an `interpolation` of their own |
| `cannons` | cannons turned by Bob and fired 29, 30 and 31 ticks later | `Cannon::shownDir` in `double` |
| `bombs` | bombs Bob plants beside bombs that were there | the batch numbers of `Level::addNewObjects` |
| `beside` | a bomb Bob plants beside one that goes off in the same tick | `Level::update` sorting before it adds the new objects |
| `pairs` | bombs of equal rank among 138 rails | the sorting algorithm in `walkorder.cpp` |
| `circuits` | circuit parts that fall into holes while others still listen to them | `Pin::disconnect` leaving the last value |

And these for everything else that takes ticks:

| level | what runs in it |
| --- | --- |
| `bob` | Bob collects, pushes, slides, rides an elevator, works every switch and panel, cuts the power of what runs below him, is teleported, plants and puts down bombs, and leaves by the exit |
| `ticks` | beams crossed by falling and riding things, how long everything burns in a laser, in fire and in lava, a belt under six lasers, diamond machines, brittle ground, and what falls on somebody's head |
| `shots` | what a shot hits, breaks and lights, three and four mirrors in a row, a cannon that rides, boxes that ride through the line of fire, and the 100 ticks to the next shot |
| `rails` | every kind of rail, elevators that meet, push each other and leave a damaged track |
| `gates` | every circuit part, fed by a clock and two flip-flops that halve its beat |
| `order` | an activator that rides into a beam, a bomb over a laser, boxes on panels beside it, each played differently once another of them is walked first |

What draws a random number stays out: enemies, eyes and toxic waste, whose
next step 1.1.2 and today's game may draw differently, and a tile `k`, whose
life in a laser 1.1.2 never set.

## Another level, or a longer one

Build it in the level editor, copy it here, write its `.keys` if Bob is to do
something, and let the released program write its record:

    LinuxBuild/test/logic/record.sh shots 300

`record.sh` fetches the 1.1.2 setup, runs its `blocks5.exe` in Wine with
`record.cpp` inside, which steps the level and writes the lines above, and
says what it needs installed. Run without a word it makes all the records
again, after which `git diff` has to show nothing.
