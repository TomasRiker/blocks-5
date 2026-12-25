#include "pch.h"
#include "u_crt.h"
#include "glextensions.h"
#include "texture.h"

/* A monitor from the nineties, drawn in the present pass.

   No thresholds and no edge detection, only smooth functions of the source
   colour and the position, so moving the input by 1 moves the output by about
   1. An edge-directed filter's step() decisions flip when a semi-transparent
   dialog moves a colour by 1/255, and the picture flickers.

   WHICH MONITOR is one number, SCANLINE_PERIOD. Gaps between the lines belong
   to 240p: a console drew 240 lines into a 480-line raster and the phosphor
   between them stayed dark. A VGA monitor at 640x480 drew all 480 lines with
   overlapping beam profiles and had no gaps. 1.0 renders that monitor, the
   honest reference for a 640x480 Windows game; 2.0 pretends 240 lines arrive
   and gives the console look most people mean by "CRT". At period 1 and a 2x
   window both output rows of a line sit equally far from its centre, so no
   stripe shows while the crawl rests and the stripes pulse as it moves: only
   period 2 gives steady structure at 2x. The scan-line slider fades the
   effect in; the period decides which effect.

   RESOLUTION. The factor is rarely one to build on: the default window is 2x
   (1280x960) on 1080p and 1440p and 3x from 1600p, but fullscreen, where the
   Release build starts, fills a 1080p screen at 2.25x. So the mask sits in
   the output raster, not the source raster, as a real shadow mask belongs to
   the glass, and stays equally fine at every factor.

   DISTORTION. The mapping runs from output to source pixel, the direction a
   fragment shader asks in, with both in -1..1 from the picture's centre:

       src.x = out.x * (1 + a*out.y^2)
       src.y = out.y * (1 + b*out.x^2)

   Only the corners move out; the edge midpoints stay put. That is what
   getOverscan() is for: without it the picture reaches the last output row
   at the edge midpoints, and what the shader draws outside the picture - the
   raster's soft edge, the convergence fringe - has nowhere to go. At
   curvature 0 it is 0 and the picture covers exactly what the other filters
   cover (measured: zero shift in either axis against sharp-fit).

   warpToSource()/warpToOutput() repeat the mapping in C++ for the mouse, the
   inverse as a fixed-point iteration; change one and change the other.

   COST. The filter runs on every output pixel of every frame, and the slowest
   chip it has to serve is the graphics unit of a laptop from 2010, where a
   pow() goes eight rounds through a slow unit of its own and a texture read is
   no bargain either. So:

   - Light is added up in a scale that needs no pow(), see CRT_GAMMA_IN: a
     colour comes in as a square and goes out as a square root.
   - What is the same for the whole picture is worked out once, in present(),
     and handed over ready to multiply with. Curves the shader needs at every
     pixel (the beam's profile, the output gamma) are fitted there with
     polynomials, from the constants below.
   - The halation is drawn first, into a texture of half the size (prepare()),
     and costs the filter itself one read.
   - The switching off is a build of the shader of its own (TURN_OFF), so that
     a running game does not even ask about it.

   Compiled by Mesa for that chip (Ironlake), a pixel in the middle of the
   picture takes 165 instructions, 3 square roots and 5 texture reads. On a
   software rasterizer one present takes three times as long as sharp-fit's,
   the halation included.

   No #version: the source compiles as GLSL 110 on the desktop and as GLSL ES
   100, which has no array constants and no loops with a variable bound. */

/* Numbers the shader and C++ both need, written once: stringified into the
   shader and read as floats beside it, so the two cannot drift apart. No f
   suffix, since the same characters compile as GLSL, which has none. */

/* Gamma. A tube had about 2.4, so a colour's light is its 2.4th power, and
   light is what the shader has to add up, or the halo turns into grey haze.

   It adds up light^(2 / GAMMA_IN) instead, which for a colour from the picture
   is its square. A factor on the light, such as the mask's or the vignette's,
   becomes that factor to the same power (lightFactor()), and that is exact.
   Sums are not: where two colours mix, between two rows or with the halo, the
   result is a little off, by up to 12 of 255 in the middle of an edge between
   black and white. Everything here that is not exact, the polynomials, the
   halation's half size and the shared reads included, puts a finished frame off
   by 1 on average, and by some 20 at one value in a thousand. */
#define CRT_GAMMA_IN 2.4
/* Switching off: when the picture has collapsed to a line, as a share of
   U_Crt::TURN_OFF_SECONDS. Explained at the shader's other OFF_* constants. */
#define CRT_OFF_V_END 0.30
#define CRT_STR2(x) #x
#define CRT_STR(x) CRT_STR2(x)

namespace
{
	/* ------------------------------------------------------------------ */
	/* Tuning constants. Everything that gives this filter its character. */
	/* ------------------------------------------------------------------ */

	/* Which tube, see the top of the file: 1.0 a VGA monitor, no steady
	   stripes at 2x; 2.0 the 240-line console look. Values between look like
	   a fault. */
	const float SCANLINE_PERIOD = 2.0f;

	/* Width of the electron beam, in line pitches. Smaller = narrower beam =
	   deeper and harder stripes. 0.5 is strong, 0.8 gentle. */
	const float BEAM_WIDTH = 0.55f;

	/* How dark the stripes of the mask that are not currently excited become.
	   0 = no mask, 1 = the other two channels fully off (far too much). 0.3 is
	   plainly visible without colours tipping over. The mask itself is a
	   stripe mask, one output pixel red, one green, one blue; at 2x it beats
	   against the source raster (period 2) into a pattern of period 6. */
	const float MASK_STRENGTH = 0.30f;

	/* Halation: light scatters in the glass and comes back as a soft halo.
	   This is how much of it a point gets back that has nothing but white
	   around it, with the Bloom slider at full. Threshold and radii are in
	   the halation's shader. */
	const float BLOOM_STRENGTH = 0.31f;

	/* Horizontal bandwidth. The video signal ran analog and band-limited, which
	   made a tube softer across than down. In fractions of a source pixel;
	   0 = as sharp as sharp-fit. */
	const float SOFTNESS = 0.35f;

