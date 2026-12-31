// layout.js - keys whose release the browser reports as another key than their
// press, and short taps in slow frames (InputTime::beforeSDLInit, input.md).
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node layout.js
//
// A keyCode says what a key means at that moment. The events sent here are what
// Chromium reports under X11 with the Neo layout, and Windows for the number pad.

const h = require('./harness');

const check = (good, text) => good ? console.log('  . ' + text) : h.note('not so: ' + text);

const SHIFT_L = ['ShiftLeft', 'Shift', 16, 1];
const SHIFT_L_NEO = ['ShiftLeft', 'CapsLock', 20, 1];
const SHIFT_R = ['ShiftRight', 'Shift', 16, 2];
const SHIFT_R_NEO = ['ShiftRight', 'CapsLock', 20, 2];
const S_LEVEL_5 = ['KeyS', 'ArrowLeft', 37, 0];
const S_NEO = ['KeyS', 'i', 73, 0];
const PAD_4 = ['Numpad4', '4', 100, 3];
const PAD_4_SHIFT = ['Numpad4', 'ArrowLeft', 37, 3];

async function send(page, type, [code, key, keyCode, location], repeat) {
	await page.evaluate(a => document.dispatchEvent(new KeyboardEvent(a.type, {
		code: a.code, key: a.key, keyCode: a.keyCode, which: a.keyCode, location: a.location,
		repeat: a.repeat, bubbles: true, cancelable: true })),
		{ type, code, key, keyCode, location, repeat: !!repeat });
	await page.waitForTimeout(150);
}

const actions = async page => (await h.dump(page)).actionsDown;
const has = async (page, action) => (await actions(page)).includes(action);

// Pressed as one key, held with its repeats, let go of as another.
async function pressAndRelease(page, what, down, up, action, repeatsAs) {
	await send(page, 'keydown', down);
	const held = await has(page, action);
	if (repeatsAs) await send(page, 'keydown', repeatsAs, true);
	await send(page, 'keyup', up);
	const left = await actions(page);
	check(held && left.length === 0, what + ': held, then nothing is (' + held + ', ' + JSON.stringify(left) + ')');
}

// An empty field with Bob in the middle, the first of the single levels.
function level() {
	const W = 40, H = 25;
	const layer = tile => '<Layer>' + Array.from({ length: H }, (_, y) => '<Row>' +
		Array.from({ length: W }, (_, x) => tile(x, y)).join('') + '</Row>').join('') + '</Layer>';
	const skins = Array.from({ length: 11 }, (_, i) => 'skin' + i + '=""').join(' ');
	return '<?xml version="1.0" ?><Level title="!layout" ' + skins + ' width="40" height="25" numLayers="2" ' +
		'numDiamondsNeeded="0" electricityOn="1" nightVision="0" raining="0" clouds="0" snowing="0" thunderstorm="0" ' +
		'lightColorR="255" lightColorG="255" lightColorB="255" musicFilename="">' +
		layer(() => ' ') + layer((x, y) => x === 0 || y === 0 || x === W - 1 || y === H - 1 ? 'M' : ' ') +
		'<Object type="Player" x="20" y="12" character="0" active="1"/></Level>';
}

(async () => {
	const { browser, page } = await h.launch({ query: '?framedelay=100' });
	await h.start(page);
	await page.evaluate(xml => FS.writeFile('/blocks5_home/levels/layout.xml', xml), level());
	await h.clickPath(page, 'Menu.StartGame');
	await h.waitFor(page, d => d.state === 'GS_SelectLevel' && d.crossfade < 0, 'the level selection', 90000);
	await h.clickPath(page, 'SelectLevel.Campaigns');
	await h.key(page, 'End');
	await h.clickPath(page, 'SelectLevel.PlayLevel');
	await h.waitFor(page, d => d.state === 'GS_Game' && d.crossfade < 0, 'the level', 90000);

	console.log('Released as another key:');
	await pressAndRelease(page, 'Neo\'s left Shift', SHIFT_L, SHIFT_L_NEO, '$A_PLANT_BOMB');
	await pressAndRelease(page, 'Neo\'s right Shift', SHIFT_R, SHIFT_R_NEO, '$A_PLANT_BOMB');
	await pressAndRelease(page, 'an arrow on Neo\'s fourth layer', S_LEVEL_5, S_NEO, '$A_LEFT', S_NEO);
	await pressAndRelease(page, 'the number pad\'s 4 with Shift pressed after it', PAD_4, PAD_4_SHIFT, '$A_LEFT', PAD_4_SHIFT);
	await pressAndRelease(page, 'a key released as itself', SHIFT_L, SHIFT_L, '$A_PLANT_BOMB');

	// Each tap is shorter than a frame, which takes 100 ms and more here.
	console.log('Short taps in slow frames:');
	await page.waitForTimeout(1000);
	const from = (await h.dump(page)).player;
	for (let i = 0; i < 8; i++) {
		await page.keyboard.down('ArrowRight');
		await page.waitForTimeout(30);
		await page.keyboard.up('ArrowRight');
		await page.waitForTimeout(250);
	}
	await page.waitForTimeout(1000);
	const to = (await h.dump(page)).player;
	check(to[0] - from[0] === 8 && to[1] === from[1], '8 taps are 8 steps (' + from + ' to ' + to + ')');

	await h.finish(browser);
})().catch(e => { console.log('FAILED: ' + e.message); process.exit(1); });
