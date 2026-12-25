#include "pch.h"
#include "u_sharpfit.h"

/* "SharpFit" - the nearest look at a fractional scale.

   In effect: nearest-upscale the 640x480 frame by the smallest integer N that
   makes it at least as large as the destination, then resample that down to
   the actual size. Nearest alone needs an integer ratio or it doubles some
   source pixels and not others; here the fractional remainder falls into the
   second step, where it makes a soft edge about a pixel wide instead of
   uneven stroke widths.

   One fetch does both. Bilinear over a nearest-upscaled image is piecewise
   linear: constant within a source pixel, with a ramp exactly 1/N source
   pixels wide at every border. Sampling the original texture bilinearly
   after putting the coordinate through that same function gives exactly
   that. In one dimension, with t the way from one pixel's centre to the next
   (0..1) and the border between them at 0.5:

       f = clamp((t - 0.5) * N + 0.5, 0, 1)

   At 0 and 1 f sits on a texel's centre, as sharp as nearest, and between
   them runs the ramp. At N = 1 it is as wide as the pixel and plain bilinear
   is left. Checked against a real two-pass version: pixel-identical at integer
   scales, and at fractional ones at most 1 apart in a channel - the 8-bit
   rounding of the intermediate image, which only the two-pass version has.

   It MUST sample with GL_LINEAR: the hardware interpolation is the second
   half of the filter. With GL_NEAREST the remapped coordinate lands back on
   the texel it started from and the result is plain nearest.

   Known in emulator circles as "sharp bilinear" (Themaister, libretro);
   derived afresh here, no code borrowed.

   No #version: the source compiles as GLSL 110 on the desktop and as GLSL ES
   100. */
static const char* p_sharpFitVertexShader =
	PRESENT_PRECISION
	"uniform vec2 PixelSize;\n"     /* of a source pixel, in texture coordinates */
	"attribute vec2 aPosition;\n"
	"attribute vec2 aTexCoord;\n"
	"varying vec2 texel;\n"         /* in source pixels, whole numbers on their centres */
	"void main()\n"
	"{\n"
	"    texel = aTexCoord / PixelSize - 0.5;\n"
	"    gl_Position = vec4(aPosition, 0.0, 1.0);\n"
	"}\n";

static const char* p_sharpFitFragmentShader =
	PRESENT_PRECISION
	"uniform sampler2D decal;\n"
	"uniform vec2 PixelSize;\n"
	"uniform vec2 FrameSize;\n"     /* 640x480 */
	"uniform vec2 Prescale;\n"      /* N, integer, >= 1 */
	"varying vec2 texel;\n"
	"void main()\n"
	"{\n"
	"    vec2 t = fract(texel);\n"
	"    vec2 p = texel - t + clamp((t - 0.5) * Prescale + 0.5, 0.0, 1.0);\n"
	/* The texture clamps at its left and bottom edge by itself. At the other
	   two the unused part of it lies beyond. */
	"    p = min(p, FrameSize - 1.0);\n"
	"    gl_FragColor = vec4(texture2D(decal, (p + 0.5) * PixelSize).rgb, 1.0);\n"
	"}\n";

U_SharpFit::U_SharpFit()
{
}

U_SharpFit::~U_SharpFit()
{
}

const char* U_SharpFit::getVertexSource() const
{
	return p_sharpFitVertexShader;
}

const char* U_SharpFit::getFragmentSource() const
{
	return p_sharpFitFragmentShader;
}
