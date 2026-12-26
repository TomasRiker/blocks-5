#ifndef _U_CRT_H
#define _U_CRT_H

#include "upscaler.h"

/*** "CRT monitor" - a screen from the nineties ***/

// Everything that gives this filter its character is a const at the top of
// u_crt.cpp, meant to be edited; the sliders here are the ones that are matters
// of taste rather than tuning. Six shape the picture, and the seventh is how
// long restarting a level rewinds the tape (CF_Rewind).
//
// The barrel distortion goes through the mouse as well: warpToSource() is the
// shader's formula once more in C++, warpToOutput() its inverse, and
// Engine::getCursorPosition() hangs off it.
class U_Crt : public Upscaler
{
public:
	U_Crt();
	~U_Crt();

	const char* getName() const { return "Crt"; }
	// The halation and the convergence read between the pixels.
	GLint getTextureFilter() const { return GL_LINEAR; }

	// Two builds of the tube, on and going dark, and what is drawn ahead of it
	// into textures: the halation and the raster, whose edge has a build of its
	// own.
	bool createGL();
	void destroyGL();

	// Draws the halation and the raster.
	void prepare(const PresentContext& context);
	void present(const PresentContext& context);

	Vec2f warpToSource(const Vec2f& p) const;
	Vec2f warpToOutput(const Vec2f& s) const;

	// How far the raster stands back from the edge of the glass, in fractions
	// of half the picture width - room for the soft edge and the colour
	// fringes at the edge midpoints too. At curvature 0 it is 0, and the
	// picture then covers exactly what the other filters cover.
	float getOverscan() const;
	bool distortsCursor() const { return curvature > 0.0f; }

	void loadConfig(TiXmlElement* p_config);
	void saveConfig(TiXmlElement* p_config);

	// The sliders, 0..1 each; they take effect at once, with no recompile of
	// the shader, the rewind at the next restart. 0 means "effect off" on
	// every one of them.
	float getScanline() const { return scanline; }
	float getCurvature() const { return curvature; }
	float getBloom() const { return bloom; }
	float getFlicker() const { return flicker; }
	float getScanFlicker() const { return scanFlicker; }
	float getConvergence() const { return convergence; }
	float getRewind() const { return rewind; }
	void setScanline(float value);
	void setCurvature(float value);
	void setBloom(float value);
	void setFlicker(float value);
	void setScanFlicker(float value);
	void setConvergence(float value);
	void setRewind(float value);

	// Switching the tube off when the game quits: how long it takes, and how
	// far it has got, 0 for a tube that is on.
	static const float TURN_OFF_SECONDS;
	void setTurnOff(float progress) { turnOff = progress; }

protected:
	const char* getVertexSource() const;
	const char* getFragmentSource() const;

private:
	// The uniform locations of the raster's shader and of the tube's, one set for
	// each of their two builds. One per line: the constructor check in
	// Tools/verify.py reads "Type name;" and misses a combined declaration.
	struct RasterUniforms
	{
		RasterUniforms();
		void locate(uint program);

		int halation;
		int margin;
		int fringe;
		int glow;
		int tone;
		int corner;
		int falloff;
	};

	struct TubeUniforms
	{
		TubeUniforms();
		void locate(uint program);

		int rectMiddle;
		int rectExtent;
		int raster;
		int curve;
		int centre;
		int shine;
		int vignette;
		int humRoll;
		int hum;
		int triads;
		int stripes;
		int slope;
		int level;
		int margin;
		int crawl;
		int turnOff;
		int range;
	};

	// Cells of two triangles each, in buffers of their own.
	struct Shape
	{
		Shape();
		// With four components a vertex is two entries of the vector.
		void create(const std::vector<Vec2f>& vertices, const std::vector<ushort>& indices, int components = 2);
		void destroy();
		// Draws through the bound program and cleans up the state.
		void draw() const;

		uint vertexBuffer;
		uint indexBuffer;
		int numIndices;
		int components;
	};

	// A framebuffer object that draws into the texture, 0 where the driver
	// can't.
	static uint createBuffer(uint textureID);
	void createShapes();
	static void addCell(std::vector<ushort>& indices, int x, int y, int verticesPerRow);
	void updateStripes(float lineDepth);
	static void bindSecondTexture(uint textureID);

	// How deep the scan lines are, 0..1, and the factor they are on the colours
	// that far from a line's middle, in line periods.
	float getLineDepth() const;
	static float lineBrightness(float lineDepth, float distance);
	// From the tube's gamma to the screen's: the factor on a colour is x plus y
	// times the colour. And the most that can come of it, halation included.
	static Vec2f getTone();
	float getRange() const;

	TubeUniforms tube;
	PresentProgram turnOffProgram;
	TubeUniforms turnOffTube;
	Shape tubeShape;

	PresentProgram halationProgram;
	Shape halationShape;
	uint halationTextureID;
	uint halationBufferID;

	PresentProgram rasterProgram;
	RasterUniforms raster;
	PresentProgram edgeProgram;
	RasterUniforms edge;
	Shape rasterShape;
	Shape edgeShape;
	uint rasterTextureID;
	uint rasterBufferID;
	// What the raster's last rows were made from: what the frame's were drawn with,
	// and the sliders that go into it
	Renderer::Recording rasterRows;
	Vec3f rasterSliders;

	uint stripesTextureID;
	// The scan lines' depth the texture was made for.
	float stripesDepth;

	// The frame size as it last stood in the PresentContext; getOverscan() uses
	// it to convert source rows and columns into fractions of the picture.
	Vec2i frameSize;
	// The scan-line crawl in line periods, and the clock it last moved at.
	float crawlPhase;
	uint crawlTicks;

	float scanline;
	float curvature;
	float bloom;
	float flicker;
	float scanFlicker;
	float convergence;
	float rewind;
	float turnOff;
};

#endif
