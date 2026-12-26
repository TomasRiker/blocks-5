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

   - The raster is drawn ahead at the frame's own size, with the halation, the
     convergence and its soft edge in it (prepare()). Rows and columns then mix
     in the texture unit, and the tube gets by with one read of it.
   - It holds colours and not their light, so nothing the tube does needs a
     pow() or a root, see CRT_GAMMA_IN.
   - What is the same for the whole picture is worked out once, in C++, and
     handed over ready to multiply with.
   - What runs straight across the picture, such as the places a pixel reads,
     is worked out at the corners of a mesh and interpolated, and so is what
     only bends slowly: the curved geometry, the vignette and the hum.
   - The stripes of the mask and the scan lines come out of a small texture
     (updateStripes()).
   - What only a few pixels need is a build of the shader of its own: the
     raster's edge (EDGE) and the switching off (TURN_OFF).

   Compiled by Mesa for that chip (Ironlake), a pixel takes 45 instructions and
   2 texture reads.

   No #version: the source compiles as GLSL 110 on the desktop and as GLSL ES
   100, which has no array constants and no loops with a variable bound. */

/* Numbers the shader and C++ both need, written once: stringified into the
   shader and read as floats beside it, so the two cannot drift apart. No f
   suffix, since the same characters compile as GLSL, which has none. */

/* Gamma. A tube had about 2.4, so a colour's light is its 2.4th power, and
   light is what has to be added up, or the halo turns into grey haze. The
   player's screen has about 2.2, so light goes out as its 2.2nd root.

   That root is what the tube works with from the start. A factor on the light,
   such as the mask's or the vignette's, becomes that factor's 2.2nd root
   (colourFactor()), and that is exact. Where two pixels meet, it mixes their
   colours and not their light, as every other filter does. */
#define CRT_GAMMA_IN 2.4
#define CRT_GAMMA_OUT 2.2
/* Switching off: when the picture has collapsed to a line, as a share of
   U_Crt::TURN_OFF_SECONDS. Explained at the shader's other OFF_* constants. */
#define CRT_OFF_V_END 0.30
/* How far from the middle the halation reads, in whole source pixels.
   Explained at its shader. */
#define CRT_TAP_X 4.0
#define CRT_TAP_Y 3.0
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
	   around it, with the Bloom slider at full. Threshold and radius are in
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

	   Measured on a finished frame of 1280x960 with the slider at full, red
	   lies 6.4 output pixels to the right of blue at the left edge, as many to
	   its left at the right edge, and on top of it in the middle. */
	const float CONVERGENCE_MAX = 1.6f;

	/* Curvature with the slider at full. Lottes takes 1/32 and 1/24; this may
	   go further, since the slider rarely sits at the stop. The mouse goes
	   through the same two (warpToSource/warpToOutput). */
	const float CURVE_X = 0.10f;
	const float CURVE_Y = 0.13f;
	/* Half the width of the raster's soft edge, in source rows; the light fades
	   out over two of them, and getOverscan() makes room for it. */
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

	/* Purely a matter of taste: 1.0 is as bright as with no filter. The light
	   mask and stripes take away is given back from the constants, so changing
	   them needs nothing here. Measured, the scan-line slider moves a frame's
	   mean brightness by less than 2% over its whole travel, and that much only
	   where a bright frame's stripes reach white. */
	const float BRIGHTNESS = 1.0f;

	/* ------------------------------------------------------------------ */

	const float GAMMA_IN = static_cast<float>(CRT_GAMMA_IN);
	const float GAMMA_OUT = static_cast<float>(CRT_GAMMA_OUT);

	// What a factor on the light is on the colour, see CRT_GAMMA_IN.
	float colourFactor(float factor)
	{
		return powf(factor, 1.0f / GAMMA_OUT);
	}
}

/* The halation, drawn at half the frame's size.

   Four taps, the corners of a tilted square five source pixels from the middle.
   Each tap is squared before the average, where light actually adds; averaged
   first, the ring round a bright spot is a mix of bright and dark whose light
   falls far below the threshold, and no halo shows.

   At half the size every pixel's centre falls on the corner between four source
   pixels, and with a whole number of source pixels for an offset so does every
   tap: it reads the mean of four, and all taps together read every source pixel
   equally often. An even offset and an odd one see an edge a source pixel apart,
   which is half a pixel here, so the square is tilted for either axis to have
   both: a halo would otherwise grow and shrink with every pixel that what casts
   it moves.

   Eight bits for the light are few in the dark, but what shows them there is
   a halo's last trace on black, interpolated at that. */
static const char* p_crtHalationVertexShader =
	PRESENT_PRECISION
	/* Two opposite corners of the square. The other two are these turned by 90
	   degrees. */
	"const vec4 TAPS = vec4(" CRT_STR(CRT_TAP_X) ", " CRT_STR(CRT_TAP_Y) ", -" CRT_STR(CRT_TAP_X) ", -" CRT_STR(CRT_TAP_Y) ");\n"
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"uniform vec2 FrameSize;\n"     /* 640x480 */
	"attribute vec2 aPosition;\n"   /* in source pixels from the picture's corner */
	"varying vec4 taps;\n"
	"varying vec4 tapsTurned;\n"
	"void main()\n"
	"{\n"
	/* No tap past the last pixel's centre, since the unused part of the texture
	   lies beyond. At the left and at the bottom it clamps by itself. A tap that
	   stops there half way through a cell would go wrong in all of it, so
	   createShapes() has cells begin where one does. */
	"    vec4 last = FrameSize.xyxy - 0.5;\n"
	"    taps       = min(aPosition.xyxy + TAPS,      last) * PixelSize.xyxy;\n"
	"    tapsTurned = min(aPosition.xyxy + TAPS.wxyz, last) * PixelSize.xyxy;\n"
	"    gl_Position = vec4(aPosition * PixelSize * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

