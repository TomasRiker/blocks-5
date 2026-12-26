// report.js - the window the game gives up with (fatalerror.h), by
// ?simulateerror=1 and by ?simulatecrash=1, a real crash five seconds after the
// start: it speaks the player's language, holds the mail with the log, takes
// what is typed, and copies the text.
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node report.js

const h = require('./harness');

const CASES = [
	['error-en', 'en-US', '?simulateerror=1', { width: 800, height: 640 },
	 ['Blocks 5 doesn\'t work correctly', 'This is no real error', 'Subject:', 'Blocks 5 v'], ['Hi David,', 'FATAL: This is no real error']],
	['error-de', 'de-DE', '?simulateerror=1', { width: 390, height: 750 },
	 ['Blocks 5 funktioniert nicht richtig', 'Das ist kein echter Fehler', 'Betreff:', 'Blocks 5 v'], ['Hallo David,', 'FATAL: This is no real error']],
	['crash', 'en-US', '?simulatecrash=1&nosplash=1', { width: 800, height: 640 },
	 ['Blocks 5 doesn\'t work correctly', 'ran into an error'], ['Hi David,', 'FATAL: the game has crashed', 'unreachable']],
];

(async () => {
	const { browser } = await h.launch({ boot: false });
	for (const [name, locale, query, viewport, onPage, inMail] of CASES) {
		const check = (good, text) => { if (good) console.log('  . ' + name + ': ' + text); else h.note(name + ', not so: ' + text); };
		const context = await browser.newContext({ locale, viewport, permissions: ['clipboard-read', 'clipboard-write'] });
		const page = await context.newPage();
		await h.open(page, query);
		const box = await page.waitForSelector('#blocks5-fatal', { timeout: 90000 }).catch(() => null);
		check(box, 'the window comes up');
		if (!box) continue;

		const said = await box.innerText();
		check(onPage.every(t => said.includes(t)), 'it says ' + JSON.stringify(onPage));
		const text = page.locator('#blocks5-fatal textarea');
		const mail = await text.inputValue();
		check(inMail.every(t => mail.includes(t)) && mail.includes('Mozilla/') && mail.includes('// Installed game version'),
		      'the mail has its greeting, the browser and the log');

		// The game's key handlers are still on the document and cancel what
		// they are shown.
		await text.evaluate(e => { e.focus(); e.setSelectionRange(0, 0); });
		await page.keyboard.type('Typed. ');
		await page.keyboard.press('Backspace');
		check((await text.inputValue()).startsWith('Typed.' + mail.slice(0, 2)), 'typing and Backspace work in the text');

		// The address, the subject and the text, in this order.
		const link = new URL(await page.locator('#blocks5-fatal a').getAttribute('href'));
		const copied = [];
		for (let i = 0; i < 3; i++) {
			await page.locator('#blocks5-fatal button').nth(i).click();
			copied.push(await page.evaluate(() => navigator.clipboard.readText()));
		}
		check(copied[0] === link.pathname && copied[1] === link.searchParams.get('subject') && copied[2] === await text.inputValue(),
		      'the buttons copy the address, the subject and the text');

		check(link.protocol === 'mailto:' && /^Blocks 5 v/.test(link.searchParams.get('subject')) && link.searchParams.get('body').length > 9,
		      'the link opens a mail with the subject and a line in it');

		const inside = await page.evaluate(() => {
			const b = document.getElementById('blocks5-fatal');
			return b.scrollWidth <= b.clientWidth && b.querySelector('a').getBoundingClientRect().right <= innerWidth;
		});
		check(inside, 'nothing is wider than the page');
		await page.waitForTimeout(500);
		check(await page.locator('#blocks5-fatal').count() === 1, 'there is one window only');
		await h.shot(page, 'report-' + name);
		await context.close();
	}
	process.exit(await h.finish(browser));
})().catch(e => { console.error(e); process.exit(1); });
