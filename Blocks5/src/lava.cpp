#include "pch.h"
#include "lava.h"
#include "engine.h"
#include "particlesystem.h"
#include "texture.h"

// The flow scrolls one texel a tick and never stops, so scrollOffset reduces
// the offset to whole periods and it stays small in float. Twice the baked
// texture and not once, because the front pass halves the whole coordinate.
const int SCROLL_PERIOD = 2 * Lava::BAKE_SIZE;

// The seconds between two eruptions, and between two small fires, that a level
// full of lava comes down to. With LAVA_HALF cells of it they come half as
// often, and with fewer more rarely still.
static const float ERUPTION_SECONDS = 4.0f;
static const float FLAMES_SECONDS = 2.0f;
static const float LAVA_HALF = 60.0f;

// The ticks between two wisps of steam from one cell, on average
static const float STEAM_TICKS = 120.0f;

// An eruption in ticks: the lava swells, throws drops, and burns out
static const int SWELL_TICKS = 26;
static const int JET_TICKS = 16;
static const int BURN_OUT_TICKS = 34;

// How far the flow carries a drop along at most, how far it lands to any side
// without it, and how high it flies, all in pixels
static const float DROP_REACH = 44.0f;
static const float DROP_SPREAD = 14.0f;
static const float DROP_HEIGHT = 48.0f;
static const float DROP_GRAVITY = 0.1f;
static const int DROP_BEADS = 4;

// The corners of a cell, in the order of a quad's
static const Vec2i CORNERS[4] = {Vec2i(0, 0), Vec2i(1, 0), Vec2i(1, 1), Vec2i(0, 1)};

namespace
{
	// sin^2 across n texels: 1 in the middle, 0 at both edges.
	float window(int i, int n)
	{
		const float s = sinf(3.14159265f * (static_cast<float>(i) + 0.5f) / static_cast<float>(n));
		return s * s;
	}
}

Texture* Lava::bake(Texture* p_sprites,
					const Vec2i& origin,
					uint seed)
{
	// A 16x16 picture repeated tile after tile shows as a grid of the same
	// bright spots. The bake scatters it instead: patches of the picture at
	// random offsets, turned and flipped at random, overlapping softly, then
	// each channel mapped back onto the picture's own values, so the skin's
	// palette and contrast survive. Patches wrap at BAKE_SIZE, so the result
	// tiles without a seam. A fixed seed: the same lava every run.
	// A patch every N / CELLS texels, moved by up to JITTER either way:
	// any less and the bright spots line up on the patch grid; P is enough
	// overlap that no texel is left uncovered.
	const int n = 16, N = BAKE_SIZE, P = 26, CELLS = 11, JITTER = 6;

	// Seamless first: blended with itself moved by half, the copy weighted
	// towards the edges where the original's seams are.
	float source[n][n][3], picture[n][n][3];
	for(int y = 0; y < n; y++)
		for(int x = 0; x < n; x++)
		{
			const Vec4f p = p_sprites->getPixel(origin + Vec2i(x, y));
			source[y][x][0] = p.r; source[y][x][1] = p.g; source[y][x][2] = p.b;
		}
	for(int y = 0; y < n; y++)
		for(int x = 0; x < n; x++)
		{
			const float w = window(x, n) * window(y, n);
			for(int c = 0; c < 3; c++)
				picture[y][x][c] = w * source[y][x][c] + (1.0f - w) * source[(y + n / 2) % n][(x + n / 2) % n][c];
		}

	std::vector<float> sum(N * N * 3, 0.0f), weight(N * N, 0.0f);
	uint state = seed;
	auto next = [&state](int k) { state = state * 1664525u + 1013904223u; return static_cast<int>((state >> 16) % static_cast<uint>(k)); };
	for(int cy = 0; cy < CELLS; cy++)
		for(int cx = 0; cx < CELLS; cx++)
		{
			const int px = cx * N / CELLS + next(2 * JITTER + 1) - JITTER, py = cy * N / CELLS + next(2 * JITTER + 1) - JITTER;
			const int ox = next(n), oy = next(n), turn = next(8);
			for(int i = 0; i < P; i++)
				for(int j = 0; j < P; j++)
				{
					// (i, j) in the patch back to (y, x) in the picture:
					// undo the flip, then the quarter turns.
					int y = i, x = (turn & 4) ? P - 1 - j : j;
					for(int r = 0; r < (turn & 3); r++) { const int t = y; y = x; x = P - 1 - t; }
					const float* p_texel = picture[(y + oy) % n][(x + ox) % n];
					const int at = ((py + i + N) % N) * N + (px + j + N) % N;
					const float w = window(i, P) * window(j, P);
					for(int c = 0; c < 3; c++) sum[at * 3 + c] += w * p_texel[c];
					weight[at] += w;
				}
		}

	// Each channel by rank onto the source's sorted values.
	std::vector<uchar> pixels(N * N * 4, 255);
	std::vector<int> order(N * N);
	for(int c = 0; c < 3; c++)
	{
		float values[n * n];
		for(int k = 0; k < n * n; k++) values[k] = source[k / n][k % n][c];
		std::sort(values, values + n * n);
		for(int k = 0; k < N * N; k++) order[k] = k;
		std::sort(order.begin(), order.end(), [&](int a, int b) { return sum[a * 3 + c] * weight[b] < sum[b * 3 + c] * weight[a]; });
		for(int rank = 0; rank < N * N; rank++)
		{
			const float at = static_cast<float>(rank) * static_cast<float>(n * n - 1) / static_cast<float>(N * N - 1);
			const int low = static_cast<int>(at);
			const int high = min(low + 1, n * n - 1);
			const float v = values[low] + (values[high] - values[low]) * (at - static_cast<float>(low));
			pixels[order[rank] * 4 + c] = static_cast<uchar>(v * 255.0f + 0.5f);
		}
	}

	return Texture::createFromPixels(Vec2i(N, N), &pixels[0], "lava", Texture::WM_WRAP);
}

