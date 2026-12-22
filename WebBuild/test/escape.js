// escape.js - what a keyboard's Escape does in the fullscreen, in a browser
// that hands the key to the page and in ones that do not (window.md).
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node escape.js
//
// Headless Chromium has no exit of its own on Escape, so every fullscreen left
// here was left by the page or the game.

const h = require('./harness');

const isFull = page => page.evaluate(() => !!document.fullscreenElement);
const hasQuit = page => page.evaluate(() => !!document.getElementById('blocks5-bsod'));

function check(good, text) {
	if (good) console.log('  . ' + text);
	else h.note('not so: ' + text);
}

const escape = page => h.key(page, 'Escape', { wait: 900 });

// Whether the message saying how to get the fullscreen back is up.
const hinted = async page => (await h.dump(page)).toasts.includes('$WEB_FULLSCREEN_LEFT');

async function fullscreen(page) {
	if (await isFull(page)) return;
	await h.key(page, 'Alt+Enter', { wait: 900 });
	if (!await isFull(page)) h.note('Alt+Enter did not take the fullscreen');
}

// The pad's Esc, as touch_controls.js sends it.
async function padEscape(page) {
	await page.evaluate(() => {
		for (const type of ['keydown', 'keyup']) {
			document.dispatchEvent(new KeyboardEvent(type, {
				key: 'Escape', code: 'Escape', keyCode: 27, which: 27, bubbles: true, cancelable: true }));
		}
	});
	await page.waitForTimeout(900);
}

// A page whose browser keeps Escape to itself. With 'refuses' it knows the
// fullscreen request's keyboardLock option and turns the request down for it.
async function withoutLock(browser, refuses) {
	const page = await (await browser.newContext({ viewport: { width: 800, height: 640 } })).newPage();
	await page.addInitScript(refuses => {
		Object.defineProperty(navigator, 'keyboard', { value: undefined });
		const real = Element.prototype.requestFullscreen;
		Element.prototype.requestFullscreen = function (options) {
			return refuses && options && options.keyboardLock === 'browser'
				? Promise.reject(new DOMException('no lock here', 'NotSupportedError'))
				: real.call(this);
		};
	}, refuses);
	await h.boot(page);
	await h.start(page);
	return page;
}

// Click the title screen and stop short of the CRT offer, which start() closes.
async function toCrtOffer(page) {
	await page.waitForTimeout(300);
	await page.mouse.click(400, 320);
	await page.waitForTimeout(700);
	check(await isFull(page), 'the first click takes the fullscreen');
	await escape(page);
	check(!await isFull(page), 'the loading screen: Escape leaves it');
	check(await hinted(page), 'and the way back is named');
	await h.waitFor(page, d => d.state === 'GS_Menu' && h.shown(d, 'Menu.CrtPane') && d.crossfade < 0,
	                'the CRT offer', 90000);
	await fullscreen(page);
	await escape(page);
	check(!await isFull(page) && h.shown(await h.dump(page), 'Menu.CrtPane'),
	      'the CRT offer: Escape leaves the fullscreen and the question stands');
	await h.clickPath(page, 'Menu.CrtPane.Crt.NoThanks');
}

// The message on the way back, by every way out but Escape.
async function wayBack(page) {
	await fullscreen(page);
	check(!await hinted(page), 'the way back: not named while fullscreen');
	await h.key(page, 'Alt+Enter', { wait: 900 });
	check(!await isFull(page) && await hinted(page), 'the way back: named after Alt+Enter');
	await fullscreen(page);
	check(!await hinted(page), 'the way back: taken down once fullscreen again');
	await page.evaluate(() => document.exitFullscreen());
	await page.waitForTimeout(900);
	check(await hinted(page), 'the way back: named where the browser leaves by itself');
	await h.waitFor(page, d => !d.toasts.length, 'the message to go', 15000);

	// The pad has a button for it.
	await fullscreen(page);
	await page.evaluate(() => { b5pad.show(true); return document.exitFullscreen(); });
	await page.waitForTimeout(900);
	check(!await isFull(page) && !await hinted(page), 'the way back: not named beside the pad');
	await page.evaluate(() => b5pad.show(false));
	await page.waitForTimeout(900);
	check(!await hinted(page), 'the way back: nor once the pad has gone');
}

