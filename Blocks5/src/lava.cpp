#include "pch.h"
#include "lava.h"
#include "engine.h"
#include "particlesystem.h"
#include "texture.h"

// The flow scrolls one texel a tick and never stops, so scrollOffset reduces
// the offset to whole periods and it stays small in float. Twice the baked
// texture and not once, because the front pass halves the whole coordinate.
const int SCROLL_PERIOD = 2 * Lava::BAKE_SIZE;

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
}

Lava::~Lava()
{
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
		if(layer == RL_LAVA_BACK && level.isSecondLavaBake())
		{
			// How much of the second bake shows, a slow wave per corner, so
			// that neighbouring tiles agree where they meet.
			for(int k = 0; k < 4; k++)
			{
				const Vec2i corner = position + Vec2i(k == 1 || k == 2, k >= 2);
				a[k] *= 0.5f + 0.5f * sinf(clockPhase(anim, 0.02f, 0.0f, extra) + 0.9f * static_cast<float>(corner.x) + 0.6f * static_cast<float>(corner.y));
			}
		}

		int numPasses = 1;
		if(dir > 3) numPasses = 2;

		for(int i = 0; i < numPasses; i++)
		{
			float tl = 1.0f, tr = 1.0f, br = 1.0f, bl = 1.0f;
			int ndir = dir;

			if(i == 1)
			{
				switch(dir)
				{
				case 4: ndir += 3, tl = 1.0f, tr = 1.0f, br = 0.0f, bl = 0.0f; break;
				case 5: ndir += 3, tl = 0.0f, tr = 1.0f, br = 1.0f, bl = 0.0f; break;
				case 6: ndir += 3, tl = 0.0f, tr = 0.0f, br = 1.0f, bl = 1.0f; break;
				case 7: ndir += 3, tl = 1.0f, tr = 0.0f, br = 0.0f, bl = 1.0f; break;

				case 8: ndir += 1, tl = 1.0f, tr = 1.0f, br = 0.0f, bl = 0.0f; break;
				case 9: ndir += 1, tl = 0.0f, tr = 1.0f, br = 1.0f, bl = 0.0f; break;
				case 10: ndir += 1, tl = 0.0f, tr = 0.0f, br = 1.0f, bl = 1.0f; break;
				case 11: ndir += 1, tl = 1.0f, tr = 0.0f, br = 0.0f, bl = 1.0f; break;

				case 12: ndir += 2, tl = 0.0f, tr = 1.0f, br = 1.0f, bl = 0.0f; break;
				case 13: ndir += 2, tl = 0.0f, tr = 0.0f, br = 1.0f, bl = 1.0f; break;
				case 14: ndir += 2, tl = 1.0f, tr = 0.0f, br = 0.0f, bl = 1.0f; break;
				case 15: ndir += 2, tl = 1.0f, tr = 1.0f, br = 0.0f, bl = 0.0f; break;

				case 16: ndir += 2, tl = 1.0f, tr = 0.0f, br = 0.0f, bl = 1.0f; break;
				case 17: ndir += 2, tl = 1.0f, tr = 1.0f, br = 0.0f, bl = 0.0f; break;
				case 18: ndir += 2, tl = 0.0f, tr = 1.0f, br = 1.0f, bl = 0.0f; break;
				case 19: ndir += 2, tl = 0.0f, tr = 0.0f, br = 1.0f, bl = 1.0f; break;
				}
			}

			// The scroll wraps at SCROLL_PERIOD, and the shift above is left
			// to sinf and cosf: neither wobble period divides SCROLL_PERIOD,
			// so feeding them the reduced anim would jog the wobble at every
			// wrap.
			const float scroll = scrollOffset(anim, 1.0f, 0.0f, SCROLL_PERIOD, extra);

			Vec2f t;
			switch(ndir % 4)
			{
			case 0: t = Vec2f(0.0f, scroll); break;
			case 1: t = Vec2f(-scroll, 0.0f); break;
			case 2: t = Vec2f(0.0f, -scroll); break;
			case 3: t = Vec2f(scroll, 0.0f); break;
			}

			t += shift;

			const Vec4f colors[4] = {Vec4f(1.0f, 1.0f, 1.0f, a[0] * tl),
									 Vec4f(1.0f, 1.0f, 1.0f, a[1] * tr),
									 Vec4f(1.0f, 1.0f, 1.0f, a[2] * br),
									 Vec4f(1.0f, 1.0f, 1.0f, a[3] * bl)};

			if(layer == RL_LAVA_FRONT) t /= 2.0f;
			// From the tile's place in the level, so that neighbours carry
			// the baked pattern on rather than each starting it again.
			t += static_cast<Vec2f>(position * 16);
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
	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem::Particle p;

	if(!(randomInt() % 20))
	{
		// steam
		p.lifetime = static_cast<ushort>(random(20, 30));
		p.damping = 0.9f;
		p.gravity = -0.04f;
		p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = position * 16 + Vec2i(random(0, 15), random(0, 15));
		p.velocity = Vec2f(random(-0.5f, 0.5f), random(-0.5f, 0.5f));
		p.color = Vec4f(random(0.9f, 1.0f), random(0.9f, 1.0f), random(0.9f, 1.0f), random(0.75f, 1.0f));
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.1f, 0.1f);
		p.size = random(0.75f, 1.2f);
		p.deltaSize = random(0.015f, 0.075f);
		p_particleSystem->addParticle(p);
	}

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
					p_obj->disappear(0.2f);

					Engine::inst().playSound("vaporize.ogg", false, 0.15f);

					// debris
					const Sprites& debris = p_obj->getSprites();
					int n = debris.getTryCount(random(50, 80));
					for(int k = 0; k < n; k++)
					{
						p.lifetime = static_cast<ushort>(random(60, 120));
						p.damping = 0.9f;
						p.gravity = -0.1f;
						p.positionOnTexture = Vec2b(96, 0);
						p.sizeOnTexture = Vec2b(16, 16);
						Vec4f sampled;
						Vec2i offset;
						if(!debris.sample(&sampled, &offset)) continue;

						p.position = p_obj->getDrawnPositionInPixels() + offset + Vec2i(random(-2, 2), random(-2, 2));
						p.velocity = Vec2f(random(-0.2f, 0.2f), random(-0.2f, 0.2f));
						p.color = sampled;
						p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
						p.rotation = random(0.0f, 10.0f);
						p.deltaRotation = random(-0.1f, 0.1f);
						p.size = random(0.5f, 1.5f);
						p.deltaSize = random(0.01f, 0.05f);
						p_particleSystem->addParticle(p);
					}
				}
			}
		}
	}

	anim++;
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