	/* Convergence. A colour tube's three beams never meet the mask at exactly
	   the same place: converged in the centre, they drift apart toward the
	   rim, where the deflection is largest - a red and a blue fringe on
	   vertical edges, none in the middle. Not chromatic aberration, which
	   needs a lens: three pictures lie side by side. The value is each beam's
	   offset at the left and right edge with the slider at full, in source
	   pixels; red and blue move against each other, so the visible fringe is
	   twice as wide. A well-adjusted set stayed below that, a tired cheap one
	   reached one or two triads in the corners, one or two source pixels
	   here. getOverscan() makes room for it.

	   Measured at the slider's default, the outermost output column keeps
	   89% of its red; at full slider the outermost three keep 49%, 76% and
	   95%, with green and blue untouched - rasterMask evaluated at each
	   channel's own source point. How far red lags blue on a finished frame:
	   within a tenth of a pixel at 0; at full slider -5.3 output pixels at
	   the left edge, -0.3 in the middle and +4.4 at the right, the
	   antisymmetric ramp asked for. */
	const float CONVERGENCE_MAX = 1.6f;

	/* Curvature with the slider at full. Lottes takes 1/32 and 1/24; this may
	   go further, since the slider rarely sits at the stop. The mouse goes
	   through the same two (warpToSource/warpToOutput). */
	const float CURVE_X = 0.10f;
	const float CURVE_Y = 0.13f;
	/* Half the width of the raster's soft edge, in source rows; rasterMask
	   fades out over two of them, and getOverscan() makes room for it. */
	const float EDGE_ROWS = 1.0f;
	/* Rounded corners, in fractions of half the picture height.
	   0 = rectangular. */
	const float CORNER_RADIUS = 0.10f;
	/* Vignette. 0 = off. */
	const float VIGNETTE = 0.22f;

	/* Flicker, two effects with a slider each, since they are wanted apart.
	   Flicker shimmers the *brightness*: three oscillations at about 12, 19
	   and 29 Hz that never fall into a pattern, plus a much weaker mains hum,
	   a broad dark bar rolling slowly up the picture as the mains frequency
	   beats against the frame rate. ScanFlicker moves the *lines*: they drift
	   slowly down and shimmer, see CRAWL_JITTER. Every term has mean zero, so
	   costs no brightness, and none reads the previous frame's picture; all
	   but the drift hang off the clock alone, and the drift is the one value
	   present() keeps. Values with the slider at full. Measured with both
	   sliders at full, the terms give 1.7% peak-to-peak between frames. */
	const float FLICKER_DEPTH = 0.0367f;  /* fast brightness shimmer */
	const float HUM_DEPTH     = 0.0147f;  /* depth of the rolling bar */
	const float HUM_BARS      = 0.75f;    /* how many bars fit the picture */
	const float HUM_ROLLS     = 3.0f;     /* runs per FLICKER_CYCLE */
	/* The flicker repeats exactly after this many seconds: every frequency
	   is a whole number of runs per cycle, so the clock wraps without a seam
	   and stays small, where float keeps its precision. */
	const float FLICKER_CYCLE = 8.0f;

	/* On a real tube the lines drift slowly down - the scan-line crawl, as
	   line and frame frequency never stand in an exact ratio - and shimmer as
	   they go; without that the stripes look painted on. CRAWL_SPEED is in
	   line periods per second with the scan-flicker slider at full,
	   CRAWL_JITTER, the shimmer, in line periods. */
	const float CRAWL_SPEED  = 1.2f;
	const float CRAWL_JITTER = 0.05f;

	/* The other half of GAMMA_IN at the top of the file: what the player's
	   screen makes of the picture. */
	const float GAMMA_OUT = 2.2f;
	/* Purely a matter of taste: 1.0 is as bright as with no filter. The light
	   mask and stripes take away is given back from the constants, so changing
	   them needs nothing here. Measured, the scan-line slider moves a frame's
	   mean brightness by 0.5% over its whole travel. */
	const float BRIGHTNESS = 1.0f;

	/* ------------------------------------------------------------------ */

	const float GAMMA_IN = static_cast<float>(CRT_GAMMA_IN);

	// A factor on the light as the shader has to multiply it in, see
	// CRT_GAMMA_IN.
	float lightFactor(float factor)
	{
		return powf(factor, 2.0f / GAMMA_IN);
	}
}

/* What all three shaders begin with. */
#define CRT_PRECISION \
	"#ifdef GL_ES\n" \
	"#ifdef GL_FRAGMENT_PRECISION_HIGH\n" \
	"precision highp float;\n" \
	"#else\n" \
	"precision mediump float;\n" \
	"#endif\n" \
	"#endif\n"

/* The halation, drawn at half the frame's size.

   Eight taps on two rings, four axial on the inner and four diagonal on the
   outer: eight on one radius make a hard-edged ring, two radii fall off softly.
   Each tap is squared before the average, where light actually adds; averaged
   first, the ring round a bright spot is a mix of bright and dark whose light
   falls far below the threshold, and no halo shows.

   At half the size every pixel's centre falls on the corner between four source
   pixels, and with a whole number of source pixels for an offset so does every
   tap: it reads the mean of four, and all taps together read every source pixel
   equally often. An even offset and an odd one see an edge a source pixel apart,
   which is half a pixel here, so there are both of them: a halo would otherwise
   grow and shrink with every pixel that what casts it moves.

   Eight bits for the light are few in the dark, but what shows them there is
   a halo's last trace on black, interpolated at that. */
static const char* p_crtHalationShader =
	CRT_PRECISION
	/* Only what is brighter than this glows, so dark areas stay sharp - the
	   asymmetry that tells halation from a blur. */
	"const float BLOOM_THRESHOLD = 0.22;\n"
	/* Offsets of the taps, in whole source pixels: the inner ring, and one
	   diagonal and the other of the outer. */
	"const float BLOOM_INNER = 3.0;\n"
	"const float BLOOM_OUTER = 5.0;\n"
	"const float BLOOM_OUTER2 = 4.0;\n"

	"uniform sampler2D decal;\n"
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"uniform vec2 LastPixel;\n"     /* centre of the top right one in use */
	"varying vec2 texCoord;\n"

	"vec3 light(float x, float y)\n"
	"{\n"
	"    vec3 c = texture2D(decal, vec2(x, y)).rgb;\n"
	"    return c * c;\n"
	"}\n"

	"void main()\n"
	"{\n"
	/* The texture clamps at its left and bottom edge by itself. At the other
	   two the unused part of it lies beyond. */
	"    vec2 a0 = texCoord - PixelSize * BLOOM_INNER;\n"
	"    vec2 a1 = min(texCoord + PixelSize * BLOOM_INNER, LastPixel);\n"
	"    vec2 b0 = texCoord - PixelSize * BLOOM_OUTER;\n"
	"    vec2 b1 = min(texCoord + PixelSize * BLOOM_OUTER, LastPixel);\n"
	"    vec2 c0 = texCoord - PixelSize * BLOOM_OUTER2;\n"
	"    vec2 c1 = min(texCoord + PixelSize * BLOOM_OUTER2, LastPixel);\n"
	"    vec3 sum = light(a0.x, texCoord.y) + light(a1.x, texCoord.y)\n"
	"             + light(texCoord.x, a0.y) + light(texCoord.x, a1.y)\n"
	"             + light(b0.x, b0.y) + light(b1.x, b1.y)\n"
	"             + light(c0.x, c1.y) + light(c1.x, c0.y);\n"
	"    vec3 halo = max(sum * 0.125 - BLOOM_THRESHOLD, vec3(0.0));\n"
	"    gl_FragColor = vec4(halo / (1.0 - BLOOM_THRESHOLD), 1.0);\n"
	"}\n";