Lava::Lava(Level& level,
		   const Vec2i& position,
		   int dir) : Object(level, 401)
{
	renderLayers = RL_LAVA_EDGE | RL_LAVA_BACK | RL_LAVA_FRONT | RL_EDITOR | RL_LIGHT;
	warpTo(position);
	flags = OF_FIXED | OF_DONT_FALL | OF_NO_SHADOW;
	this->dir = wrapIndex(dir, 20);
	anim = 0;
	activity = AC_NONE;
	activityTicks = 0;
	activityLength = 0;
	activitySpot = Vec2f(0.0f, 0.0f);
	hotColor = Vec4f(1.0f);
	bodyColor = Vec4f(1.0f);
	for(int k = 0; k < 4; k++) mix[k] = Vec4f(0.0f);
	level.countLava(1);
}

Lava::~Lava()
{
	level.countLava(-1);
}

int Lava::getSecondDir(float* p_shareOut) const
{
	// The five shapes are straight, a bend to the left, one to the right, and
	// the two shears. The second direction is a quarter or a half turn from the
	// first, and it holds on one side of the cell: top, right, bottom, left.
	static const int TURN[5] = {0, 3, 1, 2, 2};
	static const int SIDE[5] = {0, 0, 0, 1, 3};
	const int shape = dir / 4;
	const int side = (dir + SIDE[shape]) % 4;
	for(int k = 0; k < 4; k++) p_shareOut[k] = k == side || k == (side + 1) % 4 ? 1.0f : 0.0f;
	return (dir + TURN[shape]) % 4;
}

// The flow at a spot of the cell, which is given from 0 to 1. Its length is 1,
// or less where two directions mix.
Vec2f Lava::getFlow(const Vec2f& where) const
{
	float share[4];
	const Vec2f first = static_cast<Vec2f>(numberToDir(dir));
	const Vec2f second = static_cast<Vec2f>(numberToDir(getSecondDir(share)));
	const float s = (1.0f - where.y) * ((1.0f - where.x) * share[0] + where.x * share[1]) +
					where.y * ((1.0f - where.x) * share[3] + where.x * share[2]);
	return (1.0f - s) * first + s * second;
}

void Lava::mixFlows(Level& level)
{
	// Each corner gets the mean of what the cells around it want there, so that
	// they agree about it.
	const int width = Level::WIDTH + 1;
	std::vector<Vec4f> sums(width * (Level::HEIGHT + 1), Vec4f(0.0f));
	std::vector<Lava*> lavas;
	for(int cell = 0; cell < Level::WIDTH * Level::HEIGHT; cell++)
	{
		const Vec2i where(cell % Level::WIDTH, cell / Level::WIDTH);
		Lava* p_lava = 0;
		const std::vector<Object*>& objectsHere = level.getAllObjectsAt(where);
		for(std::vector<Object*>::const_iterator i = objectsHere.begin(); i != objectsHere.end(); ++i)
		{
			if(!((*i)->getRenderLayers() & RL_LAVA_BACK)) continue;

			// Of several in one cell, which the editor allows, only the last
			// one draws, as they would add up.
			p_lava = static_cast<Lava*>(*i);
			for(int k = 0; k < 4; k++) p_lava->mix[k] = Vec4f(0.0f);
		}
		if(!p_lava) continue;

		lavas.push_back(p_lava);
		float share[4];
		const int second = p_lava->getSecondDir(share);
		for(int k = 0; k < 4; k++)
		{
			const Vec2i corner = where + CORNERS[k];
			Vec4f& sum = sums[corner.y * width + corner.x];
			sum[p_lava->dir % 4] += 1.0f - share[k];
			sum[second] += share[k];
		}
	}

	for(std::vector<Lava*>::const_iterator i = lavas.begin(); i != lavas.end(); ++i)
	{
		for(int k = 0; k < 4; k++)
		{
			const Vec2i corner = (*i)->position + CORNERS[k];
			const Vec4f& sum = sums[corner.y * width + corner.x];
			(*i)->mix[k] = sum / (sum[0] + sum[1] + sum[2] + sum[3]);
		}
	}
}

