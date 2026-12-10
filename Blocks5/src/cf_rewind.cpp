#include "pch.h"
#include "cf_rewind.h"
#include "engine.h"
#include "texture.h"

namespace
{
	// How long a rewind takes in seconds where the CRT settings' slider puts
	// it: at its lowest step, at the default of 50 (u_crt.cpp) and at the
	// top, in a straight line between each two. All that render() draws runs
	// on the crossfade's own clock, t from 0 to 1, so a shorter rewind is the
	// same one played faster.
	const float LOWEST_STEP = 0.01f;
	const float DEFAULT_SLIDER = 0.5f;
	const float SHORTEST_DURATION = 0.5f;
	const float DEFAULT_DURATION = 1.25f;
	const float FULL_DURATION = 1.65f;

	// The rewind in seconds that rewind.ogg, at 1.75, outlasts at its own
	// speed so the run-down is not cut off; its pitch is this over the
	// duration, so a shorter rewind sounds higher, as a faster tape does.
	const float NATIVE_DURATION = 1.5f;

	// How tall a strip is: a few rows, fine enough that the seam between the
	// two source images nowhere stands as a straight edge, and coarse enough
	// that 160 strips have to be drawn and not 480.
	const int STRIP_HEIGHT = 3;

	// How far the picture rolls over the whole effect, in picture heights: at
	// search speed the vertical hold cannot keep up. A whole number, so the
	// offset lands on zero exactly as the crossfade ends; at 6.5 the picture
	// would sit half a screen out and then jump. A distance, not a speed, so a
	// shorter rewind rolls faster: over a second and a half, seven heights
	// read as leisurely, ten as frantic.
	const float ROLL_SCREENS = 10.0f;

	// Over what part of the end the transport brakes and the vertical hold
	// locks again. Without it the garbled picture would stop with a cut.
	const float SETTLE = 0.18f;

	// Sideways offset per strip: the head meets the track at an angle, and
	// every line therefore starts a little early or a little late.
	const float TRACKING_JITTER = 2.5f;

	// And the same at the seam, where the two source images meet - the
	// tracking is at its worst there.
	const float SEAM_SHIFT = 16.0f;

	// How frayed the seam is, as a fraction of the picture height. A sharp
	// seam would show an edge travelling across the picture with the finished
	// new picture behind it - exactly what is to be hidden here.
	const float SEAM_WIDTH = 0.30f;

	// Noise bars: where the head lands between two tracks there is no picture
	// at all but snow. Always this many; the speed of the tape moves them.
	const int NOISE_BARS = 5;
	const int NOISE_BAR_MIN = 6;
	const int NOISE_BAR_MAX = 22;

	// The snow over the whole picture and the grey wash on top. The wash does
	// half the work: VHS carries colour on a separate low-frequency signal
	// that does not survive the search, so a picture in search is almost grey.
	const float SNOW_ALPHA = 0.16f;
	const float WASH_ALPHA = 0.22f;

	// Edge length of the noise image. A power of two, because it is tiled.
	const int NOISE_SIZE = 256;

	// drawSnow writes its texture coordinates in fractions of the image, so
	// the noise is drawn with the identity rather than with a texel scale.
	const Vec2f NOISE_TEXEL_SCALE(1.0f, 1.0f);

	// Where the recorder's on-screen display sits. Far enough in that the CRT
	// filter's curvature does not cut it off at the corner.
	const int OSD_X = 50;
	const int OSD_Y = 50;

	// How the 218x64 strip at (0,112) of misc.png divides: the word on the
	// left, the two triangles to its right. The height is the strip's full 64
	// rows; rows the lettering leaves empty draw nothing, so taller lettering
	// fits without a change here.
	const int OSD_TEXT_WIDTH = 162;
	const int OSD_ARROWS_WIDTH = 56;
	const int OSD_HEIGHT = 64;

	// How often the arrows switch over the whole effect: on, off and on again,
	// 0.55 seconds each at full length. Counted on the crossfade's clock, so
	// they begin visible and blink faster in a shorter rewind. A character
	// generator knows no crossfade: it switches.
	const int OSD_PHASES = 3;

	float wrap(float value, float range)
	{
		value = fmodf(value, range);
		return (value < 0.0f) ? value + range : value;
	}
}

float CF_Rewind::durationFor(float slider)
{
	// Not "slider <= 0", which a NaN would get past.
	if(!(slider > 0.0f)) return 0.0f;
	if(slider >= DEFAULT_SLIDER)
		return DEFAULT_DURATION + (FULL_DURATION - DEFAULT_DURATION) * (min(slider, 1.0f) - DEFAULT_SLIDER) / (1.0f - DEFAULT_SLIDER);
	return SHORTEST_DURATION + (DEFAULT_DURATION - SHORTEST_DURATION) * (max(slider, LOWEST_STEP) - LOWEST_STEP) / (DEFAULT_SLIDER - LOWEST_STEP);
}