/* The tube's vertex shader: the point on the glass, -1..1 from the centre. */
static const char* p_crtVertexShader =
	"#ifdef GL_ES\n"
	"precision highp float;\n"
	"#endif\n"
	"uniform vec2 TextureSize;\n"   /* whole texture, power of two */
	"uniform vec2 FrameSize;\n"     /* the part of it in use, 640x480 */
	"attribute vec2 aPosition;\n"
	"attribute vec2 aTexCoord;\n"
	"varying vec2 glass;\n"
	"void main()\n"
	"{\n"
	"    glass = aTexCoord * TextureSize / FrameSize * 2.0 - 1.0;\n"
	"    gl_Position = vec4(aPosition, 0.0, 1.0);\n"
	"}\n";

/* The tube. It comes in two builds, see createGL(): with TURN_OFF defined it is
   the tube going dark. */
static const char* p_crtFragmentShader =
	CRT_PRECISION
	"#ifdef TURN_OFF\n"
	/* Switching off, when the game quits. Both deflections die away at once,
	   the vertical one much faster, so the picture flattens into a line that
	   is already getting shorter, and the line shrinks into a dot. The high
	   voltage outlasts them, held by the charge on its smoothing capacitor,
	   and the beam it still draws burns as that dot until the charge is
	   gone (Mullard Technical Communications 66, 1963, on switch-off
	   spots). Which deflection goes first depends on the set, and the line
	   it leaves is usually the horizontal one. TurnOff runs from 0 to 1
	   over U_Crt::TURN_OFF_SECONDS; these are shares of that. */
	"const float OFF_V_END       = " CRT_STR(CRT_OFF_V_END) ";\n"  /* the picture is a line */
	"const float OFF_H_END       = 0.65;\n"  /* the line is a dot */
	"const float OFF_FADE_START  = 0.55;\n"  /* the dot starts to fade */
	/* How much wider the dot grows while it fades, as a share of its
	   radius. */
	"const float OFF_DEFOCUS     = 0.6;\n"
	/* Half the height of the line and the radius of the dot, in source
	   rows. */
	"const float OFF_LINE_ROWS   = 1.5;\n"
	/* How bright line and dot burn, the whole beam on a few rows. Above 1 the
	   middle saturates to white and the edge of the line spreads. */
	"const float OFF_GLOW        = 4.0;\n"
	/* The haze round line and dot, a glow of the same shape: how much larger
	   it is than half the line, in source pixels, and its strength. Being
	   scaled with the line and not a band of even width round it, it runs
	   out well past the ends of a long one. */
	"const float OFF_HALO_ROWS   = 10.0;\n"
	"const float OFF_HALO        = 0.25;\n"
	/* What the beam burns as once the picture is gone, a bluish white. The
	   picture turns into it while it collapses. */
	"const vec3  OFF_COLOUR      = vec3(0.90, 0.95, 1.0);\n"
	"const float GAMMA_IN        = " CRT_STR(CRT_GAMMA_IN) ";\n"
	"uniform float TurnOff;\n"      /* 0 = on, then up to 1 = dark */
	"#endif\n"

	/* present() says what each of these is made of. */
	"uniform sampler2D decal;\n"
	"uniform sampler2D halation;\n"
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"uniform vec2 Raster;\n"        /* centre of the glass to its edge, in source pixels */
	"uniform vec2 Curve;\n"         /* what the curvature adds to that */
	"uniform vec2 Centre;\n"        /* of the picture, from the first pixel's centre */
	"uniform vec2 Inside;\n"        /* how far from the centre nothing of the edge shows */
	"uniform vec2 Corner;\n"        /* the raster's corner radius and soft edge */
	"uniform float Fringe;\n"       /* offset of red and blue, per source pixel */
	"uniform vec2 Ramp;\n"          /* between two columns: slope and offset */
	"uniform vec2 RowBlend;\n"      /* weight of the upper row, a polynomial */
	"uniform float Glow;\n"         /* strength of the halation */
	"uniform vec2 Crawl;\n"         /* scan lines per source pixel, and their phase */
	"uniform vec2 LineShape;\n"     /* the scan line's profile, a polynomial */
	"uniform float Vignette;\n"
	"uniform vec2 HumRoll;\n"       /* the mains hum over the glass: slope and phase */
	"uniform float Hum;\n"          /* and its depth */
	"uniform vec2 Stripe;\n"        /* light on the mask's own stripe, and beside it */
	"uniform vec2 Tone;\n"          /* the output gamma, a polynomial */
	"varying vec2 glass;\n"

	/* The raster's edge as the distance function of a rounded rectangle: 1
	   inside, 0 outside, a transition 2 * edge wide between. wc is the source
	   point *this channel* reads, not the output point: a colour tube paints
	   three rasters, and where red's is narrower the red picture ends first,
	   which is how a misconverged set gives itself away. The rectangle is
	   edge larger than the picture, so the transition lies wholly outside it
	   and the picture is untouched; getOverscan() makes the room. */
	"float rasterMask(vec2 wc, float r, float edge)\n"
	"{\n"
	"    vec2  q  = abs(wc) - (1.0 - r + edge);\n"
	"    float sd = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;\n"
	"    return 1.0 - smoothstep(-edge, edge, sd);\n"
	"}\n"

	"void main()\n"
	"{\n"
	/* --- curvature: point on the glass -> source point ---------------- */
	/* pos is in source pixels from the picture's centre. */
	"    vec2 glass2 = glass * glass;\n"
	"    vec2 pos = glass * (Raster + Curve * glass2.yx);\n"

	/* --- switching off ------------------------------------------------ */
	/* pos becomes the point in the shrunken picture; the vignette keeps to
	   the glass. sy and sx are the deflection left in each axis. sy falls
	   exponentially to the line's height, the way a supply runs down, so
	   the picture loses the same share every frame; sx falls from the first
	   frame too, and slows down towards the dot.

	   No hard rectangle shrinks on a real tube. The raster's edge is the
	   beam spot's own soft edge, which blooms as the current piles onto
	   ever fewer lines, and the light scattered in the glass glows round
	   it. As the picture flattens its outline rounds off, from almost the
	   rectangle (a superellipse of high power) to an ellipse, which is the
	   bright line thickest in the middle and thinning towards its ends.
	   The line then shrinks into the dot. All of it in source pixels, which
	   are square. */
	"#ifdef TURN_OFF\n"
	/* Both stop at a tenth of a pixel, where the line is a dot and all that
	   shows is its glow: pos is divided by them, and held near the picture
	   after it. The line's height goes with the root of its length. */
	"    vec2  frame2 = Centre + 0.5;\n"  /* half the frame */
	"    float sx = max(pow(max(1.0 - TurnOff / OFF_H_END, 0.0), 1.5), 0.1 / frame2.x);\n"
	"    float lineRows = max(OFF_LINE_ROWS * sqrt(sx), 0.1);\n"
	"    float squeeze = min(TurnOff / OFF_V_END, 1.0);\n"  /* 0..1 over the vertical collapse */
	"    float sy = pow(lineRows / frame2.y, squeeze);\n"
	"    vec2  px = abs(pos);\n"
	"    vec2  hs = vec2(sx, sy) * frame2;\n"
	"    pos = clamp(pos / vec2(sx, sy), -2.0 * frame2, 2.0 * frame2);\n"
	/* The outline is a superellipse, its half height ty at each column;
	   d is the distance from it in pixels, taken straight down to that
	   height inside the outline's width and to its end beyond. Not the
	   gradient estimate a superellipse usually gets: on a line hundreds of
	   times longer than high that comes out far too short off the axis,
	   and faint copies of the line run on beside it to the screen's edge.
	   Beyond the ends d counts from the outline's tip, so while the
	   picture is still tall it is stretched there, or the glow of that one
	   point would stick out as a speck halfway up each side. */
	"    float n = 2.0 + 30.0 * pow(1.0 - squeeze, 3.0);\n"
	"    float ax = min(px.x / hs.x, 1.0);\n"
	"    float ty = hs.y * pow(max(1.0 - pow(ax, n), 0.0), 1.0 / n);\n"
	"    float past = max(px.x - hs.x, 0.0) * max(hs.y / OFF_LINE_ROWS, 1.0);\n"
	"    float d = length(vec2(past, max(px.y - ty, 0.0)));\n"
	/* The dot burns on from the charge left in the tube and defocuses as
	   that runs down. */
	"    float fade = 1.0 - smoothstep(OFF_FADE_START, 1.0, TurnOff);\n"
	"    float r = OFF_LINE_ROWS * (1.0 + OFF_DEFOCUS * (1.0 - fade));\n"
	/* The line glows widest in its middle and thins towards its ends, a
	   lens rather than a bar. 0.6 is how much thinner the ends get, and it
	   goes as the line gets as short as it is thick: a dot's glow lies past
	   its ends nearly all round, and is to be as wide as it is high. */
	"    r *= 1.0 - 0.6 * ax * ax * squeeze * hs.x / (hs.x + 4.0 * OFF_LINE_ROWS);\n"
	"    float offCover = exp(-(d * d) / (r * r)) * fade;\n"  /* how much of the picture shows here */
	"    vec2 g = px / (hs + OFF_HALO_ROWS);\n"
	/* The glow comes with the concentration, late: over a tall picture it
	   would only be a grey veil. */
	"    float offHaze = exp(-dot(g, g)) * OFF_HALO * pow(squeeze, 4.0) * fade;\n"
	"    if(offCover <= 0.0 && offHaze <= 0.0)\n"
	"    { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
	"#endif\n"

	/* --- where the three beams read ----------------------------------- */
	/* src is in source pixels, whole numbers on their centres. Red reads
	   fringe further right, which puts its picture that much further left,
	   and blue as much the other way. Green stays put as the reference a set
	   was converged on. Horizontal only: a vertical offset would need rows
	   and a beam profile per channel, and the line structure all but hides
	   it.

	   Between two columns the hardware interpolates, along sharp-fit's ramp
	   at the border made wider by SOFTNESS. */
	"    float fringe = Fringe * pos.x;\n"
	"    vec2 src  = pos + Centre;\n"
	"    vec3 cols = vec3(src.x + fringe, src.x, src.x - fringe);\n"
	"    vec3 into = fract(cols);\n"
	"    cols = cols - into + clamp(into * Ramp.x + Ramp.y, 0.0, 1.0);\n"
	"    float low  = fract(src.y);\n"
	"    vec2 rows = src.y - low + vec2(0.0, 1.0);\n"
	"    vec2 haze = src;\n"

	/* --- edge: rounded rectangle, per channel ------------------------- */
	/* All of it is skipped in most of the picture, where every beam is
	   inside, corners included, and no read reaches past the last pixel. The
	   shrinking picture has its own outline in offCover, and pos runs far
	   past the last pixel there. */
	"    vec3 vis = vec3(1.0);\n"
	"#ifdef TURN_OFF\n"
	"    {\n"
	"#else\n"
	"    vec2 out_ = abs(pos) - Inside;\n"
	"    if(max(out_.x + abs(fringe), out_.y) > 0.0)\n"
	"    {\n"
	"        vec2  frame2 = Centre + 0.5;\n"
	"        vec2  w = pos / frame2;\n"
	"        float cw = fringe / frame2.x;\n"
	"        vis = vec3(rasterMask(vec2(w.x + cw, w.y), Corner.x, Corner.y),\n"
	"                   rasterMask(w, Corner.x, Corner.y),\n"
	"                   rasterMask(vec2(w.x - cw, w.y), Corner.x, Corner.y));\n"
	"        if(max(max(vis.r, vis.g), vis.b) <= 0.0)\n"
	"        { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
	"#endif\n"
	"        cols = clamp(cols, 0.0, 2.0 * Centre.x);\n"
	"        rows = clamp(rows, 0.0, 2.0 * Centre.y);\n"
	/* The halation's last pixel is twice as wide, its centre half a source
	   pixel further in. */
	"        haze = min(src, 2.0 * Centre - 0.5);\n"
	"    }\n"

	/* --- sample: two rows, weighted by beam profile ------------------- */
	/* This is the resampling and it holds the brightness; the stripe is added
	   separately afterwards, letting the slider really start at 0.

	   A mix of two squares is the square of the mix plus
	   blend * (1 - blend) * step^2. The hardware can do the mix, so red and
	   blue take one read each, between the rows, and green's two serve all
	   three for the step. Where fringe puts red and blue beside a different
	   edge their step is not quite green's, which shows on the odd pixel of a
	   letter and saves two reads in seven. */
	"    cols = (cols + 0.5) * PixelSize.x;\n"
	"    rows = (rows + 0.5) * PixelSize.y;\n"
	"    low -= 0.5;\n"
	"    float blend = 0.5 + low * (RowBlend.x + RowBlend.y * low * low);\n"
	"    float between = mix(rows.x, rows.y, blend);\n"
	"    vec3 base = texture2D(decal, vec2(cols.g, rows.x)).rgb;\n"
	"    vec3 step_ = texture2D(decal, vec2(cols.g, rows.y)).rgb - base;\n"
	"    vec3 col = base + step_ * blend;\n"
	"    col.r = texture2D(decal, vec2(cols.r, between)).r;\n"
	"    col.b = texture2D(decal, vec2(cols.b, between)).b;\n"
	"    col = col * col + step_ * step_ * (blend - blend * blend);\n"

	/* --- halation ----------------------------------------------------- */
	/* A texture of half the size over the same picture: same coordinates. */
	"    col += Glow * texture2D(halation, (haze + 0.5) * PixelSize).rgb;\n"

	"#ifdef TURN_OFF\n"
	/* The beam's energy goes onto ever fewer rows, and the picture turns
	   into the glowing line it ends as. Late, so that it stays a picture
	   while it is still tall enough to be seen as one. In true linear light,
	   as nothing here has to be fast. */
	"    col = pow(col, vec3(GAMMA_IN / 2.0));\n"
	"    float s3 = squeeze * squeeze * squeeze;\n"
	"    col = mix(col, OFF_COLOUR, s3) * (1.0 + (OFF_GLOW - 1.0) * s3 * squeeze);\n"
	"    col = pow(col * offCover + OFF_COLOUR * offHaze, vec3(2.0 / GAMMA_IN));\n"
	"#endif\n"

	/* --- everything that is a factor on all three beams --------------- */
	/* The scan lines: off is the distance to the nearest line's centre, 0 on
	   it and 0.5 midway between two, and Crawl moves the pattern slowly down.
	   At period 1 and 2x both output rows sit equally far off while the
	   crawl rests, and nothing shows but a pulse as it moves: the reason for
	   SCANLINE_PERIOD.

	   The hum is a triangle wave and not a sine: at under one grey level
	   nobody can tell. */
	"    float off = fract(src.y * Crawl.x + Crawl.y) - 0.5;\n"
	"    off *= off;\n"
	"    float shine = (1.0 + off * (LineShape.x + off * LineShape.y))\n"
	"                * (1.0 - Vignette * (glass2.x + glass2.y))\n"
	"                * (1.0 + Hum * abs(fract(glass.y * HumRoll.x + HumRoll.y) - 0.5));\n"

	/* --- mask --------------------------------------------------------- */
	/* In the output pixel raster. gl_FragCoord is in window pixels - exactly
	   right, because a shadow mask sits on the glass and not in the signal.
	   triad is 1/6, 1/2 or 5/6. */
	"    float triad = fract(gl_FragCoord.x / 3.0);\n"
	"    vec2 stripe = Stripe * shine;\n"
	"    col *= vis * vec3(triad < 0.33 ? stripe.x : stripe.y,\n"
	"                      abs(triad - 0.5) < 0.1 ? stripe.x : stripe.y,\n"
	"                      triad > 0.66 ? stripe.x : stripe.y);\n"

	/* --- gamma -------------------------------------------------------- */
	/* The root by way of inversesqrt, the cheaper of the two on old chips. */
	"    col = clamp(col, 0.0, 1.0);\n"
	"    vec3 root = col * inversesqrt(max(col, vec3(1e-6)));\n"
	"    gl_FragColor = vec4(root * (Tone.x + Tone.y * root), 1.0);\n"
	"}\n";