void Lava::onRender(RenderLayer layer,
					const Vec4f& color)
{
	if(layer == RL_LAVA_EDGE)
	{
		Engine& engine = Engine::inst();

		uint tl = level.getAIFlags(position + Vec2i(-1, -1)) & 4;
		uint t = level.getAIFlags(position + Vec2i(0, -1)) & 4;
		uint tr = level.getAIFlags(position + Vec2i(1, -1)) & 4;
		uint l = level.getAIFlags(position + Vec2i(-1, 0)) & 4;
		uint r = level.getAIFlags(position + Vec2i(1, 0)) & 4;
		uint bl = level.getAIFlags(position + Vec2i(-1, 1)) & 4;
		uint b = level.getAIFlags(position + Vec2i(0, 1)) & 4;
		uint br = level.getAIFlags(position + Vec2i(1, 1)) & 4;

		if(!l && !t && !tl)	engine.renderSprite(Vec2i(0, 0), Vec2i(0, 0), Vec2i(16, 16), Vec4f(1.0f));
		if(!t)				engine.renderSprite(Vec2i(0, 0), Vec2i(16, 0), Vec2i(16, 16), Vec4f(1.0f));
		if(!r && !t && !tr)	engine.renderSprite(Vec2i(0, 0), Vec2i(32, 0), Vec2i(16, 16), Vec4f(1.0f));
		if(!l)				engine.renderSprite(Vec2i(0, 0), Vec2i(0, 16), Vec2i(16, 16), Vec4f(1.0f));
		if(!r)				engine.renderSprite(Vec2i(0, 0), Vec2i(32, 16), Vec2i(16, 16), Vec4f(1.0f));
		if(!l && !b && !bl)	engine.renderSprite(Vec2i(0, 0), Vec2i(0, 32), Vec2i(16, 16), Vec4f(1.0f));
		if(!b)				engine.renderSprite(Vec2i(0, 0), Vec2i(16, 32), Vec2i(16, 16), Vec4f(1.0f));
		if(!r && !b && !br)	engine.renderSprite(Vec2i(0, 0), Vec2i(32, 32), Vec2i(16, 16), Vec4f(1.0f));

		if(l && t && !tl)	engine.renderSprite(Vec2i(0, 0), Vec2i(64, 16), Vec2i(16, 16), Vec4f(1.0f));
		if(l && b && !bl)	engine.renderSprite(Vec2i(0, 0), Vec2i(64, 0), Vec2i(16, 16), Vec4f(1.0f));
		if(r && t && !tr)	engine.renderSprite(Vec2i(0, 0), Vec2i(48, 16), Vec2i(16, 16), Vec4f(1.0f));
		if(r && b && !br)	engine.renderSprite(Vec2i(0, 0), Vec2i(48, 0), Vec2i(16, 16), Vec4f(1.0f));
	}
	else if(layer == RL_LAVA_BACK || layer == RL_LAVA_FRONT)
	{
		// render the lava. The pass bound the picture and set the blend; the
		// alpha runs across the quad, a corner each.
		Renderer& renderer = Renderer::inst();
		const RenderState state = renderer.state();
		const Vec2f corners[4] = {Vec2f(0.0f, 0.0f), Vec2f(16.0f, 0.0f), Vec2f(16.0f, 16.0f), Vec2f(0.0f, 16.0f)};
		// anim counts ticks, and the frame stands this far past the last.
		const float extra = level.getTickFraction();
		Vec2f shift(2.0f * sinf(clockPhase(anim, 0.1f, 0.0f, extra)),
					3.0f * cosf(clockPhase(anim, 0.05f, 0.0f, extra)));
		float a[4];
		if(layer == RL_LAVA_BACK) getAlpha1(position, a);
		else if(layer == RL_LAVA_FRONT) getAlpha2(position, a);
		if(layer == RL_LAVA_BACK)
		{
			// How much of the second bake shows, a slow wave per corner, so
			// that neighbouring tiles agree where they meet. It counts as lying
			// over the first, which gets what it leaves.
			for(int k = 0; k < 4; k++)
			{
				const Vec2i corner = position + CORNERS[k];
				const float wave = 0.5f + 0.5f * sinf(clockPhase(anim, 0.02f, 0.0f, extra) + 0.9f * static_cast<float>(corner.x) + 0.6f * static_cast<float>(corner.y));
				const float second = min(a[k] * wave, 1.0f);
				a[k] = level.isSecondLavaBake() ? second : min(a[k], 1.0f) * (1.0f - second);
			}
		}

		// The scroll wraps at SCROLL_PERIOD, and the shift above is left to sinf
		// and cosf: neither wobble period divides SCROLL_PERIOD, so feeding them
		// the reduced anim would jog the wobble at every wrap.
		const float scroll = scrollOffset(anim, 1.0f, 0.0f, SCROLL_PERIOD, extra);

		// One quad for each direction there is at a corner. They add up, and
		// their shares at a corner make 1. The cells around a corner share its
		// mix, so the picture goes on across their edges.
		for(int d = 0; d < 4; d++)
		{
			if(mix[0][d] + mix[1][d] + mix[2][d] + mix[3][d] == 0.0f) continue;

			Vec2f t = shift - scroll * static_cast<Vec2f>(numberToDir(d));
			if(layer == RL_LAVA_FRONT) t /= 2.0f;
			// From the tile's place in the level, so that neighbours carry
			// the baked pattern on rather than each starting it again.
			t += static_cast<Vec2f>(position * 16);

			Vec4f colors[4];
			for(int k = 0; k < 4; k++) colors[k] = Vec4f(1.0f, 1.0f, 1.0f, a[k] * mix[k][d]);
			const float edge = static_cast<float>(BAKE_SIZE);
			const Vec2f uvs[4] = {Vec2f(t.x, t.y),
								  Vec2f(t.x + 16.0f, t.y),
								  Vec2f(t.x + 16.0f, t.y + 16.0f),
								  Vec2f(t.x, t.y + 16.0f)};
			// One tile's worth of uv at an offset, which tiledQuad cuts into
			// pieces that each sample one copy. That lets the tile share an
			// atlas page with the sprites it was cut from, rather than need
			// GL_REPEAT and a texture of its own.
			renderer.tiledQuad(state, Vec2f(edge, edge), corners, uvs, colors);
		}
	}
	else if(layer == RL_LIGHT)
	{
		level.renderShine(0.75f, 0.35f + 0.05f * glowJitter);
	}

	if(layer == RL_EDITOR)
	{
		// show the flow direction: an arrow per shape, as pairs of end
		// points, turned by the direction's quarter
		static const int ARROWS[5][24] =
		{
			{0, 5, 0, -5, 0, -5, -3, -2, 0, -5, 3, -2},
			{5, 5, 5, -5, 5, -5, -5, -5, -5, -5, -2, -8, -5, -5, -2, -2},
			{-5, 5, -5, -5, -5, -5, 5, -5, 5, -5, 2, -8, 5, -5, 2, -2},
			{-5, 5, -5, -5, -5, -5, -8, -2, -5, -5, -2, -2, 5, -5, 5, 5, 5, 5, 2, 2, 5, 5, 8, 2},
			{-5, -5, -5, 5, -5, 5, -8, 2, -5, 5, -2, 2, 5, 5, 5, -5, 5, -5, 2, -2, 5, -5, 8, -2}
		};
		static const int ARROW_LENGTH[5] = {12, 16, 16, 24, 24};
		int shape = -1;
		if(dir <= 3) shape = 0;
		else if(dir <= 7) shape = 1;
		else if(dir <= 11) shape = 2;
		else if(dir <= 15) shape = 3;
		else if(dir <= 19) shape = 4;

		if(shape >= 0)
		{
			Renderer& renderer = Renderer::inst();
			renderer.push();
			renderer.translate(7.5f, 7.5f);
			renderer.rotate(90.0f * (dir % 4));
			const Vec4f white(1.0f, 1.0f, 1.0f, 1.0f);
			const int* p = ARROWS[shape];
			for(int i = 0; i < ARROW_LENGTH[shape]; i += 4)
			{
				renderer.line(Vec2f(static_cast<float>(p[i]), static_cast<float>(p[i + 1])),
							  Vec2f(static_cast<float>(p[i + 2]), static_cast<float>(p[i + 3])), 1.0f, white);
			}
			renderer.pop();
		}
	}
}