CF_Rewind::CF_Rewind(float duration)
{
	p_osd = Manager<Texture>::inst().request("misc.png");

	// The transport's sound, played here so picture and sound cannot be had
	// separately; held to the range durationFor() gives.
	const float pitch = NATIVE_DURATION / clamp(duration, SHORTEST_DURATION, FULL_DURATION);
	Engine::inst().playSound("rewind.ogg", false, 0.0f, 100, false, pitch);

	// Snow, once and for all. Grey, not coloured: what the head picks up
	// between two tracks is noise with no colour carrier.
	unsigned char* p_pixels = new unsigned char[NOISE_SIZE * NOISE_SIZE * 3];
	for(int i = 0; i < NOISE_SIZE * NOISE_SIZE; i++)
	{
		const unsigned char v = static_cast<unsigned char>(randomInt() & 255);
		p_pixels[i * 3 + 0] = v;
		p_pixels[i * 3 + 1] = v;
		p_pixels[i * 3 + 2] = v;
	}

	// Nearest and repeating: snow has no soft edges, and a strip samples
	// more than one width of it.
	noiseID = Texture::createGLTexture(Vec2i(NOISE_SIZE, NOISE_SIZE), p_pixels, false, false, false);

	delete[] p_pixels;
}

CF_Rewind::~CF_Rewind()
{
	// The Engine deletes a crossfade only while the GL context still stands.
	Renderer::inst().deleteTexture(noiseID);
	if(p_osd) p_osd->release();
}

float CF_Rewind::rollDice(float min, float max) const
{
	return min + static_cast<float>(dice.rand(max - min));
}

int CF_Rewind::rollDice(int min, int max) const
{
	if(max <= min) return min;
	return min + static_cast<int>(dice.randInt(static_cast<MTRand::uint32>(max - min)));
}

void CF_Rewind::drawStrip(uint imageID,
						  int y,
						  int height,
						  int sourceY,
						  float shift) const
{
	// The texture coordinates are in pixels, as the image's state is sampled.
	const float top = static_cast<float>(y), bottom = static_cast<float>(y + height), right = static_cast<float>(screenSize.x);
	const Vec2f corners[4] = {Vec2f(0.0f, top), Vec2f(right, top), Vec2f(right, bottom), Vec2f(0.0f, bottom)};
	const float u0 = shift, u1 = shift + right;
	const float v0 = static_cast<float>(sourceY), v1 = static_cast<float>(sourceY + height);
	const Vec2f uvs[4] = {Vec2f(u0, v0), Vec2f(u1, v0), Vec2f(u1, v1), Vec2f(u0, v1)};
	Renderer::inst().quad(imageState(imageID), corners, uvs, Vec4f(1.0f, 1.0f, 1.0f, 1.0f));
}

void CF_Rewind::drawSnow(int y,
						 int height,
						 float alpha) const
{
	const float u = rollDice(0.0f, 1.0f);
	const float v = rollDice(0.0f, 1.0f);
	const float du = static_cast<float>(screenSize.x) / static_cast<float>(NOISE_SIZE);
	const float dv = static_cast<float>(height) / static_cast<float>(NOISE_SIZE);

	Renderer& renderer = Renderer::inst();
	const float top = static_cast<float>(y), bottom = static_cast<float>(y + height), right = static_cast<float>(screenSize.x);
	const Vec2f corners[4] = {Vec2f(0.0f, top), Vec2f(right, top), Vec2f(right, bottom), Vec2f(0.0f, bottom)};
	const Vec2f uvs[4] = {Vec2f(u, v), Vec2f(u + du, v), Vec2f(u + du, v + dv), Vec2f(u, v + dv)};
	// Declared as tiling, because it does: the strip runs over more than one
	// width of the noise and GL_REPEAT wraps it.
	const TextureRef noise(noiseID, NOISE_TEXEL_SCALE, Vec2f(0.0f, 0.0f), true);
	renderer.quad(RenderState(noise, renderer.state().blend), corners, uvs, Vec4f(1.0f, 1.0f, 1.0f, alpha));
}

/* Why a rewind: a restart jumps from the current state to the beginning with
   nothing in between, and a recorder in picture search does the same and is
   forgiven. Its tape runs faster than the head can follow a track, so every
   strip of the picture is read from a different place on the tape - a
   different moment - and strips of two pictures side by side are what a
   recorder really puts out. The rest follows: snow where the head crosses
   between tracks, a picture that rolls because the vertical hold cannot keep
   up, lines slipped sideways by the head's angle, and a grey wash because the
   colour does not survive the speed.

   The on-screen display must NOT jitter: it comes from the recorder's
   character generator, mixed in behind the tape path, and that one steady
   thing is what makes the garbled picture read as a machine. */