static const char* p_crtHalationShader =
	PRESENT_PRECISION
	/* Only what is brighter than this glows, so dark areas stay sharp - the
	   asymmetry that tells halation from a blur. */
	"const float BLOOM_THRESHOLD = 0.22;\n"
	"uniform sampler2D decal;\n"
	"varying vec4 taps;\n"
	"varying vec4 tapsTurned;\n"

	"vec3 light(vec2 tap)\n"
	"{\n"
	"    vec3 c = texture2D(decal, tap).rgb;\n"
	"    return c * c;\n"
	"}\n"

	"void main()\n"
	"{\n"
	"    vec3 sum = light(taps.xy) + light(taps.zw) + light(tapsTurned.xy) + light(tapsTurned.zw);\n"
	"    const float GAIN = 1.0 / (1.0 - BLOOM_THRESHOLD);\n"
	"    gl_FragColor = vec4(clamp(sum * (0.25 * GAIN) - BLOOM_THRESHOLD * GAIN, 0.0, 1.0), 1.0);\n"
	"}\n";

/* The raster, drawn at the frame's size for the tube to read, with some room
   around it for its soft edge.

   A colour squared is near enough to its light to add the halation there. Its
   root then takes the tube's gamma to the screen's, a power near 1, and that is
   the value times something close to a straight line.

   Red reads fringe further right, which puts its picture that much further
   left, and blue as much the other way. Green stays put as the reference a set
   was converged on. Horizontal only: a vertical offset would need rows and a
   beam profile per channel, and the line structure all but hides it.

   Between two columns, red and blue come out halfway between the mean of the
   colours and the mean of their light. The first has too little light, and
   white letters turn green; the second has all of it, but puts a purple rim
   round them. The texture unit delivers the first. With r for the step from the
   nearer column to the further and s for the further one's share, the second has
   r*r * s*(1 - s) more light. Further out than one column, which the slider only
   reaches beyond its middle, it is the mean of the colours alone.

   Its soft edge is there three times, since a colour tube paints three pictures:
   where red's is narrower the red one ends first, which is how a misconverged
   set gives itself away. */
static const char* p_crtRasterVertexShader =
	PRESENT_PRECISION
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"uniform vec2 FrameSize;\n"     /* 640x480 */
	"uniform float Margin;\n"       /* the room around the picture, in source pixels */
	"uniform float Fringe;\n"       /* offset of red and blue, per source pixel from the middle */
	"attribute vec2 aPosition;\n"   /* in source pixels from the picture's corner */
	"varying vec4 place;\n"         /* where green reads, and the columns of red and blue */
	"varying float apart;\n"        /* source pixels between those two */
	"#ifdef EDGE\n"
	"uniform vec2 Corner;\n"        /* from the picture's edge in to the middle of a corner's circle, and from there out to the last light */
	"varying vec4 beyond;\n"        /* how far out of that middle each part of place is, as a share of the way to the last light */
	"#endif\n"
	"void main()\n"
	"{\n"
	"    vec4 middle = 0.5 * FrameSize.xyxx;\n"
	"    float reach = Fringe * (aPosition.x - middle.x);\n"
	"    vec4 spot = vec4(aPosition, aPosition.x + reach, aPosition.x - reach);\n"
	"    place = spot * PixelSize.xyxx;\n"
	/* The shader divides by it, so it is never 0. */
	"    apart = 2.0 * abs(reach) + 0.0001;\n"
	"#ifdef EDGE\n"
	"    beyond = (abs(spot - middle) / middle - 1.0 + Corner.x) / Corner.y;\n"
	"#endif\n"
	"    gl_Position = vec4((aPosition + Margin) * PixelSize * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

static const char* p_crtRasterShader =
	PRESENT_PRECISION
	"uniform sampler2D decal;\n"
	"uniform sampler2D halation;\n"
	"uniform float Glow;\n"         /* strength of the halation */
	"uniform vec2 Tone;\n"          /* from the tube's gamma to the screen's, see getTone() */
	"varying vec4 place;\n"
	"varying float apart;\n"
	"#ifdef EDGE\n"
	"uniform vec2 PixelSize;\n"
	"uniform vec2 FrameSize;\n"
	"uniform float Falloff;\n"      /* how steep the soft edge is */
	"varying vec4 beyond;\n"
	"#endif\n"

	"void main()\n"
	"{\n"
	"    vec4 spot = place;\n"
	/* A texture of half the size over the same picture: same coordinates. */
	"    vec2 haze = place.xy;\n"
	"#ifdef EDGE\n"
	/* No read past the last pixel's centre. The halation's last pixel is twice
	   as wide, its centre half a source pixel further in. */
	"    vec2 last = (FrameSize - 0.5) * PixelSize;\n"
	"    spot = min(spot, last.xyxx);\n"
	"    haze = min(haze, last - 0.5 * PixelSize);\n"
	"#endif\n"

	/* rise is r*s, see above, and apart 2*s. */
	"    vec3 light = texture2D(decal, spot.xy).rgb;\n"
	"    vec2 mixed = vec2(texture2D(decal, spot.zy).r, texture2D(decal, spot.wy).b);\n"
	"    vec2 rise = mixed - light.rb;\n"
	"    light.rb = mixed;\n"
	"    light *= light;\n"
	"    light.rb += rise * rise * max(1.0 / apart - 0.5, 0.0);\n"
	"    light += Glow * texture2D(halation, haze).rgb;\n"
	"#ifdef EDGE\n"
	/* The light falls with the square of the distance from there, which over so
	   narrow an edge is as good as the distance and takes no root. Along the
	   sides one of its two parts is below 0 and drops out. */
	"    vec4 square = clamp(beyond, 0.0, 1.0);\n"
	"    square *= square;\n"
	"    light *= smoothstep(0.0, 1.0, (1.0 - square.y - square.zxw) * Falloff);\n"
	"#endif\n"
	"    vec3 colour = sqrt(light);\n"
	"    gl_FragColor = vec4(colour * (Tone.x + Tone.y * colour), 1.0);\n"
	"}\n";