void Lava::onUpdate()
{
	addSteam();

	// Elevators protect the objects from the lava.
	bool elevatorFound = false;
	const std::vector<Object*> objectsOnMe = level.getObjectsAt(position);
	for(std::vector<Object*>::const_iterator i = objectsOnMe.begin(); i != objectsOnMe.end(); ++i)
	{
		if((*i)->getFlags() & OF_ELEVATOR)
		{
			elevatorFound = true;
			break;
		}
	}

	updateActivity();

	if(!elevatorFound)
	{
		// Is there an object in the lava?
		for(std::vector<Object*>::const_iterator i = objectsOnMe.begin(); i != objectsOnMe.end(); ++i)
		{
			Object* p_obj = *i;
			if(p_obj == this) continue;

			p_obj->onFire();

			if(p_obj->getFlags() & OF_DESTROYABLE)
			{
				p_obj->setDestroyTime(p_obj->getDestroyTime() - 1);
				if(!p_obj->getDestroyTime())
				{
					p_obj->burnUp();
				}
			}
		}
	}

	anim++;
}

// Steam rises off the lava in thin wisps that start small, swell and drift with
// the flow. Each fades in and out again, so that none is seen to appear.
// The pictures are those of the toxic gas, which are white until coloured.
void Lava::addSteam()
{
	// More of it in some places than in others, which move about slowly, so that
	// it does not cover the lava like a veil
	const float t = static_cast<float>(anim);
	const float x = static_cast<float>(position.x);
	const float y = static_cast<float>(position.y);
	const float wave = sinf(0.55f * x + 0.35f * y + 0.011f * t) + sinf(1.3f - 0.4f * x + 0.6f * y - 0.008f * t);
	const float density = 0.4f + 1.4f * max(0.0f, wave);
	if(random(0.0f, STEAM_TICKS) >= density) return;

	const Vec2f inCell(random(0.0f, 1.0f), random(0.0f, 1.0f));
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(random(90, 160));
	p.fadeOutTicks = static_cast<ushort>(0.7f * p.lifetime);
	p.damping = 0.98f;
	p.gravity = random(-0.009f, -0.004f);
	p.positionOnTexture = Vec2b(static_cast<uchar>(64 * random(0, 1)), static_cast<uchar>(64 * random(0, 1)));
	p.sizeOnTexture = Vec2b(64, 64);
	p.position = static_cast<Vec2f>(position * 16) + 16.0f * inCell;
	p.velocity = 0.35f * getFlow(inCell) + Vec2f(random(-0.1f, 0.1f), -0.05f);
	const float grey = random(0.8f, 1.0f);
	p.color = Vec4f(grey, grey, grey, 0.0f);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, random(0.3f, 0.6f) / (p.lifetime - p.fadeOutTicks));
	p.rotation = random(0.0f, 6.283f);
	p.deltaRotation = random(-0.015f, 0.015f);
	p.size = random(0.12f, 0.2f);
	p.deltaSize = random(0.3f, 0.6f) / p.lifetime;

	// Most of it behind the objects, or it would hide them
	(random(0, 2) ? level.getBackGasParticleSystem() : level.getGasParticleSystem())->addParticle(p);
}

