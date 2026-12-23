#include "pch.h"
#include "teleportspiral.h"
#include "sprite.h"
#include "texture.h"
#include "engine.h"

namespace
{
	const float TWO_PI = 6.2831853f;

	// The spiral, in pixels and turns. All of it is taste. LIFT is how far it
	// has risen by the end and LIFT_FROM the share of the way it spends on the
	// cell first, so that the winding can be seen. SPIN is how often it turns
	// round meanwhile. BAND is half the width of the wound picture, 8 being
	// the flat one's, and TILT how far one looks down on it: at 0 it is seen
	// exactly from the side and its coils lose their depth.
	const float LENGTH = 160.0f;
	const float LIFT = 150.0f;
	const float LIFT_FROM = 0.3f;
	const float COILS = 1.6f;
	const float SPIN = 2.0f;
	const float RADIUS = 11.0f;
	const float BAND = 6.5f;
	const float TILT = 0.32f;

	// It fades out over these heights, so that it does not cross the whole
	// level, and altogether from FADE_FROM of the way on. The lower that is,
	// the more of the way it can be seen through.
	const float FADE_LOW = 170.0f;
	const float FADE_HIGH = 280.0f;
	const float FADE_FROM = 0.2f;

	// How much of the wound picture's opacity is gone at its top
	const float TOP_FADE = 0.75f;

	// The beams: how strong they are, in normal light and in night vision, how
	// much white there is in the middle, their width in pixels, the height at
	// which they have faded out, and the shares of the whole teleport, both
	// ways taken together, in which they grow to that width and light up. They
	// go the same way they came.
	const float BEAM_STRENGTH = 0.75f;
	const float BEAM_CORE = 0.5f;
	const float BEAM_WIDTH = 8.0f;
	const float BEAM_HEIGHT = 240.0f;
	const float BEAM_GROWN = 0.25f;
	const float BEAM_LIT = 0.1f;

	// How far it shines in night vision, as a multiple of its width: enough to
	// light the coils round it
	const float BEAM_SHINE = 6.0f;

	// The dust in a beam: how many motes float in it at any time and the share
	// of the whole teleport each is seen for, how fast they rise or come down,
	// in pixels for the whole teleport, and the share of it they take to pick
	// that up or to lose it. MOTE_SPREAD is how far from the middle they get,
	// in widths of the beam, and MOTE_DRIFT how far up and down, in pixels.
	const int NUM_MOTES = 36;
	const float MOTE_LIFE = 0.45f;
	const float MOTE_SPEED = 133.0f;
	const float MOTE_TURN = 0.1f;
	const float MOTE_SPREAD = 0.6f;
	const float MOTE_DRIFT = 7.0f;

	// The swirl of star dust on the floor: how many grains, and the shares of
	// the way up over which each is seen and by which the last sets off. They
	// come in from between SWIRL_NEAR and SWIRL_FAR pixels, in arms this wide
	// (in radians), and turn round the beam SWIRL_WIND times on the way, while
	// the arms themselves turn SWIRL_SPIN times in all of it.
	const int NUM_GRAINS = 320;
	const float GRAIN_LIFE = 0.55f;
	const float GRAIN_LAST = 0.45f;
	const int SWIRL_ARMS = 2;
	const float SWIRL_ARM = 1.1f;
	const float SWIRL_NEAR = 24.0f;
	const float SWIRL_FAR = 30.0f;
	const float SWIRL_WIND = 1.1f;
	const float SWIRL_SPIN = 0.8f;

	// Where a grain is at its brightest and where it begins to fade, as shares
	// of its way to the beam. The fade takes all of the rest, since a bright
	// grain that goes out quickly is seen to vanish.
	const float GRAIN_BRIGHT = 0.8f;
	const float GRAIN_FADES = 0.6f;

	// The share of the way back by which a target that was taken has lost the
	// light of the sparks
	const float SPARK_SHINE = 0.7f;

	// The mesh: ROWS along the picture, enough for the coils to look round.
	const int ROWS = 64;
	const int COLUMNS = 2;

	// How many sparkles set off along the way, and the share of it each lasts.
	const int NUM_SPARKLES = 30;
	const float SPARKLE_LIFE = 0.38f;