/* The tube's vertex shader. */
static const char* p_crtVertexShader =
	PRESENT_PRECISION
	/* present() says what each of these is made of. */
	"uniform vec2 RectMiddle;\n"    /* the picture's place in the window, in clip coordinates */
	"uniform vec2 RectExtent;\n"
	"uniform vec2 Raster;\n"        /* centre of the glass to its edge, in source pixels */
	"uniform vec2 Curve;\n"         /* what the curvature adds to that */
	"uniform vec2 Centre;\n"        /* of the picture, from the first pixel's centre */
	"uniform float Shine;\n"        /* the brightness of the stripes where they are brightest */
	"uniform float Vignette;\n"
	"uniform vec2 HumRoll;\n"       /* the mains hum over the glass: slope and phase */
	"uniform float Hum;\n"          /* and its depth */
	"uniform float Triads;\n"       /* of the mask in half the picture's width */
	"attribute vec4 aPosition;\n"   /* the point on the glass, -1..1 from the centre, and its bend */
	/* The source point in pixels, whole numbers on their centres, then the
	   brightness there and the place in the mask, in triads. */
	"varying vec4 beam;\n"
	"void main()\n"
	"{\n"
	"    vec2 glass = aPosition.xy;\n"
	"    gl_Position = vec4(RectMiddle + glass * RectExtent, 0.0, 1.0);\n"
	"    beam.xy = glass * Raster + aPosition.zw * Curve + Centre;\n"
	/* The hum is a triangle wave and not a sine: at under one grey level
	   nobody can tell. */
	"    beam.z = Shine * (1.0 - Vignette * dot(glass, glass))\n"
	"                   * (1.0 + Hum * abs(fract(glass.y * HumRoll.x + HumRoll.y) - 0.5));\n"
	/* The mask in the output pixel raster, exactly right because a shadow mask
	   sits on the glass and not in the signal. */
	"    beam.w = Triads * (glass.x + 1.0);\n"
	"}\n";

/* The tube. It comes in two builds, see createGL(): with TURN_OFF defined it is
   the tube going dark. */
static const char* p_crtFragmentShader =
	PRESENT_PRECISION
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
	"const float GAMMA_OUT       = " CRT_STR(CRT_GAMMA_OUT) ";\n"
	"uniform float TurnOff;\n"      /* 0 = on, then up to 1 = dark */
	"uniform float Range;\n"        /* the colour at the texture's brightest */
	"uniform vec2 Centre;\n"        /* of the picture, from the first pixel's centre */
	"#endif\n"

	/* present() says what each of these is made of. */
	"uniform sampler2D decal;\n"    /* the raster */
	"uniform sampler2D stripes;\n"
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"uniform vec2 Slope;\n"         /* of the ramp between two pixels */
	"uniform vec2 Level;\n"         /* and where it starts */
	"uniform float Margin;\n"       /* half a pixel and the room around the picture */
	"uniform vec2 Crawl;\n"         /* scan lines per source pixel, and their phase */
	"varying vec4 beam;\n"

	"void main()\n"
	"{\n"
	/* --- switching off ------------------------------------------------ */
	/* pos, from the picture's centre, becomes the point in the shrunken
	   picture; the vignette keeps to the glass. sy and sx are the deflection
	   left in each axis. sy falls exponentially to the line's height, the way
	   a supply runs down, so the picture loses the same share every frame; sx
	   falls from the first frame too, and slows down towards the dot.

	   No hard rectangle shrinks on a real tube. The raster's edge is the
	   beam spot's own soft edge, which blooms as the current piles onto
	   ever fewer lines, and the light scattered in the glass glows round
	   it. As the picture flattens its outline rounds off, from almost the
	   rectangle (a superellipse of high power) to an ellipse, which is the
	   bright line thickest in the middle and thinning towards its ends.
	   The line then shrinks into the dot. All of it in source pixels, which
	   are square. */
	"#ifdef TURN_OFF\n"
	"    vec2 pos = beam.xy - Centre;\n"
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
	/* Held in the picture, whose own soft edge is not the one to be seen
	   round its outline now. */
	"    vec2 src = clamp(pos + Centre, vec2(0.0), 2.0 * Centre);\n"
	"#else\n"
	"    vec2 src = beam.xy;\n"
	"#endif\n"

	/* --- where the beam reads ----------------------------------------- */
	/* Between two columns the hardware interpolates, along sharp-fit's ramp
	   at the border made wider by SOFTNESS. Between two rows it does the same
	   along a ramp fitted to the beam's profile. This is the resampling and it
	   holds the brightness; the stripe is added separately afterwards, letting
	   the slider really start at 0. */
	"    vec2 into = fract(src);\n"
	"    vec2 spot = src - into + Margin + clamp(into * Slope + Level, 0.0, 1.0);\n"
	"    vec3 colour = texture2D(decal, spot * PixelSize).rgb;\n"

	"#ifdef TURN_OFF\n"
	/* The beam's energy goes onto ever fewer rows, and the picture turns
	   into the glowing line it ends as. Late, so that it stays a picture
	   while it is still tall enough to be seen as one. In linear light, as
	   nothing here has to be fast. */
	"    vec3 light = pow(colour * Range, vec3(GAMMA_OUT));\n"
	"    float s3 = squeeze * squeeze * squeeze;\n"
	"    light = mix(light, OFF_COLOUR, s3) * (1.0 + (OFF_GLOW - 1.0) * s3 * squeeze);\n"
	"    colour = pow(light * offCover + OFF_COLOUR * offHaze, vec3(1.0 / GAMMA_OUT)) / Range;\n"
	"#endif\n"

	/* --- mask and scan lines ------------------------------------------ */
	/* Crawl moves the scan lines slowly down. At period 1 and 2x both output
	   rows sit equally far off a line's centre while the crawl rests, and
	   nothing shows but a pulse as it moves: the reason for SCANLINE_PERIOD. */
	"    vec3 stripe = texture2D(stripes, vec2(beam.w, src.y * Crawl.x + Crawl.y)).rgb;\n"
	"    gl_FragColor = vec4(colour * stripe * beam.z, 1.0);\n"
	"}\n";