// Whether there is lava around a spot, given in pixels, with nobody and no
// platform on it.
bool Lava::isOpenLava(const Vec2f& where) const
{
	// The outline takes some of the cell away, so a little to each side as well
	const float margin = 5.0f;
	Vec2i last(-1, -1);
	for(int k = 0; k < 4; k++)
	{
		const Vec2f at = where + Vec2f(k % 2 ? margin : -margin, k / 2 ? margin : -margin);
		const Vec2i cell(static_cast<int>(floorf(at.x / 16.0f)), static_cast<int>(floorf(at.y / 16.0f)));
		if(cell == last) continue;
		last = cell;

		if(!level.isValidPosition(cell) || !(level.getAIFlags(cell) & 4)) return false;
		const std::vector<Object*> objects = level.getObjectsAt(cell);
		for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
		{
			if((*i)->getFlags() & (OF_MASSIVE | OF_ELEVATOR)) return false;
		}
	}

	return true;
}

void Lava::startActivity(Activity activity)
{
	const Vec2f spot = static_cast<Vec2f>(position * 16) + Vec2f(random(5.0f, 11.0f), random(5.0f, 11.0f));
	if(!isOpenLava(spot)) return;

	// Somebody on the cell above would stand behind the flames.
	const std::vector<Object*> objectsAbove = level.getObjectsAt(position + Vec2i(0, -1));
	for(std::vector<Object*>::const_iterator i = objectsAbove.begin(); i != objectsAbove.end(); ++i)
	{
		if((*i)->getFlags() & (OF_MASSIVE | OF_ELEVATOR)) return;
	}

	this->activity = activity;
	activitySpot = spot;
	activityTicks = 0;
	activityLength = activity == AC_ERUPTION ? SWELL_TICKS + JET_TICKS + BURN_OUT_TICKS : random(60, 130);

	// The colours come from the two pictures the skin's lava is made of, as it
	// is green in some skins, whose flame picture may still be orange.
	Texture* const p_sprites = level.getSpritesTexture();
	hotColor = bodyColor = Vec4f(0.0f, 0.0f, 0.0f, 0.0f);
	float brightest = -1.0f;
	for(int i = 0; i < 256; i++)
	{
		const Vec2i offset(i % 16, i / 16);
		const Vec4f front = p_sprites->getPixel(Vec2i(32, 480) + offset);
		bodyColor += (p_sprites->getPixel(Vec2i(0, 480) + offset) + front) / 256.0f;
		if(front.r + front.g + front.b > brightest)
		{
			brightest = front.r + front.g + front.b;
			hotColor = front;
		}
	}
	// Purer, or both would look pale in front of the lava: the weakest of the
	// three channels goes down by half.
	Vec4f* const p_colors[2] = {&hotColor, &bodyColor};
	for(int i = 0; i < 2; i++)
	{
		Vec4f& c = *p_colors[i];
		if(c.r <= c.g && c.r <= c.b) c.r *= 0.5f;
		else if(c.g <= c.b) c.g *= 0.5f;
		else c.b *= 0.5f;
	}
	hotColor.a = bodyColor.a = 1.0f;
}