// A click and an Escape on the boot screen, with the wasm held back, so the
// game was not up to see either.
async function onBootScreen(browser) {
	const page = await (await browser.newContext({ viewport: { width: 800, height: 640 } })).newPage();
	let release;
	const held = new Promise(r => { release = r; });
	await page.route('**/*.wasm', async route => { await held; await route.continue(); });
	const booted = h.boot(page);
	await page.waitForSelector('canvas', { state: 'attached' });
	await page.waitForTimeout(500);
	await page.mouse.click(400, 320);
	await page.waitForTimeout(700);
	check(await isFull(page), 'the boot screen: a click takes the fullscreen');
	await escape(page);
	check(!await isFull(page), 'the boot screen: Escape leaves it');
	release();
	await booted;
	check(await hinted(page), 'the boot screen: the way back is named once the game is up');
	await page.context().close();
}

async function toEditor(page) {
	await h.clickPath(page, 'Menu.LevelEditor');
	await h.waitFor(page, d => d.state === 'GS_LevelEditor' && d.crossfade < 0, 'the level editor', 90000);
	await fullscreen(page);
}

(async () => {
	const { browser, page } = await h.launch();
	const menuOpen = async (p, name) => h.shown(await h.dump(p), name + '.MenuPane');

	console.log('Escape is the page\'s:');
	await toCrtOffer(page);

	await fullscreen(page);
	await escape(page);
	check(!await isFull(page) && !await hasQuit(page), 'the main menu: Escape leaves the fullscreen and does not quit');
	await wayBack(page);

	await fullscreen(page);
	await h.clickPath(page, 'Menu.StartGame');
	await h.waitFor(page, d => d.state === 'GS_SelectLevel' && d.crossfade < 0, 'the level selection', 90000);
	await escape(page);
	check(!await isFull(page) && (await h.dump(page)).state === 'GS_SelectLevel', 'the level selection: the first leaves the fullscreen');
	await escape(page);
	await h.waitFor(page, d => d.state === 'GS_Menu' && d.crossfade < 0, 'the menu again', 30000);

	await toEditor(page);
	await padEscape(page);
	check(await isFull(page) && await menuOpen(page, 'LevelEditor'), 'the pad\'s Esc opens the editor\'s menu');
	await padEscape(page);
	check(await isFull(page) && !await menuOpen(page, 'LevelEditor'), 'and closes it, the fullscreen kept');

	// F5 plays the editor's level, which is the game with its own menu.
	for (const name of ['LevelEditor', 'Game']) {
		if (name === 'Game') {
			await h.key(page, 'F5');
			await h.waitFor(page, d => d.state === 'GS_Game' && d.crossfade < 0, 'the game', 90000);
			await fullscreen(page);
		}
		await escape(page);
		check(await isFull(page) && await menuOpen(page, name), name + ': the first opens the menu');
		await escape(page);
		check(!await isFull(page) && await menuOpen(page, name) && await hinted(page),
		      name + ': the second leaves the fullscreen and names the way back');
		await escape(page);
		check(!await menuOpen(page, name), name + ': the third closes the menu');
	}

	for (const refuses of [false, true]) {
		console.log(refuses ? 'The browser refuses the option:' : 'Escape is the browser\'s:');
		const other = await withoutLock(browser, refuses);
		check(await isFull(other), 'the first click takes the fullscreen');
		await escape(other);
		check(!await isFull(other) && !await hasQuit(other), 'the main menu: Escape leaves the fullscreen and does not quit');
		check(await hinted(other), 'and the way back is named');
		await toEditor(other);
		await escape(other);
		check(!await isFull(other) && !await menuOpen(other, 'LevelEditor'), 'the editor: Escape only leaves the fullscreen');
		await escape(other);
		check(await menuOpen(other, 'LevelEditor'), 'the editor: the next opens the menu');
	}

	await onBootScreen(browser);

	await h.finish(browser);
})().catch(e => { console.error(e); process.exit(1); });