// From the full picture to the dot gone dark. The shader's OFF_* constants
// split it into the collapse, the shrinking line and the fading dot.
const float U_Crt::TURN_OFF_SECONDS = 0.65f;

namespace
{
	// Where every slider starts, and where one goes back to when config.xml
	// does not name it.
	const float SLIDER_DEFAULT = 0.5f;

	// The mesh. A cell is some 85 pixels wide in a 1024x768 picture, and the
	// curved geometry off by less than a fifth of a source pixel on either axis,
	// two fifths at full curvature. More cells would come closer, but a GPU
	// shades two by two pixels at a time, and does it twice where two triangles
	// meet in them.
	const int CELLS_X = 12;
	const int CELLS_Y = 9;
	// The cells get smaller towards the edge of the glass, where the picture is
	// bent the most. A cell is 1 + CELLS_SHRINK times as large as an even one in
	// the middle, and 1 - 2 * CELLS_SHRINK times right at the edge. With 0 the
	// geometry is off by up to a quarter of a source pixel, and with more than
	// this the large cells in the middle are what is worst.
	const float CELLS_SHRINK = 0.15f;

	// The stripes texture: the mask's three stripes across, one period of the
	// scan lines down. Pixels beside each other read it a third of its width
	// apart, and those below each other about a third of its height, so the whole
	// of it has to fit into a small texture cache. On an Intel HD Graphics (GL
	// 2.1) a picture of 1066x800 takes 2.6 ms longer with 8 KB of it than with 2.
	const int STRIPES_WIDTH = 8;
	const int STRIPES_HEIGHT = 64;

	// The room around the picture in the raster's texture, in source pixels: the
	// soft edge, one beam's offset and a pixel for the interpolation.
	const int RASTER_MARGIN = 6;

	// clamp() lets a NaN through, both of its comparisons being false, and
	// config.xml can hold one: TinyXML reads "nan" as a float.
	float sliderValue(float value)
	{
		return isFiniteFloat(value) ? clamp(value, 0.0f, 1.0f) : SLIDER_DEFAULT;
	}
}

U_Crt::RasterUniforms::RasterUniforms()
{
	halation = -1;
	margin = -1;
	fringe = -1;
	glow = -1;
	tone = -1;
	corner = -1;
	falloff = -1;
}

void U_Crt::RasterUniforms::locate(uint program)
{
	halation = glExtGetUniformLocation(program, "halation");
	margin   = glExtGetUniformLocation(program, "Margin");
	fringe   = glExtGetUniformLocation(program, "Fringe");
	glow     = glExtGetUniformLocation(program, "Glow");
	tone     = glExtGetUniformLocation(program, "Tone");
	corner   = glExtGetUniformLocation(program, "Corner");
	falloff  = glExtGetUniformLocation(program, "Falloff");
}

U_Crt::TubeUniforms::TubeUniforms()
{
	rectMiddle = -1;
	rectExtent = -1;
	raster = -1;
	curve = -1;
	centre = -1;
	shine = -1;
	vignette = -1;
	humRoll = -1;
	hum = -1;
	triads = -1;
	stripes = -1;
	slope = -1;
	level = -1;
	margin = -1;
	crawl = -1;
	turnOff = -1;
	range = -1;
}

void U_Crt::TubeUniforms::locate(uint program)
{
	rectMiddle = glExtGetUniformLocation(program, "RectMiddle");
	rectExtent = glExtGetUniformLocation(program, "RectExtent");
	raster     = glExtGetUniformLocation(program, "Raster");
	curve      = glExtGetUniformLocation(program, "Curve");
	centre     = glExtGetUniformLocation(program, "Centre");
	shine      = glExtGetUniformLocation(program, "Shine");
	vignette   = glExtGetUniformLocation(program, "Vignette");
	humRoll    = glExtGetUniformLocation(program, "HumRoll");
	hum        = glExtGetUniformLocation(program, "Hum");
	triads     = glExtGetUniformLocation(program, "Triads");
	stripes    = glExtGetUniformLocation(program, "stripes");
	slope      = glExtGetUniformLocation(program, "Slope");
	level      = glExtGetUniformLocation(program, "Level");
	margin     = glExtGetUniformLocation(program, "Margin");
	crawl      = glExtGetUniformLocation(program, "Crawl");
	turnOff    = glExtGetUniformLocation(program, "TurnOff");
	range      = glExtGetUniformLocation(program, "Range");
}