void Lava::updateActivity()
{
	if(activity == AC_NONE)
	{
		// Every cell has the same small chance, so the more lava there is, the
		// more often something happens, but it levels off.
		const float perSecond = 1.0f / (static_cast<float>(level.getNumLavas()) + LAVA_HALF);
		const float perTick = 0.001f * static_cast<float>(Engine::inst().getLogicRate()) * perSecond;
		const float dice = random(0.0f, 1.0f);
		if(dice < perTick / ERUPTION_SECONDS) startActivity(AC_ERUPTION);
		else if(dice < perTick / ERUPTION_SECONDS + perTick / FLAMES_SECONDS) startActivity(AC_FLAMES);
		if(activity == AC_NONE) return;
	}

	// Whoever comes along must not be hidden.
	if(activityTicks == activityLength || !isOpenLava(activitySpot))
	{
		activity = AC_NONE;
		return;
	}

	const Vec2f flow = getFlow((activitySpot - static_cast<Vec2f>(position * 16)) / 16.0f);
	if(activity == AC_FLAMES)
	{
		const float strength = sinf(3.14159265f * static_cast<float>(activityTicks) / static_cast<float>(activityLength));
		addFlames(strength);
		if(activityTicks % 3 == 0) addLight(random(1.5f, 3.5f), 0.022f * strength, 50);

		// It drifts along, as far as this cell goes.
		const Vec2f next = activitySpot + 0.08f * flow;
		const Vec2f inCell = next - static_cast<Vec2f>(position * 16);
		if(inCell.x >= 0.0f && inCell.y >= 0.0f && inCell.x < 16.0f && inCell.y < 16.0f && isOpenLava(next)) activitySpot = next;
	}
	else if(activityTicks < SWELL_TICKS)
	{
		// The lava swells: a dark patch spreads under bubbles that grow closer
		// to the spot and brighter each time, and are gone when the next ones
		// cover them.
		if(!activityTicks) addPatch(0.4f, 1.9f, 0.0f, 0.65f, SWELL_TICKS);
		const float t = static_cast<float>(activityTicks) / SWELL_TICKS;
		const float angle = random(0.0f, 6.283f);
		ParticleSystem::Particle p;
		p.lifetime = static_cast<ushort>(random(10, 18));
		p.damping = 1.0f;
		p.positionOnTexture = Vec2b(32, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = activitySpot + random(0.0f, 6.0f - 3.0f * t) * Vec2f(sinf(angle), 0.8f * cosf(angle));
		p.color = bodyColor + (hotColor - bodyColor) * (t * random(0.4f, 1.0f));
		p.color.a = 0.0f;
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, 1.0f / p.lifetime);
		p.size = 0.1f;
		p.deltaSize = (0.25f + 0.5f * t) / p.lifetime;
		level.getParticleSystem()->addParticle(p);
	}
	else if(activityTicks < SWELL_TICKS + JET_TICKS)
	{
		const int t = activityTicks - SWELL_TICKS;
		const float strength = 1.0f - 0.6f * static_cast<float>(t) / JET_TICKS;
		if(!t)
		{
			for(int i = 0; i < 6; i++) addLight(random(2.0f, 5.0f), 0.05f, 12 + 7 * i);
			addPatch(1.9f, 1.4f, 0.65f, 0.0f, 60);
		}
		for(int i = 0; i < 1 + t % 2; i++) addDrop(strength);
		addFlames(strength);
		if(t % 4 == 0)
		{
			// A little dark smoke, behind the drops
			ParticleSystem::Particle p;
			p.lifetime = static_cast<ushort>(random(60, 110));
			p.damping = 0.95f;
			p.gravity = random(-0.03f, -0.015f);
			p.positionOnTexture = Vec2b(0, 0);
			p.sizeOnTexture = Vec2b(16, 16);
			p.position = activitySpot + Vec2f(random(-3.0f, 3.0f), -4.0f);
			p.velocity = 0.2f * flow + Vec2f(random(-0.15f, 0.15f), random(-0.4f, -0.1f));
			p.color = Vec4f(0.12f, 0.11f, 0.1f, random(0.2f, 0.35f));
			p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.03f, 0.03f);
			p.size = random(0.4f, 0.7f);
			p.deltaSize = random(0.005f, 0.012f);
			level.getBackParticleSystem()->addParticle(p);
		}
	}
	else
	{
		const float left = static_cast<float>(activityLength - activityTicks) / BURN_OUT_TICKS;
		addFlames(0.5f * left);
	}

	activityTicks++;
}