void CF_Rewind::render(float t,
					   uint oldImageID,
					   uint newImageID)
{
	Engine& engine = Engine::inst();
	Renderer::inst().setBlend(BM_NORMAL);

	// The tape spins up and brakes again.
	const float eased = t * t * (3.0f - 2.0f * t);
	const float roll = eased * ROLL_SCREENS * screenSize.y;

	// And at the end the picture settles: tracking, snow and wash go back
	// while the tape coasts to a stop.
	const float settle = clamp((1.0f - t) / SETTLE, 0.0f, 1.0f);

	// The seam travels up through the picture: the tape runs backwards. Over
	// SEAM_WIDTH chance decides, to keep it from being an edge.
	const float seam = (1.0f + SEAM_WIDTH) * (1.0f - t) - 0.5f * SEAM_WIDTH;

	for(int y = 0; y < screenSize.y; y += STRIP_HEIGHT)
	{
		const int height = min(STRIP_HEIGHT, screenSize.y - y);
		const float where = static_cast<float>(y) / screenSize.y;

		// Above and below the seam the answer is clear, in between it is not.
		const float distance = (where - seam) / SEAM_WIDTH;
		const bool useNew = (distance + rollDice(-0.5f, 0.5f) > 0.0f);

		// How bad the tracking is here: worst at the seam.
		const float closeness = clamp(1.0f - fabsf(distance), 0.0f, 1.0f);
		const float shift = settle * (rollDice(-TRACKING_JITTER, TRACKING_JITTER)
									 + closeness * rollDice(-SEAM_SHIFT, SEAM_SHIFT));

		// The row this strip shows. Wrapped by hand and not left to the
		// texture's GL_REPEAT: the picture fills only 480 of the 512 rows,
		// the rest of the power of two has never been written.
		const int sourceY = static_cast<int>(wrap(y + roll, static_cast<float>(screenSize.y)));
		const int overlap = sourceY + height - screenSize.y;

		const uint imageID = useNew ? newImageID : oldImageID;
		if(overlap <= 0) drawStrip(imageID, y, height, sourceY, shift);
		else
		{
			// This is exactly where a recorder has its head switching
			// point: the end of one video field and the start of the
			// next, with a torn strip in between. Hence both halves
			// separately, with different offsets.
			drawStrip(imageID, y, height - overlap, sourceY, shift);
			drawStrip(imageID, y + height - overlap, overlap, 0,
					  shift + settle * rollDice(-SEAM_SHIFT, SEAM_SHIFT));
		}
	}

	// --- Noise ------------------------------------------------------------
	// The bars travel downward and are fully opaque: no picture lies there.
	for(int i = 0; i < NOISE_BARS; i++)
	{
		const float speed = 0.6f + 0.5f * i;
		const int height = rollDice(NOISE_BAR_MIN, NOISE_BAR_MAX);
		const int y = static_cast<int>(wrap((static_cast<float>(i) / NOISE_BARS + eased * speed)
											* screenSize.y, static_cast<float>(screenSize.y)));
		drawSnow(y, min(height, screenSize.y - y), settle);
	}

	// And the snow over everything, added.
	Renderer::inst().setBlend(BM_ADDITIVE);
	drawSnow(0, screenSize.y, settle * SNOW_ALPHA);
	Renderer::inst().setBlend(BM_NORMAL);

	// --- The grey wash -----------------------------------------------------
	drawColor(Vec4f(0.62f, 0.63f, 0.60f, settle * WASH_ALPHA));

	// --- The on-screen display ---------------------------------------------
	// Not part of the tape, so it never fades and takes no part in settle.
	// The word stands throughout; the arrows blink hard, and t of 1 belongs
	// to the last phase rather than starting one more.
	if(p_osd)
	{
		engine.renderSprite(p_osd, Vec2i(OSD_X, OSD_Y), Vec2i(0, 112),
							Vec2i(OSD_TEXT_WIDTH, OSD_HEIGHT), Vec4f(1.0f));

		if(min(static_cast<int>(t * static_cast<float>(OSD_PHASES)), OSD_PHASES - 1) % 2 == 0)
		{
			engine.renderSprite(p_osd, Vec2i(OSD_X + OSD_TEXT_WIDTH, OSD_Y),
								Vec2i(OSD_TEXT_WIDTH, 112),
								Vec2i(OSD_ARROWS_WIDTH, OSD_HEIGHT), Vec4f(1.0f));
		}
	}
}