U_Crt::Shape::Shape()
{
	vertexBuffer = 0;
	indexBuffer = 0;
	numIndices = 0;
	components = 0;
}

U_Crt::U_Crt()
{
	halationTextureID = 0;
	halationBufferID = 0;
	rasterTextureID = 0;
	rasterBufferID = 0;
	rasterSliders = Vec3f(0.0f, 0.0f, 0.0f);
	stripesTextureID = 0;
	stripesDepth = -1.0f;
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

void U_Crt::Shape::create(const std::vector<Vec2f>& vertices,
						  const std::vector<ushort>& indices,
						  int components)
{
	this->components = components;
	numIndices = static_cast<int>(indices.size());
	glExtGenBuffers(1, &vertexBuffer);
	glExtBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
	glExtBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vec2f), &vertices[0], GL_STATIC_DRAW);
	glExtBindBuffer(GL_ARRAY_BUFFER, 0);
	glExtGenBuffers(1, &indexBuffer);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
	glExtBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(ushort), &indices[0], GL_STATIC_DRAW);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void U_Crt::Shape::destroy()
{
	if(vertexBuffer) { glExtDeleteBuffers(1, &vertexBuffer); vertexBuffer = 0; }
	if(indexBuffer)  { glExtDeleteBuffers(1, &indexBuffer);  indexBuffer = 0; }
}

void U_Crt::Shape::draw() const
{
	glExtBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
	glExtEnableVertexAttribArray(0);
	glExtVertexAttribPointer(0, components, GL_FLOAT, GL_FALSE, components * sizeof(float), reinterpret_cast<const void*>(0));
	glDrawElements(GL_TRIANGLES, numIndices, GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(0));
	glExtDisableVertexAttribArray(0);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	glExtBindBuffer(GL_ARRAY_BUFFER, 0);
	glExtUseProgram(0);
}

bool U_Crt::createGL()
{
	// The base class's program is the tube while it is on.
	if(!Upscaler::createGL()) return false;
	tube.locate(program.id);

	const std::string turnOffSource = std::string("#define TURN_OFF\n") + p_crtFragmentShader;
	if(!turnOffProgram.create(getVertexSource(), turnOffSource.c_str(), "Crt turn-off")) return false;
	turnOffTube.locate(turnOffProgram.id);

	if(!halationProgram.create(p_crtHalationVertexShader, p_crtHalationShader, "Crt halation")) return false;

	if(!rasterProgram.create(p_crtRasterVertexShader, p_crtRasterShader, "Crt raster")) return false;
	raster.locate(rasterProgram.id);

	const std::string edgeVertexSource = std::string("#define EDGE\n") + p_crtRasterVertexShader;
	const std::string edgeSource = std::string("#define EDGE\n") + p_crtRasterShader;
	if(!edgeProgram.create(edgeVertexSource.c_str(), edgeSource.c_str(), "Crt edge")) return false;
	edge.locate(edgeProgram.id);

	// The raster's texture is as large as the frame's, whose unused part leaves
	// room enough for RASTER_MARGIN, and the halation's half that size, so that a
	// point of the picture has the same texture coordinates in both.
	const Vec2i size(nextPow2(frameSize.x), nextPow2(frameSize.y));
	halationTextureID = Texture::createGLTexture(size / 2, 0, true, true, true);
	halationBufferID = createBuffer(halationTextureID);
	rasterTextureID = Texture::createGLTexture(size, 0, true, true, true);
	rasterBufferID = createBuffer(rasterTextureID);
	if(!halationBufferID || !rasterBufferID)
	{
		printfLog("- WARNING: No render target for the Crt filter.\n");
		return false;
	}

	// Black, since nothing is ever drawn beyond RASTER_MARGIN, and the tube reads
	// there for the corners of the glass.
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, rasterBufferID);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);

	rasterRows = Renderer::Recording();

	stripesTextureID = Texture::createGLTexture(Vec2i(STRIPES_WIDTH, STRIPES_HEIGHT), 0, true, true, false);
	stripesDepth = -1.0f;

	createShapes();
	return true;
}

void U_Crt::destroyGL()
{
	Upscaler::destroyGL();
	turnOffProgram.destroy();
	halationProgram.destroy();
	rasterProgram.destroy();
	edgeProgram.destroy();
	tubeShape.destroy();
	halationShape.destroy();
	rasterShape.destroy();
	edgeShape.destroy();
	if(halationBufferID)  { glExtDeleteFramebuffers(1, &halationBufferID);       halationBufferID = 0; }
	if(halationTextureID) { Renderer::inst().deleteTexture(halationTextureID);   halationTextureID = 0; }
	if(rasterBufferID)     { glExtDeleteFramebuffers(1, &rasterBufferID);          rasterBufferID = 0; }
	if(rasterTextureID)    { Renderer::inst().deleteTexture(rasterTextureID);      rasterTextureID = 0; }
	if(stripesTextureID)  { Renderer::inst().deleteTexture(stripesTextureID);    stripesTextureID = 0; }
}