// A dark patch on the lava, against which what happens there stands out
void Lava::addPatch(float sizeFrom,
					float sizeTo,
					float alphaFrom,
					float alphaTo,
					int lifetime)
{
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(lifetime);
	p.damping = 1.0f;
	p.positionOnTexture = Vec2b(32, 32);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = activitySpot;
	p.color = 0.2f * bodyColor;
	p.color.a = alphaFrom;
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, (alphaTo - alphaFrom) / p.lifetime);
	p.size = sizeFrom;
	p.deltaSize = (sizeTo - sizeFrom) / p.lifetime;
	level.getBackParticleSystem()->addParticle(p);
}

// A drop flies in an arc from the spot that erupts to another one on the lava,
// where it leaves a short flash.
void Lava::addDrop(float strength)
{
	const Vec2f flow = getFlow((activitySpot - static_cast<Vec2f>(position * 16)) / 16.0f);
	const float angle = random(0.0f, 6.283f);
	const float height = strength * random(0.3f, 1.0f) * DROP_HEIGHT;
	const Vec2f target = activitySpot + random(0.1f, 1.0f) * DROP_REACH * flow +
						 random(0.2f, 1.0f) * DROP_SPREAD * Vec2f(sinf(angle), 0.8f * cosf(angle));
	if(!isOpenLava(target)) return;

	// The ticks it takes up there and back, and the velocity that brings it to
	// the target after as many steps of ParticleSystem::update
	const int ticks = static_cast<int>(sqrtf(8.0f * height / DROP_GRAVITY));
	const float t = static_cast<float>(ticks);
	const Vec2f along = (target - activitySpot) / t;
	const float size = random(0.22f, 0.55f);

	// its shadow, which runs along on the lava
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(ticks + 1);
	p.damping = 1.0f;
	p.positionOnTexture = Vec2b(32, 32);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = activitySpot;
	p.velocity = along;
	p.color = Vec4f(0.0f, 0.0f, 0.0f, 0.16f);
	p.size = size;
	level.getBackParticleSystem()->addParticle(p);

	// The drop, drawn out into a short thread: each of its beads is some ticks
	// behind the one before it on the same way, further back than the spot at
	// first, so it is not to be seen before it gets there, which its alpha
	// takes care of. A dark crust lies under all of them. They cool down.
	p.gravity = DROP_GRAVITY;
	const Vec2f start = along - Vec2f(0.0f, 0.5f * DROP_GRAVITY * (t - 1.0f));
	const Vec4f hot = bodyColor + (hotColor - bodyColor) * random(0.6f, 1.0f);
	for(int layer = 0; layer < 2; layer++)
	{
		for(int bead = DROP_BEADS - 1; bead >= 0; bead--)
		{
			const float late = 1.2f * static_cast<float>(bead);
			const float beadSize = size * (1.0f - 0.2f * static_cast<float>(bead));
			p.lifetime = static_cast<ushort>(static_cast<float>(ticks + 1) + late);
			p.velocity = start - Vec2f(0.0f, DROP_GRAVITY * late);
			p.position = activitySpot - late * start + Vec2f(0.0f, 0.5f * DROP_GRAVITY * late * (late + 1.0f));
			p.color = layer ? hot : 0.45f * bodyColor;
			p.deltaColor = layer ? (0.75f * bodyColor - p.color) / t : Vec4f(0.0f, 0.0f, 0.0f, 0.0f);
			p.deltaColor.a = layer ? 0.5f : 0.3f / (late + 1.0f);
			p.color.a = -late * p.deltaColor.a;
			p.size = layer ? beadSize : beadSize + 0.09f;
			p.deltaSize = -0.4f * p.size / t;
			level.getParticleSystem()->addParticle(p);
		}
	}

	// its glow, without which the night vision would hardly show it
	p.lifetime = static_cast<ushort>(ticks + 1);
	p.velocity = start;
	p.position = activitySpot;
	p.color = Vec4f(bodyColor.r, bodyColor.g, bodyColor.b, 0.45f);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.25f / t);
	p.size = 1.5f * size;
	p.deltaSize = -0.4f * p.size / t;
	level.getGlowParticleSystem()->addParticle(p);

	// the flash where it lands
	p.lifetime = static_cast<ushort>(random(12, 20));
	p.gravity = 0.0f;
	p.position = target;
	p.velocity = Vec2f(0.0f, 0.0f);
	p.color = Vec4f(hotColor.r, hotColor.g, hotColor.b, 0.0f);
	p.deltaColor = Vec4f(bodyColor.r - hotColor.r, bodyColor.g - hotColor.g, bodyColor.b - hotColor.b, 1.0f) / p.lifetime;
	p.size = 1.6f * size;
	p.deltaSize = -0.9f * p.size / p.lifetime;
	p.delay(ticks);
	level.getGlowParticleSystem()->addParticle(p);
}

