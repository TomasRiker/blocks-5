#ifndef _TESTHOOKS_H
#define _TESTHOOKS_H

/*** Reporting point for the test harness's remote control ***/

// The GUI tree with every element's window rectangle, so that a test clicks
// on a name ("Menu.Options") rather than on a coordinate read off a
// screenshot; the click itself stays an ordinary mouse click through SDL,
// Engine and GUI. Besides the report, the native requests can stop the
// clock, switch the game state and press a button (see pollRequests()).
//
// Compiled only with -DBLOCKS5_TEST_HOOKS; the shipped build contains none
// of it. In the browser JavaScript fetches the answer
// (WebBuild/test_hooks.cpp); natively it goes through a file.

#ifdef BLOCKS5_TEST_HOOKS

namespace TestHooks
{
	// The whole GUI tree as JSON.
	std::string dump();

	// Which element a click on this point would reach: how a test sees that
	// something else lies on top of its target.
	std::string hitAt(int x, int y);

	// What a finger pressing at this point would press (GUI::pickTouchTarget),
	// as "name x y moved" or "name x y stays": the element, the point it
	// would be pressed at, and whether the press was moved - to another
	// element, or within one, as off a window's body onto its title bar. "-"
	// for the name where nothing is hit at all.
	std::string touchAt(int x, int y);

	// Runs a level of its own for numTicks ticks, without a picture and as fast
	// as it goes, and returns what changed in it, a line a tick: what moved to
	// which cell, came, went, switched. LinuxBuild/test/logic.sh compares that
	// with what 1.1.2 did. keys is what Bob does: a line for a tick, with the
	// names of the actions tapped in it.
	std::string logicLog(const std::string& levelFilename, const std::string& keys, int numTicks);

	// The harness's finger. Where B5_FINGER is set, every press counts as a
	// finger's, and the value is the game pixels per reference pixel
	// (Engine::getReferencePixelScale), so that the reach does not depend on
	// the size of the harness's window. 0 where it is not set.
	float fingerScale();

	// Clear the frame timings and the draw and cache counters. The dump
	// reports them without clearing, because the -perf overlay reads the same
	// numbers, so a measurement says here where it begins.
	void resetStats();

	// Stop the logic clock at a named tick of Engine::sceneTick. The seeded
	// generator is keyed on that tick, while how many ticks a machine runs
	// per rendered frame depends on its speed, so a named tick is what makes
	// a frame comparable between two builds. checkFreeze() runs before each
	// tick, so the clock stops exactly on the tick asked for.
	void freezeAt(uint tick);
	// The same for a crossfade: stop at the first tick at which the running
	// crossfade has reached ms milliseconds, whatever screen clock stands.
	void freezeAtFade(uint ms);
	// fadeMs is the running crossfade's progress in milliseconds, or -1
	// where none runs.
	void checkFreeze(uint tick, int fadeMs);
	bool frozen();
	// True exactly once after the clock stops: the main loop then renders
	// the frozen frame once more with getTime() pinned to zero,
	// so the picture does not depend on the harness's timing.
	bool frozenFrameDue();

	// One logic tick per rendered frame, for a screen whose picture depends
	// on how many frames were rendered rather than on how many ticks ran.
	void setLockstep(bool on);
	bool lockstep();

	// Every draw call the game issues, counted natively by the wrappers at
	// the foot of testhooks.cpp; Engine::render() reads it before and after.
	// In the browser nothing feeds it: WebBuild/test/harness.js counts on
	// the WebGL context instead.
	extern uint drawCalls;

#ifndef __EMSCRIPTEN__
	// Answers a request waiting in $B5_TEST_DIR. Called once per logic tick
	// from Engine::update(), and in the tick's place while the clock is
	// frozen.
	void pollRequests();

	// Whether the frame's last rows look the same when Renderer::getWatched() says
	// so. The CRT filter leaves them out then. Called before every present, with
	// the frame bound.
	void checkWatchedRows();
#endif
}

#endif // BLOCKS5_TEST_HOOKS

#endif