	// The two colours of the teleporter's picture
	const Vec4f ORANGE(1.0f, 0.5f, 0.12f, 1.0f);
	const Vec4f VIOLET(0.45f, 0.35f, 1.0f, 1.0f);

	// The star dust's, far out, on the way in and where it is brightest
	const Vec4f GRAIN_OUTSIDE(0.3f, 0.15f, 0.9f, 1.0f);
	const Vec4f GRAIN_BETWEEN(0.75f, 0.55f, 1.0f, 1.0f);
	const Vec4f GRAIN_INSIDE(1.0f, 0.95f, 0.9f, 1.0f);

	// 0 at from, 1 at to, eased at both ends
	float ease(float from, float to, float x)
	{
		const float f = (x - from) / (to - from);
		if(f <= 0.0f) return 0.0f;
		if(f >= 1.0f) return 1.0f;
		return f * f * (3.0f - 2.0f * f);
	}

	// A number in [0, 1) that is always the same for the same sparkle, since a
	// render may not draw from the random generator.
	float scatter(int sparkle, int what)
	{
		const float h = sinf(static_cast<float>(sparkle * 7 + what) * 12.9898f) * 43758.5453f;
		return h - floorf(h);
	}

	// How far the dust has moved up by then, in pixels, beside its drifting,
	// when it goes the one way (1 up, -1 down, 0 neither) in the first half of
	// the teleport and the other in the second. The change takes a while.
	float getDustLift(float done, float leaving, float arriving)
	{
		if(done <= 0.5f) return MOTE_SPEED * leaving * done;
		const float t = done - 0.5f;
		const float change = arriving - leaving;
		const float turn = MOTE_TURN * fabsf(change);
		const float turned = t < turn ? 0.5f * t * t / turn : t - 0.5f * turn;
		return MOTE_SPEED * (leaving * done + change * turned);
	}

	// A 16x16 picture of the particle sheet about its centre, added on
	void renderParticle(Texture* p_particles, const Vec2f& texel, const Vec2f& position,
						float size, float rotation, const Vec4f& color)
	{
		const float c = 8.0f * size * cosf(rotation);
		const float s = 8.0f * size * sinf(rotation);
		const Vec2f corners[4] = {position + Vec2f(s - c, -s - c), position + Vec2f(c + s, s - c),
								  position + Vec2f(c - s, s + c), position + Vec2f(-c - s, c - s)};
		const Vec2f uvs[4] = {texel, texel + Vec2f(16.0f, 0.0f), texel + Vec2f(16.0f, 16.0f), texel + Vec2f(0.0f, 16.0f)};
		Renderer::inst().quad(RenderState(p_particles->ref(), BM_ADDITIVE), corners, uvs, color);
	}

	// A square of one pixel, which covers exactly one wherever it stands and so
	// does not flicker as it moves, under the current blend
	void renderGrain(const Vec2f& position, const Vec4f& color)
	{
		const Vec2f corners[4] = {position, position + Vec2f(1.0f, 0.0f), position + Vec2f(1.0f, 1.0f), position + Vec2f(0.0f, 1.0f)};
		const Vec4f colors[4] = {color, color, color, color};
		Renderer::inst().quad(corners, colors);
	}