uint U_Crt::createBuffer(uint textureID)
{
	uint id = 0;
	glExtGenFramebuffers(1, &id);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, id);
	glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
							  GL_TEXTURE_2D, textureID, 0);
	const GLenum status = glExtCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
	if(status == GL_FRAMEBUFFER_COMPLETE_EXT) return id;
	glExtDeleteFramebuffers(1, &id);
	return 0;
}

void U_Crt::createShapes()
{
	// The glass, from -1 to 1. Each corner carries its bend as well, which the
	// curvature is multiplied by: x * y^2 across and y * x^2 down, less what the
	// straight lines between the corners get wrong on average. For a square that
	// is a sixth of the squared distance of two corners, too much. For x * y,
	// which counts twice in x * y^2, it is a twelfth of a cell's width times its
	// height, too little, because the line between a cell's two triangles goes
	// from its lower right to its upper left (addCell()).
	std::vector<Vec2f> vertices;
	std::vector<ushort> indices;
	for(int y = 0; y <= CELLS_Y; y++) for(int x = 0; x <= CELLS_X; x++)
	{
		const Vec2f even(2.0f * x / CELLS_X - 1.0f, 2.0f * y / CELLS_Y - 1.0f);
		const Vec2f glass(even.x * (1.0f + CELLS_SHRINK * (1.0f - even.x * even.x)),
						  even.y * (1.0f + CELLS_SHRINK * (1.0f - even.y * even.y)));
		const Vec2f cell((1.0f + CELLS_SHRINK * (1.0f - 3.0f * even.x * even.x)) * 2.0f / CELLS_X,
						 (1.0f + CELLS_SHRINK * (1.0f - 3.0f * even.y * even.y)) * 2.0f / CELLS_Y);
		const float twist = cell.x * cell.y / 6.0f;
		vertices.push_back(glass);
		vertices.push_back(Vec2f(glass.x * (glass.y * glass.y - cell.y * cell.y / 6.0f) + glass.y * twist,
								 glass.y * (glass.x * glass.x - cell.x * cell.x / 6.0f) + glass.x * twist));
		if(x < CELLS_X && y < CELLS_Y) addCell(indices, x, y, CELLS_X + 1);
	}
	tubeShape.create(vertices, indices, 4);

	// The picture in source pixels for the halation, with a border between two
	// cells where a tap comes to the last pixel's centre, since its shader holds
	// it there from then on.
	const float w = static_cast<float>(frameSize.x);
	const float h = static_cast<float>(frameSize.y);
	const float farTap = static_cast<float>(CRT_TAP_X) + 0.5f;
	const float nearTap = static_cast<float>(CRT_TAP_Y) + 0.5f;
	const float halationColumns[] = {0.0f, w - farTap, w - nearTap, w};
	const float halationRows[]    = {0.0f, h - farTap, h - nearTap, h};
	vertices.clear();
	indices.clear();
	for(int y = 0; y < 4; y++) for(int x = 0; x < 4; x++)
	{
		vertices.push_back(Vec2f(halationColumns[x], halationRows[y]));
		if(x < 3 && y < 3) addCell(indices, x, y, 4);
	}
	halationShape.create(vertices, indices);

	// The same for the raster, with its margin. Along the sides the outer cells
	// reach two pixels into the picture, past every read that could go beyond its
	// last pixel, and the next ones are as large as the rounded corners get. One
	// more border is in the middle, where red and blue change sides.
	const float margin = static_cast<float>(RASTER_MARGIN);
	const float cornerX = ceilf(CORNER_RADIUS * 0.5f * w) + 2.0f;
	const float cornerY = ceilf(CORNER_RADIUS * 0.5f * h) + 2.0f;
	const float columns[] = {-margin, 2.0f, cornerX, 0.5f * w, w - cornerX, w - 2.0f, w + margin};
	const float rows[]    = {-margin, 2.0f, cornerY, h - cornerY, h - 2.0f, h + margin};
	vertices.clear();
	indices.clear();
	std::vector<ushort> edgeIndices;
	for(int y = 0; y < 6; y++) for(int x = 0; x < 7; x++)
	{
		vertices.push_back(Vec2f(columns[x], rows[y]));
		if(x == 6 || y == 5) continue;
		const bool isOuter = x % 5 == 0 || y % 4 == 0;
		const bool isCorner = x % 3 == 1 && y % 2 == 1;
		addCell(isOuter || isCorner ? edgeIndices : indices, x, y, 7);
	}
	rasterShape.create(vertices, indices);
	edgeShape.create(vertices, edgeIndices);
}

void U_Crt::addCell(std::vector<ushort>& indices,
					int x,
					int y,
					int verticesPerRow)
{
	const int first = y * verticesPerRow + x;
	const int corners[6] = {first, first + 1, first + verticesPerRow,
							first + verticesPerRow, first + 1, first + verticesPerRow + 1};
	for(int i = 0; i < 6; i++) indices.push_back(static_cast<ushort>(corners[i]));
}

