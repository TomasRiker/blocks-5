#include "pch.h"
#include "web_bluescreen.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>

namespace
{
	// One line per paragraph: the page wraps them, at 80 columns like the
	// original or at whatever a narrower screen has.
	const char* p_text =
		"A problem has been detected and Blocks 5 has been shut down to prevent damage to your free time.\n"
		"\n"
		"TOO_MUCH_FUN_IN_NONPAGED_AREA\n"
		"\n"
		"If this is the first time you've seen this Stop error screen, don't panic. If it appears again, follow these steps:\n"
		"\n"
		"Check that any new dynamite is properly installed. Disable or remove any newly planted bombs. If problems continue, contact your level designer.\n"
		"\n"
		"Technical information:\n"
		"\n"
		"*** STOP: 0x0000B10C (0xB0B5EA75, 0x00000001, 0xDEADD1CE, 0x00000000)\n"
		"\n"
		"*** BLOCKS5.SYS - Address DEADD1CE base at B10C5000, DateStamp 3d6dd67c";
}

void WebBlueScreen::show()
{
	// Go silent first. The main loop is about to stop, and updateSounds()
	// with it: the music would play out what it has queued, up to a second,
	// and a looping effect would never stop.
	alListenerf(AL_GAIN, 0.0f);

	EM_ASM({
		if(document.getElementById('blocks5-bsod')) return;

		// Leave fullscreen, as a program that quits gives the screen back.
		// The overlay would show either way: the fullscreen is on the root
		// element, and everything on the page stays inside it.
		if(document.fullscreenElement && document.exitFullscreen) {
			try { document.exitFullscreen(); } catch(e) {}
		}

		var pre = document.createElement('pre');
		pre.textContent = UTF8ToString($0);
		pre.style.cssText = 'margin:0;font:inherit;white-space:pre-wrap;';

		var hint = document.createElement('div');
		hint.textContent = 'Reload the page to restart the game.';
		hint.style.cssText = 'margin-top:2em;text-align:center;';

		var box = document.createElement('div');
		box.appendChild(pre);
		box.appendChild(hint);
		box.style.cssText =
			'font-family:"Lucida Console",Consolas,"Courier New",monospace;' +
			'line-height:1.35;color:#fff;width:92%;max-width:80ch;';

		var screen = document.createElement('div');
		screen.id = 'blocks5-bsod';
		screen.appendChild(box);
		screen.style.cssText =
			'position:fixed;left:0;top:0;width:100%;height:100%;z-index:2147483647;' +
			'background:#0000aa;display:flex;align-items:center;justify-content:center;' +
			'cursor:default;overflow:hidden;';
		document.body.appendChild(screen);

		// The largest size at which all of it fits, with a margin, whatever
		// the window and whichever of the fonts is there. Again on every
		// resize, and leaving the fullscreen is one.
		var fit = function() {
			var size = 19;
			do box.style.fontSize = size + 'px';
			while((box.offsetHeight > screen.clientHeight * 0.92 ||
			       box.scrollWidth > box.clientWidth) && --size >= 4);
		};
		fit();
		window.addEventListener('resize', fit);

		// Reloading is the player's to do from here, so the page gives back
		// the pull-to-refresh it keeps from the browser during play. F5 is
		// given back in pre.js.
		document.body.style.touchAction = 'auto';
		document.body.style.overscrollBehavior = 'auto';
	}, p_text);

	emscripten_cancel_main_loop();
}

#endif
