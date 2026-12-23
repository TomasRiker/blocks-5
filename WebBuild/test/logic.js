// logic.js - does the browser build run its levels like 1.1.2, to the tick?
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node logic.js [level ...]
//
// The levels and what 1.1.2 did in them are the native test's, whose README.md
// says what they are there for: LinuxBuild/test/logic. Another compiler with
// another standard library is reason enough to ask the same of this build.

const h = require('./harness');
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const DIR = path.join(__dirname, '../../LinuxBuild/test/logic');
const read = name => fs.readFileSync(path.join(DIR, name), 'latin1');

(async () => {
	const { browser, page } = await h.launch();
	await h.start(page);
	await h.expectState(page, 'GS_Menu');

	const all = fs.readdirSync(DIR).filter(f => f.endsWith('.txt')).map(f => path.basename(f, '.txt'));
	for (const level of process.argv.length > 2 ? process.argv.slice(2) : all) {
		const record = read(level + '.txt');
		const ticks = parseInt(record.trimEnd().split('\n').pop(), 10);
		const played = await page.evaluate(({ xml, keys, ticks }) => {
			Module.b5_level = xml;
			Module.b5_keys = keys;
			Module._blocks5_testLogic(ticks);
			return Module.b5_logic;
		}, { xml: read(level + '.xml'), keys: fs.existsSync(path.join(DIR, level + '.keys')) ? read(level + '.keys') : '', ticks });
		if (played === record) { console.log('  . ' + level + ': ' + ticks + ' ticks as in 1.1.2'); continue; }
		const out = path.join(process.env.B5_SHOTS || '/tmp', 'logic-' + level + '.txt');
		fs.writeFileSync(out, played, 'latin1');
		h.note(level + ': ' + execFileSync('python3', [path.join(DIR, 'differ.py'), path.join(DIR, level + '.txt'), out]).toString().trimEnd());
	}

	await h.finish(browser);
})().catch(e => { console.log('FAILED: ' + e.message); process.exit(1); });
