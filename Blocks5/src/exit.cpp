#include "pch.h"
#include "exit.h"
#include "player.h"
#include "engine.h"
#include "texture.h"

namespace
{
	const float TWO_PI = 6.2831853f;

	// When what happens, in ticks since the exit appeared. The line of light
	// has shot up by LINE_UP and widens from then on until WIDE_OPEN. The exit
	// itself is all light until EXIT_DIMS and looks as always at EXIT_CLEAR,
	// what shines out of it takes from GLARE_DIMS to GLARE_OVER.
	const float LINE_UP = 9.0f;
	const float LINE_GONE = 24.0f;
	const float WIDE_OPEN = 27.0f;
	const float EXIT_DIMS = 35.0f;
	const float EXIT_CLEAR = 78.0f;
	const float GLARE_DIMS = 38.0f;
	const float GLARE_OVER = 95.0f;

	// How long there is anything to be seen of it, the last mote included
	const float ALL_OVER = 125.0f;

	// The sizes, in pixels: how high the line goes, how far from the middle the
	// rays begin and how far the longest of them reach. How many rays there are
	// and how strong.
	const float LINE_HEIGHT = 74.0f;
	const float RAY_START = 7.0f;
	const float RAY_LENGTH = 96.0f;
	const int NUM_RAYS = 16;
	const float RAY_STRENGTH = 0.42f;

	// The motes that drift out of the light: how many, over which ticks they
	// set off, and how far they get
	const int NUM_MOTES = 70;
	const float MOTES_FROM = 12.0f;
	const float MOTES_TO = 60.0f;
	const float MOTE_REACH = 60.0f;

	const Vec4f WHITE(1.0f, 1.0f, 1.0f, 1.0f);
	const Vec4f PALE(1.0f, 0.9f, 0.68f, 1.0f);
	const Vec4f WARM(1.0f, 0.62f, 0.22f, 1.0f);

	// The middle of the cell, in pixels from its corner. The light knows nothing
	// else about where the exit is: what it looks like is up to the skin, so
	// nothing here may count on a door, on its frame or on where it opens.
	const Vec2f MIDDLE(8.0f, 8.0f);

	Vec4f fade(const Vec4f& color, float strength)
	{
		return Vec4f(color.r, color.g, color.b, color.a * strength);
	}

	// Four corners in order, the first two in one colour, the others in another
	void renderQuad(const Vec2f& a, const Vec2f& b, const Vec2f& c, const Vec2f& d,
					const Vec4f& ab, const Vec4f& cd)
	{
		const Vec2f corners[4] = {a, b, c, d};
		const Vec4f colors[4] = {ab, ab, cd, cd};
		Renderer::inst().quad(corners, colors);
	}

	// A soft round glow
	void renderGlow(const Vec2f& position, float radius, const Vec4f& color)
	{
		const int PIECES = 20;
		const int RINGS = 4;
		const float radii[RINGS + 1] = {0.0f, 0.2f, 0.45f, 0.72f, 1.0f};
		const float strengths[RINGS + 1] = {1.0f, 0.7f, 0.3f, 0.07f, 0.0f};
		for(int piece = 0; piece < PIECES; piece++)
		{
			const float a = TWO_PI * static_cast<float>(piece) / static_cast<float>(PIECES);
			const float b = TWO_PI * static_cast<float>(piece + 1) / static_cast<float>(PIECES);
			const Vec2f toA = radius * Vec2f(cosf(a), sinf(a));
			const Vec2f toB = radius * Vec2f(cosf(b), sinf(b));
			for(int ring = 0; ring < RINGS; ring++)
			{
				const float in = radii[ring];
				const float out = radii[ring + 1];
				renderQuad(position + in * toB, position + in * toA, position + out * toA, position + out * toB,
						   fade(color, strengths[ring]), fade(color, strengths[ring + 1]));
			}
		}
	}

