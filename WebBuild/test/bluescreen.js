// bluescreen.js - the screen the Quit button brings up in the browser: its text
// fits any window, and only a reload gets the game back.
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node bluescreen.js

const h = require('./harness');

const SIZES = [[1280, 800], [1280, 600], [1920, 1080], [2560, 1300], [844, 390], [667, 320], [390, 750], [320, 480]];

function check(good, text) {
	if (good) console.log('  . ' + text);
	else h.note('not so: ' + text);
}

const isUp = page => page.evaluate(() => !!document.getElementById('blocks5-bsod'));

(async () => {
	const { browser, page } = await h.launch();
	await h.start(page);
	await page.evaluate(() => document.fullscreenElement && document.exitFullscreen());
	await page.waitForTimeout(500);
	await h.key(page, 'Escape', { wait: 500 });
	await page.waitForSelector('#blocks5-bsod', { timeout: 10000 });

	for (const [width, height] of SIZES) {
		await page.setViewportSize({ width, height });
		await page.waitForTimeout(200);
		const m = await page.evaluate(() => {
			const box = document.getElementById('blocks5-bsod').firstChild;
			const r = box.getBoundingClientRect();
			return { fits: r.top >= 0 && r.left >= 0 && r.bottom <= innerHeight && r.right <= innerWidth &&
			               box.scrollWidth <= box.clientWidth,
			         font: box.style.fontSize };
		});
		check(m.fits, width + 'x' + height + ': the text fits, at ' + m.font);
		await h.shot(page, 'bluescreen-' + width + 'x' + height);
	}

	check(await page.evaluate(() => getComputedStyle(document.elementFromPoint(9, 9)).cursor) === 'default',
	      'the pointer shows');

	await page.evaluate(() => { window.b5_samePage = true; });
	await page.mouse.click(100, 100);
	await page.keyboard.press('Space');
	await page.waitForTimeout(1000);
	check(await isUp(page) && await page.evaluate(() => window.b5_samePage), 'a click and a key leave it up');

	// A synthetic key reloads nothing, so what is asked is whether the page
	// leaves F5 to the browser.
	check(await page.evaluate(() => document.body.dispatchEvent(new KeyboardEvent('keydown', {
		key: 'F5', code: 'F5', keyCode: 116, which: 116, bubbles: true, cancelable: true }))),
	      'F5 is left to the browser');

	await h.finish(browser);
})().catch(e => { console.error(e); process.exit(1); });