// From the full picture to the dot gone dark. The shader's OFF_* constants
// split it into the collapse, the shrinking line and the fading dot.
const float U_Crt::TURN_OFF_SECONDS = 0.65f;

namespace
{
	// Where every slider starts, and where one goes back to when config.xml
	// does not name it.
	const float SLIDER_DEFAULT = 0.5f;

	// clamp() lets a NaN through, both of its comparisons being false, and
	// config.xml can hold one: TinyXML reads "nan" as a float.
	float sliderValue(float value)
	{
		return isFiniteFloat(value) ? clamp(value, 0.0f, 1.0f) : SLIDER_DEFAULT;
	}
}

U_Crt::TubeUniforms::TubeUniforms()
{
	halation = -1;
	pixelSize = -1;
	raster = -1;
	curve = -1;
	centre = -1;
	inside = -1;
	corner = -1;
	fringe = -1;
	ramp = -1;
	rowBlend = -1;
	glow = -1;
	crawl = -1;
	lineShape = -1;
	vignette = -1;
	humRoll = -1;
	hum = -1;
	stripe = -1;
	tone = -1;
	turnOff = -1;
}

void U_Crt::TubeUniforms::locate(uint program)
{
	halation  = glExtGetUniformLocation(program, "halation");
	pixelSize = glExtGetUniformLocation(program, "PixelSize");
	raster    = glExtGetUniformLocation(program, "Raster");
	curve     = glExtGetUniformLocation(program, "Curve");
	centre    = glExtGetUniformLocation(program, "Centre");
	inside    = glExtGetUniformLocation(program, "Inside");
	corner    = glExtGetUniformLocation(program, "Corner");
	fringe    = glExtGetUniformLocation(program, "Fringe");
	ramp      = glExtGetUniformLocation(program, "Ramp");
	rowBlend  = glExtGetUniformLocation(program, "RowBlend");
	glow      = glExtGetUniformLocation(program, "Glow");
	crawl     = glExtGetUniformLocation(program, "Crawl");
	lineShape = glExtGetUniformLocation(program, "LineShape");
	vignette  = glExtGetUniformLocation(program, "Vignette");
	humRoll   = glExtGetUniformLocation(program, "HumRoll");
	hum       = glExtGetUniformLocation(program, "Hum");
	stripe    = glExtGetUniformLocation(program, "Stripe");
	tone      = glExtGetUniformLocation(program, "Tone");
	turnOff   = glExtGetUniformLocation(program, "TurnOff");
}

