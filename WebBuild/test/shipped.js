// shipped.js - whether the files that get uploaded are a game: index.html
// comes up from a web server with nothing but what is in the Zip, and draws
// its menu.
//
//   node shipped.js DIRECTORY
//
// DIRECTORY is the unpacked Zip, or WebBuild/build. It is the build without the
// test hooks, which answers no questions, so F11 has to do: the browser is
// handed the game's own frame as a download, and that picture lands in
// $B5_SHOTS (default /tmp) as shipped.png.
const { chromium } = require('playwright');
const { spawn } = require('child_process');
const fs = require('fs');
const path = require('path');

const CHROME = process.env.PLAYWRIGHT_CHROMIUM || '/opt/pw-browsers/chromium';
const PORT = 8098;
const SHOT = path.join(process.env.B5_SHOTS || '/tmp', 'shipped.png');

(async () => {
	const directory = process.argv[2];
	if (!directory || !fs.existsSync(path.join(directory, 'index.html'))) {
		throw new Error('usage: node shipped.js DIRECTORY, with an index.html in it');
	}
	const server = spawn('python3', [path.join(__dirname, 'server.py'), String(PORT), directory], { stdio: 'ignore' });
	process.on('exit', () => server.kill());

	const browser = await chromium.launch({
		executablePath: CHROME,
		args: ['--use-gl=swiftshader', '--enable-unsafe-swiftshader', '--no-sandbox'],
	});
	const page = await browser.newPage({ viewport: { width: 800, height: 640 } });
	const problems = [];
	page.on('pageerror', e => problems.push(e.message));
	page.on('console', m => { if (m.type() === 'error') problems.push(m.text()); });
	page.on('response', r => { if (r.status() >= 400) problems.push(r.status() + ' for ' + r.url()); });

	for (let i = 0; ; i++) {
		try { await page.goto('http://127.0.0.1:' + PORT + '/'); break; }
		catch (e) { if (i === 20) throw e; await page.waitForTimeout(250); }
	}

	// The game waits for a click before its menu, for the sound's sake, and
	// takes F11 no earlier than there. The click after it has loaded is the one
	// that counts, so there is one before every try. A first start's CRT offer
	// lies over the menu then and does not mind a click beside its buttons.
	let picture = null;
	for (const end = Date.now() + 180000; !picture && Date.now() < end && !problems.length;) {
		await page.mouse.click(400, 630);
		const download = page.waitForEvent('download', { timeout: 5000 }).catch(() => null);
		await page.keyboard.press('F11', { delay: 60 });
		const file = await download;
		if (!file) continue;
		await file.saveAs(SHOT);
		// A black or an empty one takes a few kilobytes.
		if (fs.statSync(SHOT).size > 100000) picture = file.suggestedFilename();
	}
	if (!picture) problems.push('no picture of the menu');
	await browser.close();

	for (const p of problems) console.log('  ! ' + p);
	console.log(problems.length ? '### FAILED ###' : 'It draws its menu: ' + SHOT + ', ' + fs.statSync(SHOT).size + ' bytes');
	process.exit(problems.length ? 1 : 0);
})().catch(e => { console.error('FAILED: ' + e.message); process.exit(1); });