	// An upright beam on the cell with this corner, under the current blend. It
	// is soft to the sides and fades out upwards.
	void renderTube(const Vec2f& corner, float width, const Vec4f& color)
	{
		// Cut into pieces, because a single quad's two triangles could not
		// fade to the sides and to the top at once. Below the foot, which
		// stands in the middle of the teleporter, a half circle ends it as it
		// would a cylinder.
		const int PIECES = 8;
		const int ARC_PIECES = 12;
		const Vec2f foot = corner + Vec2f(8.0f, 8.0f);
		const float radius = 0.5f * width;
		const Vec4f none(color.r, color.g, color.b, 0.0f);

		Renderer& renderer = Renderer::inst();
		for(int piece = 0; piece < PIECES; piece++)
		{
			const float low = static_cast<float>(piece) / static_cast<float>(PIECES);
			const float high = static_cast<float>(piece + 1) / static_cast<float>(PIECES);
			const float bottom = -low * BEAM_HEIGHT;
			const float top = -high * BEAM_HEIGHT;
			Vec4f below = color;
			Vec4f above = color;
			below.a *= 1.0f - low * low;
			above.a *= 1.0f - high * high;

			for(int side = -1; side <= 1; side += 2)
			{
				const float edge = radius * static_cast<float>(side);
				const Vec2f corners[4] = {foot + Vec2f(0.0f, top), foot + Vec2f(edge, top),
										  foot + Vec2f(edge, bottom), foot + Vec2f(0.0f, bottom)};
				const Vec4f cornerColors[4] = {above, none, none, below};
				renderer.quad(corners, cornerColors);
			}
		}

		for(int piece = 0; piece < ARC_PIECES; piece++)
		{
			const float a = 0.5f * TWO_PI * static_cast<float>(piece) / static_cast<float>(ARC_PIECES);
			const float b = 0.5f * TWO_PI * static_cast<float>(piece + 1) / static_cast<float>(ARC_PIECES);
			const Vec2f positions[3] = {foot, foot + radius * Vec2f(cosf(a), sinf(a)), foot + radius * Vec2f(cosf(b), sinf(b))};
			const Vec4f colors[3] = {color, none, none};
			renderer.triangles(positions, colors, 3);
		}
	}
}

TeleportSpiral::TeleportSpiral(float teleporting,
							   bool failed)
{
	gone = min(1.0f, fabsf(teleporting));
	way = teleporting < 0.0f ? -1.0f : 1.0f;
	this->failed = failed && way < 0.0f;
	wound = ease(0.04f, 0.5f, gone);
	length = 16.0f + (LENGTH - 16.0f) * ease(0.0f, 0.55f, gone);
	const float rising = max(0.0f, (gone - LIFT_FROM) / (1.0f - LIFT_FROM));
	lift = LIFT * rising * rising;
}

// Where a point of the picture goes: across runs from -1 to 1 over the cell,
// along from 0 at its bottom to 1 at its top. The picture is a band laid round
// an upright cylinder, which starts out flat and facing the viewer. facing is
// 1 where the band's outside is turned to the viewer and -1 where its inside
// is, depth how far the point stands in front of the cylinder's axis.
Vec2f TeleportSpiral::getPoint(float across,
							   float along,
							   float* p_facingOut,
							   float* p_depthOut) const
{
	// Turned against its winding, so that the coils travel the way it does.
	// Seen from above it always turns clockwise, as the teleporter's swirl
	// does, which takes the mirrored winding on the way down.
	const float angle = way * TWO_PI * (COILS * wound * along - SPIN * powf(gone, 1.5f));
	const float c = cosf(angle);
	const float s = sinf(angle);
	const float radius = RADIUS * wound;
	const float half = 8.0f + (BAND - 8.0f) * wound;

	// The band is as wide as half says at right angles to the way it runs, and
	// the steeper that is, the more of the width lies level.
	const float round = way * TWO_PI * COILS * wound * radius;
	const float run = sqrtf(round * round + length * length);
	const float level = across * half * length / run;
	const float drop = across * half * round / run;

	const float depth = radius * c - level * s;
	*p_facingOut = c;
	*p_depthOut = depth;
	return Vec2f(8.0f + radius * s + level * c,
				 16.0f - lift - along * length + drop + TILT * wound * depth);
}

float TeleportSpiral::getAlpha(float height) const
{
	return (1.0f - ease(FADE_FROM, 1.0f, gone)) * (1.0f - ease(FADE_LOW, FADE_HIGH, height));
}