U_Crt::U_Crt()
{
	locHalationPixelSize = -1;
	locHalationLastPixel = -1;
	halationTextureID = 0;
	halationBufferID = 0;
	// The overscan depends on the frame size, 640x480 throughout the tree.
	// present() sets it every frame; this value serves the first logic tick,
	// which converts the mouse before any present().
	frameSize = Vec2i(640, 480);
	crawlPhase = 0.0f;
	crawlTicks = 0;
	turnOff = 0.0f;
	scanline = curvature = bloom = flicker = scanFlicker = convergence = rewind = SLIDER_DEFAULT;
}

U_Crt::~U_Crt()
{
}

const char* U_Crt::getVertexSource() const
{
	return p_crtVertexShader;
}

const char* U_Crt::getFragmentSource() const
{
#ifdef BLOCKS5_TEST_HOOKS
	// A driver that will not compile it, for nocrt.sh.
	if(getenv("B5_BREAK_CRT")) return "void main() { gl_FragColor = broken; }\n";
#endif
	return p_crtFragmentShader;
}

bool U_Crt::createGL()
{
	// The base class's program is the tube while it is on.
	if(!Upscaler::createGL()) return false;
	tube.locate(program.id);

	const std::string turnOffSource = std::string("#define TURN_OFF\n") + p_crtFragmentShader;
	if(!turnOffProgram.create(getVertexSource(), turnOffSource.c_str(), "Crt turn-off")) return false;
	turnOffTube.locate(turnOffProgram.id);

	if(!halationProgram.create(Upscaler::getVertexSource(), p_crtHalationShader, "Crt halation")) return false;
	locHalationPixelSize = glExtGetUniformLocation(halationProgram.id, "PixelSize");
	locHalationLastPixel = glExtGetUniformLocation(halationProgram.id, "LastPixel");

	// Half the size of the frame's texture, so that a point of the picture has
	// the same texture coordinates in both.
	const Vec2i size(nextPow2(frameSize.x) / 2, nextPow2(frameSize.y) / 2);
	halationTextureID = Texture::createGLTexture(size, 0, true, true, true);
	glExtGenFramebuffers(1, &halationBufferID);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, halationBufferID);
	glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
							  GL_TEXTURE_2D, halationTextureID, 0);
	const GLenum status = glExtCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
	if(status != GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		printfLog("- WARNING: No render target for the Crt halation (status 0x%x).\n", static_cast<uint>(status));
		return false;
	}
	return true;
}