	// One layer of the line of light: it stands on the floor in the middle of
	// the cell and runs to a point. It has no edge anywhere, neither to the
	// sides nor at the top or at the foot, where it fades out on the floor.
	void renderLine(float height, float halfWidth, const Vec4f& color)
	{
		const int ROWS = 16;
		const int COLUMNS = 4;		// to either side
		const float FOOT = 7.0f;	// how far it reaches below the cell

		Vec2f positions[2][COLUMNS + 1];
		Vec4f colors[2][COLUMNS + 1];
		for(int row = 0; row <= ROWS; row++)
		{
			// Closer together towards the foot, where it changes the fastest
			const float f = static_cast<float>(row) / static_cast<float>(ROWS);
			const float up = (height + FOOT) * f * f;
			const float narrowing = sqrtf(1.0f - f * f);
			const float strength = ease(0.0f, 2.0f * FOOT, up) * (1.0f - f * f * f * f);
			for(int column = 0; column <= COLUMNS; column++)
			{
				const float across = static_cast<float>(column) / static_cast<float>(COLUMNS);
				const float soft = (1.0f - across * across) * (1.0f - across * across);
				positions[row & 1][column] = Vec2f(across * halfWidth * narrowing, 16.0f + FOOT - up);
				colors[row & 1][column] = fade(color, strength * soft);
			}
			if(!row) continue;

			const int last = (row & 1) ^ 1;
			for(int column = 0; column < COLUMNS; column++)
			{
				for(int side = -1; side <= 1; side += 2)
				{
					const Vec2f mirror(static_cast<float>(side), 1.0f);
					const Vec2f axis(8.0f, 0.0f);
					const Vec2f corners[4] = {axis + mirror * positions[last][column], axis + mirror * positions[last][column + 1],
											  axis + mirror * positions[row & 1][column + 1], axis + mirror * positions[row & 1][column]};
					const Vec4f cornerColors[4] = {colors[last][column], colors[last][column + 1], colors[row & 1][column + 1], colors[row & 1][column]};
					Renderer::inst().quad(corners, cornerColors);
				}
			}
		}
	}

	// How wide the exit is, 1 as always: it goes a little too far and comes back.
	float getWidth(float age)
	{
		const float OVERSHOOT = 1.2f;
		const float t = clamp((age - LINE_UP) / (WIDE_OPEN - LINE_UP), 0.0f, 1.0f) - 1.0f;
		return 1.0f + t * t * ((OVERSHOOT + 1.0f) * t + OVERSHOOT);
	}
}

Exit::Exit(Level& level,
		   const Vec2i& position) : Object(level, 255)
{
	renderLayers = RL_MAIN | RL_EFFECT | RL_LIGHT;
	warpTo(position);
	flags = OF_FIXED;
	ghost = !level.isInEditor();

	// The editor's is there from the start, so nothing of the light is left.
	appearedAt = -static_cast<int>(ALL_OVER);

	// There can be only one.
	if(level.p_exit) level.removeObject(level.p_exit);
	level.p_exit = this;
}

Exit::~Exit()
{
}

void Exit::onRemove()
{
	level.p_exit = 0;
}

void Exit::updateSprites()
{
	// The exit. With enough diamonds it pulses.
	float alpha = 1.0f;
	if(level.getNumDiamondsCollected() >= level.getNumDiamondsNeeded()) alpha = 0.85f + 0.15f * cosf(static_cast<float>(level.counter) * 0.4f);
	sprites.add(Vec2i(224, 32), Vec4f(1.0f, 1.0f, 1.0f, alpha));
}

void Exit::appear()
{
	ghost = false;
	appearedAt = level.counter;
}

float Exit::getAge() const
{
	return static_cast<float>(level.counter - appearedAt) + level.getTickFraction();
}

// How bright the light is that shines out of the exit
float Exit::getGlare() const
{
	const float age = getAge();
	return ease(LINE_UP, WIDE_OPEN - 4.0f, age) * (1.0f - ease(GLARE_DIMS, GLARE_OVER, age));
}

// The exit as it widens, glowing itself and with a light in front of it
void Exit::renderExit(const Vec4f& color)
{
	const float age = getAge();
	const float width = getWidth(age);
	if(width <= 0.0f) return;

	Renderer& renderer = Renderer::inst();
	renderer.push();
	renderer.translate(8.0f * (1.0f - width), 0.0f);
	renderer.scale(width, 1.0f);
	Engine::inst().renderSprites(sprites, color);
	const float light = 1.0f - ease(EXIT_DIMS, EXIT_CLEAR, age);
	if(!shadowPass && light > 0.0f)
	{
		renderer.setBlend(BM_ADDITIVE);
		Engine::inst().renderSprites(sprites, fade(color, light));
		renderGlow(MIDDLE, 13.0f, fade(PALE, light));
		renderGlow(MIDDLE, 9.0f, fade(WHITE, light));
		renderer.setBlend(BM_NORMAL);
	}
	renderer.pop();
}

