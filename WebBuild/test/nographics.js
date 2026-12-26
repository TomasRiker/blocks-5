// nographics.js - a browser the game cannot draw in: the page says what is
// wrong and what may help.
//
//   cd WebBuild && ./build.sh hooks && cd test
//   NODE_PATH=/opt/node22/lib/node_modules node nographics.js

const h = require('./harness');

function noWebGL() {
	const real = HTMLCanvasElement.prototype.getContext;
	HTMLCanvasElement.prototype.getContext = function (type) {
		return /webgl/.test(type) ? null : real.apply(this, arguments);
	};
}

// The shader that holds this text reaches the compiler as one that is wrong,
// so that the refusal and its message are the browser's own.
function refuseShader(text) {
	const real = WebGLRenderingContext.prototype.shaderSource;
	WebGLRenderingContext.prototype.shaderSource = function (shader, source) {
		real.call(this, shader, source.includes(text) ? 'void main() { gl_FragColor = broken; }' : source);
	};
}

const CASES = [
	['no-webgl', noWebGL, '', 'draws with WebGL, which this browser does not have'],
	['night-vision', refuseShader, 'u_grain', 'The night vision\'s shader program could not be built'],
	['weather', refuseShader, 'u_shade8', 'The weather\'s shader program could not be built'],
	['renderer', refuseShader, 'texture2D(u_texture, v_uv0.xy) * v_color', 'The renderer\'s shader program could not be built'],
];

(async () => {
	const { browser } = await h.launch({ boot: false });
	for (const [name, fault, argument, text] of CASES) {
		const page = await browser.newPage({ viewport: { width: 800, height: 640 } });
		page.on('pageerror', e => h.note(name + ': ' + e.message));
		await page.addInitScript(fault, argument);
		await h.open(page);
		const box = await page.waitForSelector('#blocks5-fatal', { timeout: 60000 }).catch(() => null);
		const said = box ? await box.innerText() : '';
		if (said.includes(text) && said.includes('hardware acceleration')) console.log('  . ' + name + ': the page says so');
		else h.note(name + ': the page says "' + said + '"');
		await page.waitForTimeout(500);
		await h.shot(page, 'nographics-' + name);
		await page.close();
	}
	process.exit(await h.finish(browser));
})().catch(e => { console.error(e); process.exit(1); });