void U_Crt::destroyGL()
{
	Upscaler::destroyGL();
	turnOffProgram.destroy();
	halationProgram.destroy();
	if(halationBufferID)  { glExtDeleteFramebuffers(1, &halationBufferID);       halationBufferID = 0; }
	if(halationTextureID) { Renderer::inst().deleteTexture(halationTextureID);   halationTextureID = 0; }
}

void U_Crt::prepare(const PresentContext& context)
{
	// At 0 the tube multiplies whatever the texture holds by 0.
	if(bloom <= 0.0f) return;

	// An ordinary present, only smaller and into a texture instead of the
	// window.
	PresentContext target = context;
	target.displaySize  = context.textureSize / 2;
	target.rectPosition = Vec2i(0, 0);
	target.rectSize     = context.frameSize / 2;

	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, halationBufferID);
	glViewport(0, 0, target.displaySize.x, target.displaySize.y);

	halationProgram.use(target);
	const Vec2f pixelSize = getPixelSize(context);
	PresentProgram::setUniform(locHalationPixelSize, pixelSize);
	PresentProgram::setUniform(locHalationLastPixel, Vec2f((context.frameSize.x - 0.5f) * pixelSize.x,
														   (context.frameSize.y - 0.5f) * pixelSize.y));
	halationProgram.drawQuad(target);

	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
	glViewport(0, 0, context.displaySize.x, context.displaySize.y);
}