// Two flames like those of the fire (Fire::onUpdate), which fade in while they
// shrink, but in the colours of the lava and leaning with its flow
void Lava::addFlames(float strength)
{
	const Vec2f flow = getFlow((activitySpot - static_cast<Vec2f>(position * 16)) / 16.0f);
	for(int i = 0; i < 2; i++)
	{
		// Three tongues, which rise and sink each at a pace of its own
		const int tongue = random(-1, 1);
		const float across = random(-3.0f, 3.0f);
		const float reach = strength * (tongue ? 0.75f : 1.0f) * (0.8f + 0.2f * sinf((0.07f + 0.02f * tongue) * activityTicks + 2.0f * tongue));
		const float cooler = random(0.0f, 0.4f);
		ParticleSystem::Particle p;
		p.lifetime = static_cast<ushort>((0.3f + 0.7f * reach) * random(44.0f, 80.0f));
		p.damping = 0.9f;
		p.gravity = -0.052f;
		p.positionOnTexture = Vec2b(32, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = activitySpot + Vec2f(4.0f * tongue + across, random(-1.5f, 1.5f));
		p.velocity = Vec2f(-0.08f * across, random(-0.4f, -0.2f)) + 0.45f * flow;
		p.color = hotColor + (bodyColor - hotColor) * cooler;
		p.deltaColor = (0.75f * bodyColor - p.color) * 1.3f / p.lifetime;
		p.color.a = 0.05f;
		p.deltaColor.a = 1.1f / p.lifetime;
		p.size = (0.3f + 0.7f * strength) * random(0.5f, 0.8f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		level.getParticleSystem()->addParticle(p);

		// the white heat at the bottom, which is also what the night vision sees
		if(i) continue;
		p.lifetime = static_cast<ushort>(0.6f * p.lifetime);
		p.color = Vec4f(hotColor.r, hotColor.g, hotColor.b, 0.0f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, 0.25f * strength / p.lifetime);
		p.deltaSize = -0.95f * p.size / p.lifetime;
		level.getGlowParticleSystem()->addParticle(p);
	}
}

// The light it casts on the surroundings, which the night vision counts too
void Lava::addLight(float size,
					float alpha,
					int lifetime)
{
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(lifetime);
	p.damping = 1.0f;
	p.positionOnTexture = Vec2b(32, 32);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = activitySpot;
	p.color = Vec4f(bodyColor.r, bodyColor.g, bodyColor.b, alpha);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -alpha / p.lifetime);
	p.size = size;
	level.getGlowParticleSystem()->addParticle(p);
}

void Lava::frameBegin()
{
	Object::frameBegin();
	level.setAIFlag(position, 4);
}

bool Lava::changeInEditor(int mod)
{
	if(!mod)
	{
		int o = dir / 4;
		dir = 4 * o + ((dir + 1) % 4);
	}
	else
	{
		dir += 4;
	}

	dir %= 20;

	return true;
}

void Lava::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("dir", dir);
}

void Lava::getAlpha1(const Vec2i& where,
					 float* p_out)
{
	float po = 0.3f * (where.x + where.y);
	float x = 0.1f * anim;
	const float extra = level.getTickFraction();
	if(extra != 0.0f) x += 0.1f * extra;
	p_out[0] = 1.0f + 0.1f * sinf(po + x);
	p_out[1] = 1.0f + 0.1f * sinf(po + 0.3f + x);
	p_out[2] = 1.0f + 0.1f * sinf(po + 0.6f + x);
	p_out[3] = 1.0f + 0.1f * sinf(po + 0.3f + x);
}

void Lava::getAlpha2(const Vec2i& where,
					 float* p_out)
{
	float po = 0.3f * (where.x + where.y);
	float x = 0.1f * anim;
	const float extra = level.getTickFraction();
	if(extra != 0.0f) x += 0.1f * extra;
	p_out[0] = 0.5f + 0.5f * cosf(po + x);
	p_out[1] = 0.5f + 0.5f * cosf(po + 0.3f + x);
	p_out[2] = 0.5f + 0.5f * cosf(po + 0.6f + x);
	p_out[3] = 0.5f + 0.5f * cosf(po + 0.3f + x);
}