void U_Crt::updateStripes(float lineDepth)
{
	if(stripesDepth == lineDepth) return;
	stripesDepth = lineDepth;

	// Across, one stripe out of three is bright and the other two dimmed: the
	// first for red, the second for green, the third for blue. Each is two or
	// three texels wide, so that an output pixel, which reads the middle of one,
	// gets it pure. Down, the scan line, brightest in the middle. All of it as a
	// share of the brightest spot, which present() puts back.
	const float dim = colourFactor(1.0f - MASK_STRENGTH);
	uchar pixels[STRIPES_HEIGHT][STRIPES_WIDTH][4];
	for(int y = 0; y < STRIPES_HEIGHT; y++)
	{
		const float distance = (y + 0.5f) / STRIPES_HEIGHT - 0.5f;
		const float line = lineBrightness(lineDepth, distance) / lineBrightness(lineDepth, 0.0f);
		for(int x = 0; x < STRIPES_WIDTH; x++)
		{
			const int stripe = 3 * (2 * x + 1) / (2 * STRIPES_WIDTH);	// that the texel's middle is in
			for(int i = 0; i < 4; i++)
				pixels[y][x][i] = static_cast<uchar>(255.0f * line * (stripe == i ? 1.0f : dim) + 0.5f);
		}
	}
	glBindTexture(GL_TEXTURE_2D, stripesTextureID);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, STRIPES_WIDTH, STRIPES_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
}

void U_Crt::bindSecondTexture(uint textureID)
{
	glExtActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, textureID);
	glExtActiveTexture(GL_TEXTURE0);
}

void U_Crt::prepare(const PresentContext& context)
{
	// In a level nothing changes on the panel most of the time. Its rows are the
	// raster's first from the bottom, and there they still are from the frame
	// before. A row of the raster takes in the halation of the rows next to it, and
	// that reads the frame CRT_TAP_X rows further away, each time between two of
	// them. One more is to be safe.
	const Renderer::Recording& rows = Renderer::inst().getWatched();
	const Vec3f sliders(bloom, curvature, convergence);
	int firstRow = 0;
	if(rows == rasterRows && sliders == rasterSliders)
		firstRow = context.frameSize.y - Renderer::WATCHED_ROWS - (static_cast<int>(CRT_TAP_X) + 3);
	else
	{
		rasterRows = rows;
		rasterSliders = sliders;
	}
	if(firstRow) glEnable(GL_SCISSOR_TEST);

	// --- the halation ---

	// At 0 the raster's pass multiplies whatever the texture holds by 0.
	if(bloom > 0.0f)
	{
		glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, halationBufferID);
		glViewport(0, 0, context.textureSize.x / 2, context.textureSize.y / 2);
		glScissor(0, firstRow / 2, context.textureSize.x / 2, context.textureSize.y / 2);
		halationProgram.use(context);
		halationShape.draw();
	}

	// --- the raster ---

	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, rasterBufferID);
	glViewport(0, 0, context.textureSize.x, context.textureSize.y);
	glScissor(0, RASTER_MARGIN + firstRow, context.textureSize.x, context.textureSize.y);
	bindSecondTexture(halationTextureID);

	// A white pixel with nothing but white around it is above 1, and the
	// texture ends there: it holds the colours as a share of getRange().
	const float range = getRange();
	const Vec2f tone = getTone();
	// The soft edge, in halves of the picture. The light is down to a half at
	// softness outside the picture and gone at twice that, so that the picture
	// keeps all of it. The shader goes by the square of the distance from the
	// middle of a corner's circle, which rises by 4 * radius * softness from one
	// end of the edge to the other, half of that beyond the radius. A flat picture
	// fills the glass and has no edge.
	Vec2f corner(0.0f, 2.0f);
	float falloff = 1.0f;
	if(curvature > 0.0f)
	{
		const float softness = 2.0f * EDGE_ROWS / context.frameSize.y;
		const float radius = max(CORNER_RADIUS * curvature, 2.0f * softness);
		corner = Vec2f(radius - softness, sqrtf(radius * (radius + 2.0f * softness)));
		falloff = corner.y * corner.y / (4.0f * radius * softness);
	}
	for(int i = 0; i < 2; i++)
	{
		const PresentProgram& current = i ? edgeProgram : rasterProgram;
		const RasterUniforms& uniforms = i ? edge : raster;
		current.use(context);
		if(uniforms.halation >= 0) glExtUniform1i(uniforms.halation, 1);
		PresentProgram::setUniform(uniforms.margin, static_cast<float>(RASTER_MARGIN));
		PresentProgram::setUniform(uniforms.fringe, 2.0f * convergence * CONVERGENCE_MAX / context.frameSize.x);
		PresentProgram::setUniform(uniforms.glow, BLOOM_STRENGTH * bloom);
		PresentProgram::setUniform(uniforms.tone, Vec2f(tone.x / range, tone.y / range));
		PresentProgram::setUniform(uniforms.corner, corner);
		PresentProgram::setUniform(uniforms.falloff, falloff);
		(i ? edgeShape : rasterShape).draw();
	}
	Renderer::inst().sendOff();

	if(firstRow) glDisable(GL_SCISSOR_TEST);
	bindSecondTexture(0);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
	glViewport(0, 0, context.displaySize.x, context.displaySize.y);

	updateStripes(getLineDepth());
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

	const Vec2f display = static_cast<Vec2f>(context.displaySize);
	PresentProgram::setUniform(uniforms.rectMiddle, Vec2f((2 * context.rectPosition.x + context.rectSize.x) / display.x - 1.0f,
														  (2 * context.rectPosition.y + context.rectSize.y) / display.y - 1.0f));
	PresentProgram::setUniform(uniforms.rectExtent, Vec2f(context.rectSize.x / display.x, context.rectSize.y / display.y));

	const Vec2f raster((1.0f + overscan) * halfFrame.x, (1.0f + overscan) * halfFrame.y);
	PresentProgram::setUniform(uniforms.raster, raster);
	PresentProgram::setUniform(uniforms.curve, Vec2f(curvature * CURVE_X * raster.x, curvature * CURVE_Y * raster.y));
	PresentProgram::setUniform(uniforms.centre, Vec2f(halfFrame.x - 0.5f, halfFrame.y - 0.5f));

	// --- the resampling ---

	// Across: sharp-fit's ramp at a pixel border is 1/N source pixels wide,
	// this one is SOFTNESS wider, and that is the limited bandwidth.
	//
	// Down: the beam is a Gaussian, exp(-(distance / width)^2), which makes
	// the upper row's weight 1 / (1 + exp(-2x / width^2)) with x running from
	// -0.5 on the lower row to 0.5 on the upper. The ramp is the straight line
	// through its middle and the points 0.25 to either side.
	const float prescale = PresentProgram::getPrescale(context).x;
	const Vec2f slope(max(prescale / (1.0f + SOFTNESS * prescale), 1.0f),
					  (1.0f / (1.0f + expf(-0.5f / (BEAM_WIDTH * BEAM_WIDTH))) - 0.5f) / 0.25f);
	PresentProgram::setUniform(uniforms.slope, slope);
	PresentProgram::setUniform(uniforms.level, Vec2f(0.5f - 0.5f * slope.x, 0.5f - 0.5f * slope.y));
	PresentProgram::setUniform(uniforms.margin, RASTER_MARGIN + 0.5f);

	// One of the mask's stripes for every output pixel.
	PresentProgram::setUniform(uniforms.triads, context.rectSize.x / 6.0f);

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

	// Half a source pixel on, since the shader counts from the first row's
	// centre and the lines from its edge.
	PresentProgram::setUniform(uniforms.crawl, Vec2f(1.0f / SCANLINE_PERIOD,
		0.5f / SCANLINE_PERIOD + crawlPhase + scanFlicker * CRAWL_JITTER * wobble));

	// --- the factors on the light ---

	// The vignette, right at the glass's edge midpoints.
	PresentProgram::setUniform(uniforms.vignette, 1.0f - colourFactor(1.0f - 0.5f * VIGNETTE * (1.0f + overscan) * (1.0f + overscan)));

	// The flicker. Its two terms oscillate about zero, so the mean brightness
	// stays put. The hum's wave runs from humLow in its trough, which is in
	// Shine, up by twice its depth, and stands where a sine would.
	const float humDepth = flicker * HUM_DEPTH / GAMMA_OUT;
	const float humLow = 1.0f - humDepth;
	PresentProgram::setUniform(uniforms.hum, 4.0f * humDepth / humLow);
	PresentProgram::setUniform(uniforms.humRoll, Vec2f(0.5f * HUM_BARS, 0.5f * HUM_BARS - HUM_ROLLS * cycle + 0.75f));

	// Everything that is the same all over: the brightest spot of the stripes,
	// and what the texture holds as 1. Divided by the mask's mean, it lets
	// through exactly as much light as no mask at all.
	const float maskMean = (1.0f + 2.0f * (1.0f - MASK_STRENGTH)) / 3.0f;
	const float range = getRange();
	PresentProgram::setUniform(uniforms.shine, colourFactor(BRIGHTNESS * (1.0f + flicker * FLICKER_DEPTH * wobble) / maskMean)
											   * lineBrightness(getLineDepth(), 0.0f) * humLow * range);
	PresentProgram::setUniform(uniforms.range, range);
	PresentProgram::setUniform(uniforms.turnOff, turnOff);

	if(uniforms.stripes >= 0) glExtUniform1i(uniforms.stripes, 1);
	bindSecondTexture(stripesTextureID);
	glBindTexture(GL_TEXTURE_2D, rasterTextureID);
	tubeShape.draw();
	bindSecondTexture(0);
}

