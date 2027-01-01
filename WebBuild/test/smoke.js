// smoke.js - one round through the GUI, touching everything that is new in
// this version: the Manager, the options dialog with its key bindings, and the
// order in which Escape closes the panes.
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node smoke.js

const h = require('./harness');
const fs = require('fs');
const os = require('os');
const path = require('path');
const zlib = require('zlib');

(async () => {
	const { browser, page } = await h.launch();

	await h.start(page);
	await h.expectState(page, 'GS_Menu');
	await h.shot(page, 'smoke-1-menu');

	// The click that started the game was the first gesture, and on a desktop
	// too it takes the page fullscreen - on the root element, so that the pad
	// beside the canvas stays painted where it is shown.
	const fsTag = await page.evaluate(() =>
		document.fullscreenElement ? document.fullscreenElement.tagName : null);
	if (fsTag !== 'HTML') h.note('the first click did not take the page fullscreen (' + fsTag + ')');

	// The version alone in the corner, as a label: the browser has no update
	// check, so the button that offers one stays hidden (GS_Menu::onEnter).
	const menu = await h.dump(page);
	const versionLabel = h.find(menu, 'Menu.Version');
	const versionButton = h.find(menu, 'Menu.VersionButton');
	if (!versionLabel.shown || versionButton.shown) {
		h.note('the version label is ' + (versionLabel.shown ? '' : 'not ') + 'shown, the button ' +
		       (versionButton.shown ? '' : 'not ') + 'shown');
	} else if (!(versionLabel.text[0] > 0)) {
		h.note('the version label is empty');
	} else {
		console.log('  . the version stands in the corner as a label, with no button');
	}

	// The commit the build was made from stands behind the version, and a click
	// on the text opens it. Only the address is looked at: nothing here needs
	// GitHub. Which commit is not compared, as a build is not stale for a
	// commit made after it.
	await page.evaluate(() => {
		window.b5_open = window.open;
		window.open = url => { window.b5_opened = url; return null; };
	});
	await h.clickPath(page, 'Menu.Commit');
	const opened = await page.waitForFunction(() => window.b5_opened, null, { timeout: 10000 })
		.then(x => x.jsonValue()).catch(() => 'nothing');
	await page.evaluate(() => { window.open = window.b5_open; });
	const commit = /^[\d.]+ \(([0-9a-f]{7})\)$/.exec(versionLabel.drawnText);
	const link = /^https:\/\/github\.com\/TomasRiker\/blocks-5\/commit\/([0-9a-f]{40})$/.exec(opened);
	if (commit && link && link[1].startsWith(commit[1])) {
		console.log('  . a click on the version opens its commit on GitHub');
	} else {
		h.note('a click on "' + versionLabel.drawnText + '" opened ' + opened + ', not its commit on GitHub');
	}

	// --- options: open, close again -------------------------------------------
	await h.clickPath(page, 'Menu.Options');
	await h.expectShown(page, 'OptionsPane.Options');
	await h.shot(page, 'smoke-2-options');

	// Without a selection in the list the three buttons that act on one are
	// disabled; Reset all needs none.
	const opts = await h.dump(page);
	for (const name of ['OptionsPane.Options.PrimaryKey', 'OptionsPane.Options.SecondaryKey',
	                    'OptionsPane.Options.ResetSelected']) {
		const el = h.find(opts, name);
		if (el.active) h.note(name + ' is enabled without a selection, and should not be');
	}

	// Escape belongs to the dialog, not to the menu underneath - otherwise it
	// quits the game instead of closing the dialog.
	await h.key(page, 'Escape');
	await h.expectShown(page, 'OptionsPane.Options', false);
	await h.expectState(page, 'GS_Menu');

	// --- Manager: step through the five kinds ---------------------------------
	await h.clickPath(page, 'Menu.Manager');
	await h.expectShown(page, 'Menu.ManagerPane.Manager');
	for (const kind of ['KindLevel', 'KindCampaign', 'KindMusic', 'KindSkin', 'KindProgress']) {
		await h.clickPath(page, 'Menu.ManagerPane.Manager.' + kind);
	}
	await h.shot(page, 'smoke-3-manager');

	// On a fresh profile everything in these lists is shipped - and shipped
	// means: export yes, delete no. That is exactly the rule from
	// Transfer::isBuiltIn(), and from outside the only sign of it is a button
	// staying grey.
	for (const kind of ['KindLevel', 'KindCampaign', 'KindSkin']) {
		await h.clickPath(page, 'Menu.ManagerPane.Manager.' + kind);
		const mgr = await h.dump(page);
		if (h.find(mgr, 'Menu.ManagerPane.Manager.Delete').active) {
			h.note(kind + ': Delete is enabled although the list holds nothing but shipped files');
		}
		if (!h.find(mgr, 'Menu.ManagerPane.Manager.Export').active) {
			h.note(kind + ': Export is greyed out although something is selected');
		}
	}

	// The game ships no music of its own: the list is empty and both buttons
	// stay grey.
	await h.clickPath(page, 'Menu.ManagerPane.Manager.KindMusic');
	const music = await h.dump(page);
	for (const name of ['Menu.ManagerPane.Manager.Export', 'Menu.ManagerPane.Manager.Delete']) {
		if (h.find(music, name).active) h.note(name + ' is enabled although the list is empty');
	}

	// Escape closes the Manager and not the game.
	await h.key(page, 'Escape');
	await h.expectShown(page, 'Menu.ManagerPane.Manager', false);
	await h.expectState(page, 'GS_Menu');
	await h.shot(page, 'smoke-4-back');

	// A tab in the background must be silent. The game cannot see to that
	// itself: without requestAnimationFrame no logic tick runs, so the
	// SDL_WINDOWEVENT Emscripten's SDL posts for a hidden page waits unread
	// until the tab comes back. The page therefore suspends the AudioContext -
	// without it the music falls silent on its own once its queue runs dry,
	// but a continuous sound like the laser would keep going.
	//
	// Headless Chromium has no real tab visibility; bringToFront leaves
	// document.hidden at false. What is dispatched is therefore exactly the
	// event the browser sends when switching away.
	const setHidden = (value) => page.evaluate((v) => {
		Object.defineProperty(document, 'hidden', { configurable: true, get: () => v });
		Object.defineProperty(document, 'visibilityState',
		                      { configurable: true, get: () => (v ? 'hidden' : 'visible') });
		document.dispatchEvent(new Event('visibilitychange'));
	}, value);
	const audioState = () => page.evaluate(() => {
		try {
			const c = AL.currentCtx && AL.currentCtx.audioCtx;
			return c ? c.state : '(no context)';
		} catch (e) { return '(not reachable)'; }
	});

	const before = await audioState();
	if (before !== 'running') {
		h.note('before the test the AudioContext is "' + before + '", expected "running"');
	} else {
		await setHidden(true);
		await page.waitForTimeout(800);
		const hidden = await audioState();
		if (hidden !== 'suspended') h.note('hidden tab: AudioContext "' + hidden + '", expected "suspended"');

		await setHidden(false);
		await page.waitForTimeout(800);
		const shown = await audioState();
		if (shown !== 'running') h.note('visible tab: AudioContext "' + shown + '", expected "running"');
	}

	// And the Engine itself must notice the focus change - in the browser SDL
	// reports it as SDL_WINDOWEVENT instead of SDL_ACTIVEEVENT, and without the
	// matching branch the game would keep running in the background instead of
	// pausing as it does everywhere else. Both routes there are checked.
	const appActive = async () => (await h.dump(page)).appActive;
	for (const [name, away, back] of [
		['blur/focus', () => window.dispatchEvent(new Event('blur')),
		               () => window.dispatchEvent(new Event('focus'))],
		['visibilitychange',
		 () => { Object.defineProperty(document, 'hidden', { configurable: true, get: () => true });
		         document.dispatchEvent(new Event('visibilitychange')); },
		 () => { Object.defineProperty(document, 'hidden', { configurable: true, get: () => false });
		         document.dispatchEvent(new Event('visibilitychange')); }],
	]) {
		await page.evaluate(away);
		await page.waitForTimeout(1200);
		if (await appActive()) h.note(name + ': the Engine still believes it is active');
		await page.evaluate(back);
		await page.waitForTimeout(1200);
		if (!(await appActive())) h.note(name + ': the Engine does not come back');
	}
	await h.expectState(page, 'GS_Menu');

	// --- screenshot -----------------------------------------------------------
	// F11 has no directory here to write to; the picture lands in the player's
	// downloads. The whole path is checked: that the browser gets a download at
	// all, and that it holds a PNG produced by the game's own encoder
	// (src/img_save.cpp).
	const download = new Promise(res => page.once('download', d => res(d)));
	await h.key(page, 'F11');
	const shot = await Promise.race([download,
	                                 new Promise(r => setTimeout(() => r(null), 8000))]);
	if (!shot) {
		h.note('F11 triggered no download');
	} else {
		const file = path.join(os.tmpdir(), 'blocks5-webshot.png');
		await shot.saveAs(file);
		const png = fs.readFileSync(file);
		if (!/^blocks5_.*\.png$/.test(shot.suggestedFilename())) {
			h.note('the screenshot is called "' + shot.suggestedFilename() + '"');
		}
		// Signature, IHDR and an IDAT that unpacks to exactly (width*3+1)*height
		// bytes - that is what catches a truncated file; its size alone does not.
		if (png.slice(0, 8).toString('hex') !== '89504e470d0a1a0a') {
			h.note('the screenshot has no PNG signature');
		} else {
			const w = png.readUInt32BE(16), hgt = png.readUInt32BE(20);
			const type = png.slice(12, 16).toString();
			const idatLen = png.readUInt32BE(16 + 13 + 4);
			const idat = png.slice(16 + 13 + 12, 16 + 13 + 12 + idatLen);
			const raw = zlib.inflateSync(idat).length;
			if (type !== 'IHDR' || w !== 640 || hgt !== 480 || png[24] !== 8 || png[25] !== 2) {
				h.note('screenshot: ' + type + ' ' + w + 'x' + hgt +
				       ' bd=' + png[24] + ' ct=' + png[25]);
			} else if (raw !== (w * 3 + 1) * hgt) {
				h.note('screenshot: IDAT unpacks to ' + raw + ' instead of ' +
				       ((w * 3 + 1) * hgt) + ' bytes');
			} else {
				console.log('  . F11 downloaded a valid PNG (' +
				            png.length + ' bytes)');
			}
		}
	}

	process.exit(await h.finish(browser));
})().catch(async (e) => {
	console.log('FAILED: ' + e.message);
	process.exit(1);
});