// What shines beyond the exit: the line, the rays, the glow and the motes
void Exit::renderLight() const
{
	const float age = getAge();
	Renderer& renderer = Renderer::inst();
	const RenderState before = renderer.state();
	renderer.setBlend(BM_ADDITIVE);

	// The line sinks back into the exit that it opens.
	const float line = ease(0.0f, 3.0f, age) * (1.0f - ease(LINE_GONE - 8.0f, LINE_GONE, age));
	if(line > 0.0f)
	{
		const float height = LINE_HEIGHT * ease(0.0f, LINE_UP - 1.0f, age) -
							 (LINE_HEIGHT - 16.0f) * ease(LINE_UP, LINE_GONE - 2.0f, age);
		renderLine(height, 12.0f, fade(WARM, 0.45f * line));
		renderLine(height, 5.5f, fade(PALE, 0.5f * line));
		renderLine(height, 2.6f, fade(WHITE, 0.6f * line));
	}

	const float glare = getGlare();
	if(glare > 0.0f)
	{
		// The rays turn slowly, every other one the other way. They begin a
		// little outside the middle, where all of them would add up.
		for(int i = 0; i < NUM_RAYS; i++)
		{
			const float way = i % 2 ? 1.0f : -1.0f;
			const float angle = TWO_PI * (static_cast<float>(i) + 0.6f * scatter(i, 0)) / static_cast<float>(NUM_RAYS) + 0.006f * way * age;
			const float spread = 0.05f + 0.08f * scatter(i, 1);
			const float length = RAY_LENGTH * (0.55f + 0.45f * scatter(i, 2)) * (0.9f + 0.1f * sinf(0.15f * age + 3.0f * static_cast<float>(i)));
			const Vec2f a(cosf(angle - spread), sinf(angle - spread));
			const Vec2f b(cosf(angle + spread), sinf(angle + spread));
			renderQuad(MIDDLE + RAY_START * b, MIDDLE + RAY_START * a, MIDDLE + length * a, MIDDLE + length * b,
					   fade(PALE, RAY_STRENGTH * glare), fade(PALE, 0.0f));
		}

		renderGlow(MIDDLE, 34.0f + 6.0f * glare, fade(WARM, 0.55f * glare));
		const float flash = glare * (1.0f - ease(WIDE_OPEN - 1.0f, WIDE_OPEN + 23.0f, age));
		if(flash > 0.0f) renderGlow(MIDDLE, 15.0f, fade(WHITE, 0.6f * flash));
	}

	// thinned out as the particles are
	const float density = 0.25f + 0.75f * Engine::inst().getParticleDensity();
	const int numMotes = static_cast<int>(density * static_cast<float>(NUM_MOTES));
	for(int i = 0; i < numMotes; i++)
	{
		const float born = MOTES_FROM + (MOTES_TO - MOTES_FROM) * scatter(i, 0);
		const float life = (age - born) / (35.0f + 30.0f * scatter(i, 1));
		if(life <= 0.0f || life >= 1.0f) continue;

		// Out of the middle, slower and slower, and up a little
		const float angle = TWO_PI * scatter(i, 2);
		const float reach = MOTE_REACH * (0.35f + 0.65f * scatter(i, 3)) * (1.0f - (1.0f - life) * (1.0f - life));
		const Vec2f position = MIDDLE + reach * Vec2f(cosf(angle), sinf(angle)) +
							   Vec2f(6.0f * scatter(i, 4) - 3.0f + 2.0f * sinf(5.0f * life + static_cast<float>(i)),
									 6.0f * scatter(i, 5) - 3.0f - 7.0f * life);
		const float twinkle = 0.65f + 0.35f * sinf(0.9f * age + 9.0f * static_cast<float>(i));
		const Vec4f color = fade(PALE, twinkle * sinf(0.5f * TWO_PI * powf(life, 0.6f)));
		const float half = scatter(i, 6) < 0.35f ? 1.0f : 0.5f;
		renderer.rect(position - Vec2f(half, half), position + Vec2f(half, half), color);
	}

	renderer.setBlend(before.blend);
}

void Exit::onRender(RenderLayer layer,
					const Vec4f& color)
{
	if(ghost) return;
	const float age = getAge();
	const bool appearing = age < ALL_OVER;
	if(layer == RL_MAIN)
	{
		if(appearing) renderExit(color);
		else Engine::inst().renderSprites(sprites, color);
	}
	else if(layer == RL_EFFECT)
	{
		if(appearing) renderLight();
	}
	else if(layer == RL_LIGHT)
	{
		level.renderShine(1.0f, (0.8f + 0.05f * glowJitter) * (appearing ? ease(0.0f, LINE_UP, age) : 1.0f));
		if(!appearing) return;

		// In night vision the line already lights up what is round it.
		const float bright = ease(0.0f, LINE_UP, age) * (1.0f - ease(GLARE_DIMS, GLARE_OVER, age));
		if(bright > 0.0f) level.renderShine(bright, 1.5f);
	}
}

void Exit::onUpdate()
{
	if(ghost) return;

	// Player here?
	Object* p_obj = level.getFrontObjectAt(position);
	if(p_obj == level.getActivePlayer())
	{
		// Level done.
		level.finished = true;
		Engine::inst().playSound("finished.ogg", false, 0.0f, 100);

		if(level.isInMenu())
		{
			p_obj->disappear(0.25f);
		}
	}
}