float U_Crt::getLineDepth() const
{
	// A squeezed picture squeezes its lines too, finer than the mask; they go
	// before they turn into a moire.
	const float squeeze = min(turnOff / static_cast<float>(CRT_OFF_V_END), 1.0f);
	return scanline * max(1.0f - 2.0f * squeeze, 0.0f);
}

float U_Crt::lineBrightness(float lineDepth,
							 float distance)
{
	// A Gaussian over its own mean, so that it averages 1 and the stripes cost
	// no brightness however narrow the beam; the mean is taken from five
	// samples. As a factor on the light it is 1 at the slider's 0 and that at 1.
	const float beam = 1.0f / (BEAM_WIDTH * BEAM_WIDTH);
	const float mean = 0.2f * (expf(-0.0025f * beam) + expf(-0.0225f * beam) + expf(-0.0625f * beam) +
							   expf(-0.1225f * beam) + expf(-0.2025f * beam));
	return colourFactor(1.0f + lineDepth * (expf(-distance * distance * beam) / mean - 1.0f));
}

Vec2f U_Crt::getTone()
{
	// Right at 1 and at 0.4, and less than two grey levels off between them and
	// below.
	const float slope = (powf(0.4f, GAMMA_IN / GAMMA_OUT - 1.0f) - 1.0f) / (0.4f - 1.0f);
	return Vec2f(1.0f - slope, slope);
}

float U_Crt::getRange() const
{
	const Vec2f tone = getTone();
	const float brightest = sqrtf(1.0f + BLOOM_STRENGTH * bloom);
	return brightest * (tone.x + tone.y * brightest);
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