void U_Crt::present(const PresentContext& context)
{
	const bool on = turnOff <= 0.0f;
	const PresentProgram& current = on ? program : turnOffProgram;
	const TubeUniforms& uniforms = on ? tube : turnOffTube;
	current.use(context);

	// Fill in the frame size first, then ask for the overscan.
	frameSize = context.frameSize;
	const float overscan = getOverscan();
	const Vec2f halfFrame(0.5f * frameSize.x, 0.5f * frameSize.y);

	// --- the geometry, warpToSource() in source pixels ---

	const Vec2f raster((1.0f + overscan) * halfFrame.x, (1.0f + overscan) * halfFrame.y);
	PresentProgram::setUniform(uniforms.pixelSize, getPixelSize(context));
	PresentProgram::setUniform(uniforms.raster, raster);
	PresentProgram::setUniform(uniforms.curve, Vec2f(curvature * CURVE_X * raster.x, curvature * CURVE_Y * raster.y));
	PresentProgram::setUniform(uniforms.centre, Vec2f(halfFrame.x - 0.5f, halfFrame.y - 0.5f));
	PresentProgram::setUniform(uniforms.fringe, convergence * CONVERGENCE_MAX / halfFrame.x);

	// Inside of this rasterMask() is 1 in the corners too, and with another
	// pixel to spare nothing is read from beyond the picture.
	const float radius = CORNER_RADIUS * curvature;
	const float edge = EDGE_ROWS / halfFrame.y;
	const float inside = 1.0f - max(radius - edge, 0.0f);
	PresentProgram::setUniform(uniforms.corner, Vec2f(radius, edge));
	PresentProgram::setUniform(uniforms.inside, Vec2f(inside * halfFrame.x - 1.0f, inside * halfFrame.y - 1.0f));

	// --- the resampling ---

	// Across: sharp-fit's ramp at a pixel border is 1/N source pixels wide,
	// this one is SOFTNESS wider, and that is the limited bandwidth.
	// Down nothing needs it, since the rows are read at their centres - a tube
	// ran soft across and sharp down.
	const float prescale = PresentProgram::getPrescale(context).x;
	const float slope = max(prescale / (1.0f + SOFTNESS * prescale), 1.0f);
	PresentProgram::setUniform(uniforms.ramp, Vec2f(slope, 0.5f - 0.5f * slope));

	// Down: the beam is a Gaussian, exp(-(distance / width)^2), which makes
	// the upper row's weight 1 / (1 + exp(-2x / width^2)) with x running from
	// -0.5 on the lower row to 0.5 on the upper. The shader has the cubic
	// through its middle and the points 0.25 and 0.45 to either side. The
	// width is the beam's and a little more, which makes good for mixing
	// roots and not light: an edge from black to white then comes out equally
	// far off as one from white to black.
	const float rowWidth = 1.055f * BEAM_WIDTH;
	const float weight1 = (1.0f / (1.0f + expf(-0.5f / (rowWidth * rowWidth))) - 0.5f) / 0.25f;
	const float weight2 = (1.0f / (1.0f + expf(-0.9f / (rowWidth * rowWidth))) - 0.5f) / 0.45f;
	const float cubic = (weight2 - weight1) / (0.45f * 0.45f - 0.25f * 0.25f);
	PresentProgram::setUniform(uniforms.rowBlend, Vec2f(weight1 - cubic * 0.25f * 0.25f, cubic));

	PresentProgram::setUniform(uniforms.glow, BLOOM_STRENGTH * bloom);

	// --- the clock ---

	// The wall clock, not Engine::getTime(), which counts logic ticks and
	// stops with them; a screen flickers anyway. Wrapped at FLICKER_CYCLE, a
	// whole number of runs of every frequency here, so nothing jumps at the
	// wrap - and wrapped as an integer, before it becomes a float, or after
	// four and a half hours of running a float second no longer holds the
	// millisecond and the 29 Hz term starts to step.
	const uint now = SDL_GetTicks();
	const float cycle = static_cast<float>(now % static_cast<uint>(FLICKER_CYCLE * 1000.0f)) / (FLICKER_CYCLE * 1000.0f);

	// The fast shimmer, -1..1. 97, 151 and 233 whole runs a cycle are about
	// 12, 19 and 29 Hz, coprime so that their sum repeats no sooner.
	const float angle = 6.2831853f * cycle;
	const float wobble = 0.5f * sinf( 97.0f * angle) +
						 0.3f * sinf(151.0f * angle) +
						 0.2f * sinf(233.0f * angle);

	// The scan-line crawl is a ramp whose slope follows the slider, so it
	// cannot come from the wrapped clock without jumping at every wrap. It is
	// kept, and moved by each present's share of the clock, rather than
	// formed as slope times clock: that product is a float which loses the
	// millisecond after four and a half hours of running, and one step of
	// the slider would throw the lines by a random part of a period. The
	// unsigned difference is right across the clock's wrap. With the slider
	// at 0 the lines rest where the design puts them, at phase 0, and not
	// wherever the crawl had got to.
	if(scanFlicker > 0.0f)
		crawlPhase = fmodf(crawlPhase + 0.001f * CRAWL_SPEED * scanFlicker * static_cast<float>(now - crawlTicks), 1.0f);
	else crawlPhase = 0.0f;
	crawlTicks = now;

	// --- the factors on the light ---

	// The lines. A Gaussian again, over its own mean, so that it averages 1
	// and the stripes cost no brightness however narrow the beam; the mean is
	// taken from five samples. As a factor on the light it is 1 at the slider's
	// 0 and that at 1. The shader has it as a polynomial in the squared
	// distance from the line's centre in line periods, right at 0, midway
	// between two lines (1/4) and at 1/8, with its value at 0 in Stripe.
	//
	// A squeezed picture squeezes its lines too, finer than the mask; they go
	// before they turn into a moire.
	const float squeeze = min(turnOff / static_cast<float>(CRT_OFF_V_END), 1.0f);
	const float lineDepth = scanline * max(1.0f - 2.0f * squeeze, 0.0f);
	const float beam = 1.0f / (BEAM_WIDTH * BEAM_WIDTH);
	const float beamMean = 0.2f * (expf(-0.0025f * beam) + expf(-0.0225f * beam) + expf(-0.0625f * beam) +
								   expf(-0.1225f * beam) + expf(-0.2025f * beam));
	const float line0 = lightFactor(1.0f + lineDepth * (1.0f / beamMean - 1.0f));
	const float line1 = lightFactor(1.0f + lineDepth * (expf(-0.125f * beam) / beamMean - 1.0f)) / line0 - 1.0f;
	const float line2 = lightFactor(1.0f + lineDepth * (expf(-0.25f * beam) / beamMean - 1.0f)) / line0 - 1.0f;
	const float lineBend = 32.0f * (line2 - 2.0f * line1);
	PresentProgram::setUniform(uniforms.lineShape, Vec2f(8.0f * line1 - 0.125f * lineBend, lineBend));
	// Half a source pixel on, since the shader counts from the first row's
	// centre and the lines from its edge.
	PresentProgram::setUniform(uniforms.crawl, Vec2f(1.0f / SCANLINE_PERIOD,
		0.5f / SCANLINE_PERIOD + crawlPhase + scanFlicker * CRAWL_JITTER * wobble));

	// The vignette, right at the glass's edge midpoints.
	PresentProgram::setUniform(uniforms.vignette, 1.0f - lightFactor(1.0f - 0.5f * VIGNETTE * (1.0f + overscan) * (1.0f + overscan)));

	// The flicker. Its two terms oscillate about zero, so the mean brightness
	// stays put. The hum's wave runs from humLow in its trough, which is in
	// Stripe, up by twice its depth, and stands where a sine would.
	const float humDepth = flicker * HUM_DEPTH * 2.0f / GAMMA_IN;
	const float humLow = 1.0f - humDepth;
	PresentProgram::setUniform(uniforms.hum, 4.0f * humDepth / humLow);
	PresentProgram::setUniform(uniforms.humRoll, Vec2f(0.5f * HUM_BARS, 0.5f * HUM_BARS - HUM_ROLLS * cycle + 0.75f));

	// The mask, and with it everything that is the same all over. One stripe
	// out of three is bright and the other two dimmed; divided by the mean of
	// that, the mask lets through exactly as much light as no mask at all.
	const float maskMean = (1.0f + 2.0f * (1.0f - MASK_STRENGTH)) / 3.0f;
	const float light = lightFactor(BRIGHTNESS * (1.0f + flicker * FLICKER_DEPTH * wobble) / maskMean) * line0 * humLow;
	PresentProgram::setUniform(uniforms.stripe, Vec2f(light, light * lightFactor(1.0f - MASK_STRENGTH)));

	// What is left of the two gammas is a power near 1 of the root, and that
	// is the root times something close to a straight line: this one is right at
	// 1 and at 0.4, and less than two grey levels off between them and below.
	const float toneSlope = (powf(0.4f, GAMMA_IN / GAMMA_OUT - 1.0f) - 1.0f) / (0.4f - 1.0f);
	PresentProgram::setUniform(uniforms.tone, Vec2f(1.0f - toneSlope, toneSlope));

	PresentProgram::setUniform(uniforms.turnOff, turnOff);

	if(uniforms.halation >= 0) glExtUniform1i(uniforms.halation, 1);
	glExtActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, halationTextureID);
	glExtActiveTexture(GL_TEXTURE0);

	current.drawQuad(context);

	glExtActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, 0);
	glExtActiveTexture(GL_TEXTURE0);
}