void TeleportSpiral::renderSprites(const Sprites& sprites,
								   const Vec4f& color) const
{
	static std::vector<Vertex> back;
	static std::vector<Vertex> front;
	back.clear();
	front.clear();

	for(int i = 0; i < sprites.getCount(); i++)
	{
		const Sprite& sprite = sprites[i];
		const Vec2f offset = static_cast<Vec2f>(sprite.offset);
		const Vec2f size = static_cast<Vec2f>(sprite.size);
		const Vec2f half = size * 0.5f;
		const float a = sprite.rotation * (TWO_PI / 360.0f);
		const float c = cosf(a);
		const float s = sinf(a);

		// The mesh lies over the sprite's square as it stands on the cell, and
		// each corner is turned back into the picture from there. Turned with
		// the sprite, its rows would run across the band rather than along it.
		Vertex rows[2][COLUMNS + 1];
		for(int y = 0; y <= ROWS; y++)
		{
			Vertex* const p_row = rows[y & 1];
			const Vertex* const p_last = rows[(y & 1) ^ 1];
			float facing = 0.0f;

			for(int x = 0; x <= COLUMNS; x++)
			{
				const Vec2f d = Vec2f(static_cast<float>(x) / static_cast<float>(COLUMNS),
									  1.0f - static_cast<float>(y) / static_cast<float>(ROWS)) * size - half;
				const Vec2f p = offset + half + d;
				const float across = (p.x - 8.0f) / 8.0f;
				const float along = (16.0f - p.y) / 16.0f;

				Vec2f texel = Vec2f(c * d.x + s * d.y, c * d.y - s * d.x) + half;
				texel = Vec2f(min(size.x, max(0.0f, texel.x)), min(size.y, max(0.0f, texel.y)));
				if(sprite.mirrorX) texel.x = size.x - texel.x;

				// Lit from the viewer's side: the outside brighter than the
				// inside, the middle of the band than its edges.
				float depth;
				Vertex& v = p_row[x];
				v.position = getPoint(across, along, &facing, &depth);
				v.uv = static_cast<Vec2f>(sprite.positionOnTexture) + texel;
				const float lit = 0.85f + (facing > 0.0f ? 0.4f : 0.3f) * facing - 0.18f * across * across + 0.012f * depth;
				const float light = 1.0f + wound * (lit - 1.0f);
				v.color = color * sprite.color * Vec4f(light, light, light, getAlpha(16.0f - v.position.y) * (1.0f - TOP_FADE * wound * along));
			}

			if(!y) continue;

			// Nothing depth-tests, so the far halves of the coils go first.
			std::vector<Vertex>& out = facing < 0.0f ? back : front;
			for(int x = 0; x < COLUMNS; x++)
			{
				if(p_row[x].color.a <= 0.0f && p_last[x].color.a <= 0.0f) continue;
				out.push_back(p_row[x]);
				out.push_back(p_row[x + 1]);
				out.push_back(p_last[x + 1]);
				out.push_back(p_last[x]);
			}
		}
	}

	Renderer& renderer = Renderer::inst();
	const RenderState state = renderer.state();
	if(!back.empty() && (sprites.getCoils() & Sprites::COILS_BEHIND)) renderer.quads(state, &back[0], static_cast<uint>(back.size()));
	if(!front.empty() && (sprites.getCoils() & Sprites::COILS_BEFORE)) renderer.quads(state, &front[0], static_cast<uint>(front.size()));
}

// The share of the whole teleport that is over, both ways taken together
float TeleportSpiral::getDone() const
{
	return way > 0.0f ? 0.5f * gone : 1.0f - 0.5f * gone;
}

void TeleportSpiral::getBeam(Cell cell,
							 float* p_widthOut,
							 float* p_lightOut) const
{
	// Where the target was taken, its beam starts to go as the sparks appear.
	const float done = getDone();
	const float end = failed && cell == TARGET ? 0.5f + BEAM_GROWN : 1.0f;
	const float grown = min(done, end - done);
	*p_widthOut = 1.0f + (BEAM_WIDTH - 1.0f) * ease(0.0f, BEAM_GROWN, grown);
	*p_lightOut = ease(0.0f, BEAM_LIT, grown);
}

void TeleportSpiral::renderBeam(Cell cell,
								const Vec2f& corner,
								float alpha) const
{
	float width, light;
	getBeam(cell, &width, &light);
	light *= BEAM_STRENGTH * alpha;
	if(light <= 0.0f) return;

	// A violet haze, an orange beam in it and a white core. The haze covers
	// rather than adds, since violet added to a sandy floor comes out as pink.
	Renderer& renderer = Renderer::inst();
	const BlendMode blend = renderer.state().blend;
	renderer.setBlend(BM_NORMAL);
	renderTube(corner, 2.0f * width, Vec4f(0.42f, 0.28f, 1.0f, 0.8f * light));
	renderer.setBlend(BM_ADDITIVE);
	renderTube(corner, 1.4f * width, Vec4f(ORANGE.r, ORANGE.g, ORANGE.b, 0.5f * light));
	renderTube(corner, width, Vec4f(1.0f, 1.0f, 1.0f, BEAM_CORE * light));
	renderer.setBlend(blend);
}

