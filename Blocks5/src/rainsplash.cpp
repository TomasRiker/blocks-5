#include "pch.h"
#include "rainsplash.h"
#include "texture.h"
#include <map>

// The baked texture has a row of pictures for each variant, one for each tick that a
// splash can last. A particle's place in its texture is given in bytes, so 256 texels
// are as wide and as high as it can be.
static const int CELL = 32, TICKS = 8, VARIANTS = 8;
static const int NUM_DROPLETS = 8;

// The droplet in the particle sprites and what it is scaled by
static const Vec2i SPRITE(96, 32);
static const int SPRITE_SIZE = 16;
static const float DROPLET_SCALE = 0.275f;

// How far a droplet reaches from its middle, and how far it flies in a tick, both in
// pixels
static const float DROPLET_RADIUS = 3.0f;
static const float MIN_SPEED = 1.75f, MAX_SPEED = 2.6f;

// The droplets of a fresh splash lie on top of each other and add up. The pictures hold
// only this share of their alpha, which leaves room for that, and the particle's colour
// makes up for it.
static const float ALPHA_SHARE = 0.25f;

// Half the edge of the quad in pixels, so many ticks after the impact. An empty texel
// stays at the picture's edge, or the picture beside it would shine through.
static float getExtent(float ticks)
{
	return (DROPLET_RADIUS + MAX_SPEED * ticks) * static_cast<float>(CELL) / static_cast<float>(CELL - 2);
}

Texture* RainSplash::bake(Texture* p_sprites)
{
	// At this size the droplet's mean colour is all that shows of its shading.
	float coverage[SPRITE_SIZE * SPRITE_SIZE];
	Vec4f mean(0.0f);
	for(int i = 0; i < SPRITE_SIZE * SPRITE_SIZE; i++)
	{
		const Vec4f pixel = p_sprites->getPixel(SPRITE + Vec2i(i % SPRITE_SIZE, i / SPRITE_SIZE));
		coverage[i] = pixel.a;
		mean += Vec4f(pixel.r, pixel.g, pixel.b, 1.0f) * pixel.a;
	}
	if(mean.a > 0.0f) mean = mean / mean.a;

	const int width = TICKS * CELL, height = VARIANTS * CELL;

	// Every level bakes these for itself, mostly from the same droplet, so the
	// pixels are kept as in Lava::bake().
	static std::map<std::vector<float>, std::vector<uchar> > baked;
	std::vector<float> key(coverage, coverage + SPRITE_SIZE * SPRITE_SIZE);
	for(int c = 0; c < 3; c++) key.push_back(mean[c]);
	std::vector<uchar>& pixels = baked[key];
	if(!pixels.empty()) return Texture::createFromPixels(Vec2i(width, height), &pixels[0], "rain splashes", Texture::WM_CLAMP, true);

	std::vector<float> alpha(width * height, 0.0f);
	uint state = 1;	// a fixed seed: the same pictures in every run
	auto next = [&state]() { state = state * 1664525u + 1013904223u; return static_cast<float>(state >> 16) / 65536.0f; };
	for(int droplet = 0; droplet < VARIANTS * NUM_DROPLETS; droplet++)
	{
		const float direction = 6.283f * next(), turn = 6.283f * next();
		const float speed = MIN_SPEED + (MAX_SPEED - MIN_SPEED) * next();
		const float sinT = sinf(turn), cosT = cosf(turn);
		for(int tick = 0; tick < TICKS; tick++)
		{
			// The picture is right for the middle of the tick it is shown in. A texel of
			// the sprite is smaller than one of the picture and spreads over the four
			// it lies between.
			const float ticks = static_cast<float>(tick) + 0.5f;
			const float texelsPerPixel = 0.5f * static_cast<float>(CELL) / getExtent(ticks);
			const float step = DROPLET_SCALE * texelsPerPixel;
			const float flown = speed * ticks * texelsPerPixel;
			for(int i = 0; i < SPRITE_SIZE * SPRITE_SIZE; i++)
			{
				if(coverage[i] == 0.0f) continue;
				const float dx = step * (static_cast<float>(i % SPRITE_SIZE - SPRITE_SIZE / 2) + 0.5f);
				const float dy = step * (static_cast<float>(i / SPRITE_SIZE - SPRITE_SIZE / 2) + 0.5f);
				const float x = static_cast<float>(CELL / 2) - 0.5f + sinf(direction) * flown + cosT * dx + sinT * dy;
				const float y = static_cast<float>(CELL / 2) - 0.5f + cosf(direction) * flown - sinT * dx + cosT * dy;
				const int left = static_cast<int>(x), top = static_cast<int>(y);
				const float toRight = x - static_cast<float>(left), toBottom = y - static_cast<float>(top);
				const float share = ALPHA_SHARE * coverage[i] * step * step;
				float* const p_to = &alpha[(droplet / NUM_DROPLETS * CELL + top) * width + tick * CELL + left];
				p_to[0] += share * (1.0f - toRight) * (1.0f - toBottom);
				p_to[1] += share * toRight * (1.0f - toBottom);
				p_to[width] += share * (1.0f - toRight) * toBottom;
				p_to[width + 1] += share * toRight * toBottom;
			}
		}
	}

	pixels.resize(width * height * 4);
	for(int i = 0; i < width * height; i++)
	{
		for(int c = 0; c < 3; c++) pixels[4 * i + c] = static_cast<uchar>(mean[c] * 255.0f + 0.5f);
		pixels[4 * i + 3] = static_cast<uchar>(min(alpha[i], 1.0f) * 255.0f + 0.5f);
	}
	return Texture::createFromPixels(Vec2i(width, height), &pixels[0], "rain splashes", Texture::WM_CLAMP, true);
}

ParticleSystem::Particle RainSplash::create(const Vec2f& position)
{
	// The ticks it fades out over. The last fifth is left out: hardly anything shows of
	// it, and by then the quad is at its largest.
	const int fade = random(5, 10);
	const float gray = random(0.4f, 0.6f);
	const float scale = random(0.9f, 1.1f) * 2.0f / static_cast<float>(CELL);

	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(fade * TICKS / 10);
	p.damping = 0.95f;
	p.gravity = 0.1f;
	p.positionOnTexture = Vec2b(0, static_cast<uchar>(CELL * random(0, VARIANTS - 1)));
	p.sizeOnTexture = Vec2b(CELL, CELL);
	p.filmStep = CELL;
	p.position = position;
	p.color = Vec4f(gray, gray, gray, random(0.1f, 0.2f) / ALPHA_SHARE);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / static_cast<float>(fade));
	p.rotation = random(0.0f, 6.283f);
	p.size = scale * getExtent(0.0f);
	p.deltaSize = scale * (getExtent(1.0f) - getExtent(0.0f));
	return p;
}