Vec2f U_Crt::getPixelSize(const PresentContext& context)
{
	return Vec2f(1.0f / context.textureSize.x, 1.0f / context.textureSize.y);
}

float U_Crt::getOverscan() const
{
	// How far the raster stands back from the glass's edge, in fractions of
	// half the picture width. Zero on a flat tube, where the picture sits
	// point for point where every other filter puts it. Otherwise it makes
	// room for what the shader draws outside the picture: the raster's soft
	// edge, fading over twice EDGE_ROWS source rows, and one beam's
	// convergence offset, by which blue at the right edge and red at the left
	// reach past green. The curvature leaves the edge midpoints in
	// place, and there both would be cut off - measured without it: 0 black
	// rows above the picture at the top centre, 20 at nine tenths out; with
	// it, 2 rising to 26, the picture fading in over the next four. At the
	// right edge with convergence at full, red's raster dies at output
	// column 1274, green's at 1277, and blue's still burns at 1279.
	//
	// One value for both axes, or the pixels would stop being square: the
	// sum is needed across, the fade alone down, the rest is black surround.
	// It is a step: the moment the slider leaves 0, a 2x window's picture
	// steps back by six output pixels top and bottom and eight at the sides.
	if(curvature <= 0.0f) return 0.0f;

	const float fade   = 2.0f * (EDGE_ROWS * 2.0f / frameSize.y);
	const float fringe = 2.0f * CONVERGENCE_MAX / frameSize.x;
	return fade + fringe;
}

Vec2f U_Crt::warpToSource(const Vec2f& p) const
{
	// Exactly the formula from the shader above, which has it in source pixels.
	// p and the return value run from -1 to 1, measured from the centre of the
	// picture.
	if(curvature <= 0.0f) return p;

	const float a = curvature * CURVE_X;
	const float b = curvature * CURVE_Y;
	const float k = 1.0f + getOverscan();
	return Vec2f(p.x * (1.0f + a * p.y * p.y) * k,
				 p.y * (1.0f + b * p.x * p.x) * k);
}

Vec2f U_Crt::warpToOutput(const Vec2f& s) const
{
	if(curvature <= 0.0f) return s;

	const float a = curvature * CURVE_X;
	const float b = curvature * CURVE_Y;

	// The inverse. The two equations are coupled and have no closed form; as
	// a fixed point
	//
	//     x <- u / (1 + a*y^2)      y <- v / (1 + b*x^2)
	//
	// it contracts fast: after eight rounds the error is under 2.3e-4 pixels
	// at an absurd curvature and under 1e-5 anywhere the slider reaches.
	// Engine's cursor mapping takes pixel centres and floors in both
	// directions, so get(set(g)) == g exactly: measured, 0 of 34240 positions
	// off at curvature 0, 0.25, 0.5 and 1.0 and three window sizes. The one
	// exception is exactly 1x, the minimum window, where 640 window pixels
	// and 640 game pixels cannot both hold a non-identity warp and 0.5% of
	// positions land on a neighbouring tile. The overscan is a plain factor
	// and comes off first.
	const float k = 1.0f + getOverscan();
	const float u = s.x / k;
	const float v = s.y / k;

	float x = u;
	float y = v;
	for(int i = 0; i < 8; i++)
	{
		x = u / (1.0f + a * y * y);
		y = v / (1.0f + b * x * x);
	}
	return Vec2f(x, y);
}

void U_Crt::setScanline(float value)    { scanline = sliderValue(value); }
void U_Crt::setCurvature(float value)   { curvature = sliderValue(value); }
void U_Crt::setBloom(float value)       { bloom = sliderValue(value); }
void U_Crt::setFlicker(float value)     { flicker = sliderValue(value); }
void U_Crt::setScanFlicker(float value) { scanFlicker = sliderValue(value); }
void U_Crt::setConvergence(float value) { convergence = sliderValue(value); }
// In the slider's hundredths, as handleClick() sets it: a value from
// config.xml between two of them would rewind where the slider shows 0, which
// says off.
void U_Crt::setRewind(float value)      { rewind = 0.01f * floorf(sliderValue(value) * 100.0f + 0.5f); }

void U_Crt::loadConfig(TiXmlElement* p_config)
{
	// The defaults for what the file does not say, and for everything where
	// there is no file (p_config 0): the options dialog's Cancel reloads the
	// configuration to take back what the sliders changed.
	scanline = curvature = bloom = flicker = scanFlicker = convergence = rewind = SLIDER_DEFAULT;
	TiXmlElement* p_crt = p_config ? p_config->FirstChildElement("CrtUpscaler") : 0;
	if(!p_crt) return;

	float value = 0.0f;
	if(p_crt->QueryFloatAttribute("scanline", &value) == TIXML_SUCCESS)    setScanline(value);
	if(p_crt->QueryFloatAttribute("curvature", &value) == TIXML_SUCCESS)   setCurvature(value);
	if(p_crt->QueryFloatAttribute("bloom", &value) == TIXML_SUCCESS)       setBloom(value);
	if(p_crt->QueryFloatAttribute("flicker", &value) == TIXML_SUCCESS)     setFlicker(value);
	if(p_crt->QueryFloatAttribute("scanFlicker", &value) == TIXML_SUCCESS) setScanFlicker(value);
	if(p_crt->QueryFloatAttribute("convergence", &value) == TIXML_SUCCESS) setConvergence(value);
	if(p_crt->QueryFloatAttribute("rewind", &value) == TIXML_SUCCESS)      setRewind(value);
}

void U_Crt::saveConfig(TiXmlElement* p_config)
{
	TiXmlElement* p_crt = new TiXmlElement("CrtUpscaler");
	p_crt->SetDoubleAttribute("scanline", scanline);
	p_crt->SetDoubleAttribute("curvature", curvature);
	p_crt->SetDoubleAttribute("bloom", bloom);
	p_crt->SetDoubleAttribute("flicker", flicker);
	p_crt->SetDoubleAttribute("scanFlicker", scanFlicker);
	p_crt->SetDoubleAttribute("convergence", convergence);
	p_crt->SetDoubleAttribute("rewind", rewind);
	p_config->LinkEndChild(p_crt);
}