void TeleportSpiral::renderBeamLight(Cell cell,
									 const Vec2f& corner,
									 float intensity) const
{
	float width, light;
	getBeam(cell, &width, &light);
	renderTube(corner, BEAM_SHINE * width, Vec4f(1.0f, 1.0f, 1.0f, BEAM_STRENGTH * intensity * light));
}

void TeleportSpiral::renderDust(Cell cell,
								const Vec2f& corner,
								float alpha) const
{
	float width, light;
	getBeam(cell, &width, &light);
	light *= alpha;
	if(light <= 0.0f) return;

	// thinned out as the sparkles are
	const float density = 0.25f + 0.75f * Engine::inst().getParticleDensity();
	const float done = getDone();

	// Which way it moves in the two halves of the teleport, 1 being up. At the
	// target it only drifts until the object has got in there.
	const float leaving = cell == START ? 1.0f : 0.0f;
	const float arriving = cell == START ? (failed ? -1.0f : 1.0f) : (failed ? 0.0f : -1.0f);
	const float lift = getDustLift(done, leaving, arriving);

	Renderer& renderer = Renderer::inst();
	const BlendMode blend = renderer.state().blend;
	renderer.setBlend(BM_ADDITIVE);
	for(int i = 0; i < NUM_MOTES; i++)
	{
		if(scatter(i, 0) >= density) continue;

		// One follows the other in the same place of the count, each with
		// numbers of its own, and the two beams have different ones. Doubled,
		// because scatter() keeps only seven apart from the next one's.
		const float lives = done / MOTE_LIFE + scatter(i, 1);
		const float life = floorf(lives);
		const float age = lives - life;
		const int mote = 2 * (i + NUM_MOTES * (2 * static_cast<int>(life) + (cell == START ? 1 : 0)));

		// It wanders on two waves each way that never meet in the same place
		// twice, and since the waves are bounded, it stays in the beam.
		const float t = TWO_PI * done;
		const float x = 0.6f * sinf((1.0f + scatter(mote, 3)) * t + TWO_PI * scatter(mote, 4)) +
						0.4f * sinf((2.0f + scatter(mote, 5)) * t + TWO_PI * scatter(mote, 6));
		const float y = 0.6f * sinf((1.0f + scatter(mote, 7)) * t + TWO_PI * scatter(mote, 8)) +
						0.4f * sinf((2.0f + scatter(mote, 9)) * t + TWO_PI * scatter(mote, 10));

		// Seen from its birth on, wherever the others have got by then
		const float height = 0.9f * BEAM_HEIGHT * scatter(mote, 2) + MOTE_DRIFT * y +
							 lift - getDustLift(done - age * MOTE_LIFE, leaving, arriving);
		const float a = light * sinf(0.5f * TWO_PI * age) * (0.45f + 0.55f * scatter(mote, 11)) *
						(1.0f - height / BEAM_HEIGHT) * ease(-4.0f, 8.0f, height);
		if(a <= 0.0f) continue;

		renderGrain(corner + Vec2f(8.0f + MOTE_SPREAD * width * x, 8.0f - height), Vec4f(1.0f, 0.95f, 0.85f, a));
	}
	renderer.setBlend(blend);
}

void TeleportSpiral::renderSwirl(float alpha) const
{
	// Only a beam that takes something away draws the dust in. By the end of
	// the way up the last grain has got there, so nothing is cut short.
	if(way < 0.0f) return;

	// thinned out as the sparkles are
	const float density = 0.25f + 0.75f * Engine::inst().getParticleDensity();
	const float spin = TWO_PI * SWIRL_SPIN * gone;

	Renderer& renderer = Renderer::inst();
	const BlendMode blend = renderer.state().blend;
	renderer.setBlend(BM_NORMAL);
	for(int i = 0; i < NUM_GRAINS; i++)
	{
		if(scatter(i, 0) >= density) continue;

		// As in renderDust(), but counted along the way up. in is 0 far out
		// and 1 at the beam.
		const float lives = gone / GRAIN_LIFE + scatter(i, 1);
		const float life = floorf(lives);
		const float in = lives - life;
		const float from = gone - in * GRAIN_LIFE;
		if(from < 0.0f || from > GRAIN_LAST) continue;
		const int grain = 2 * (i + NUM_GRAINS * static_cast<int>(life));

		// clockwise, as the teleporter's own swirl
		const float arm = TWO_PI * static_cast<float>(i % SWIRL_ARMS) / static_cast<float>(SWIRL_ARMS);
		const float angle = arm + SWIRL_ARM * (scatter(grain, 3) - 0.5f) + spin + TWO_PI * SWIRL_WIND * in * in;
		const float outside = SWIRL_NEAR + (SWIRL_FAR - SWIRL_NEAR) * scatter(grain, 2);
		const float radius = 2.0f + (outside - 2.0f) * (1.0f - powf(in, 1.4f));

		const float bright = min(2.0f, 2.0f * in / GRAIN_BRIGHT);
		Vec4f color = bright < 1.0f ? GRAIN_OUTSIDE + (GRAIN_BETWEEN - GRAIN_OUTSIDE) * bright
									: GRAIN_BETWEEN + (GRAIN_INSIDE - GRAIN_BETWEEN) * (bright - 1.0f);
		color.a = alpha * ease(0.0f, 0.25f, in) * (1.0f - ease(GRAIN_FADES, 1.0f, in));
		renderGrain(Vec2f(8.0f + radius * cosf(angle), 8.0f + radius * sinf(angle)), color);
	}
	renderer.setBlend(blend);
}

float TeleportSpiral::getShine() const
{
	return 1.0f - ease(0.0f, 1.0f, gone);
}

float TeleportSpiral::getSparkShine() const
{
	return failed ? 1.0f - ease(0.0f, SPARK_SHINE, 1.0f - gone) : 0.0f;
}

void TeleportSpiral::renderSparkles(Texture* p_particles,
									float alpha,
									bool front) const
{
	// As ParticleSystem::addParticle() thins out: a quarter are always there.
	const float density = 0.25f + 0.75f * Engine::inst().getParticleDensity();

	for(int i = 0; i < NUM_SPARKLES; i++)
	{
		if(scatter(i, 0) >= density) continue;

		const float from = 0.02f + 0.6f * (static_cast<float>(i) + scatter(i, 1)) / static_cast<float>(NUM_SPARKLES);
		const float age = (gone - from) / SPARKLE_LIFE;
		if(age <= 0.0f || age >= 1.0f) continue;

		const float angle = TWO_PI * (scatter(i, 2) - way * 1.3f * age);
		const float depth = cosf(angle);
		if((depth >= 0.0f) != front) continue;

		const float radius = 14.0f + 7.0f * scatter(i, 3);
		const float height = lift + length * scatter(i, 4) + 6.0f * age;
		const Vec2f position(8.0f + radius * sinf(angle), 16.0f - height + TILT * radius * depth);
		const float twinkle = 0.65f + 0.35f * sinf(TWO_PI * (4.0f * age + scatter(i, 5)));
		const float a = alpha * sinf(0.5f * TWO_PI * age) * (0.75f + 0.25f * depth) * min(1.0f, 0.25f + 1.3f * getAlpha(height));

		const Vec4f& glow = i & 1 ? ORANGE : VIOLET;
		renderParticle(p_particles, Vec2f(32.0f, 32.0f), position, 0.5f * twinkle, 0.0f,
					   Vec4f(glow.r, glow.g, glow.b, 0.8f * a));
		renderParticle(p_particles, Vec2f(0.0f, 32.0f), position, 0.12f + (0.3f + 0.1f * depth) * twinkle,
					   3.0f * age + static_cast<float>(i), Vec4f(1.0f, 0.95f, 0.9f, a));
	}
}
