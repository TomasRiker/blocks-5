#ifndef _RENDERER_H
#define _RENDERER_H

/*** The one path every quad takes to the screen ***/

// Everything the game draws goes through here: a quad is baked into a stream
// of 32-byte vertices and drawn with the next flush (see flush() below).
// .claude/rules/rendering.md has the design, renderer.cpp the reasons.

#include "renderstate.h"
#include "screenregion.h"

class Texture;

// The stream vertex: 32 bytes, 2D, transform applied and uv normalised.
struct Vertex
{
	Vec2f position;
	Vec2f uv;
	Vec4f color;
};

// The 3D vertex of the crossfades and the credits: 36 bytes, drawn through
// quads3D under a matrix of the caller's own.
struct Vertex3
{
	Vec3f position;
	Vec2f uv;
	Vec4f color;
};

// A corner of a cell of lava, for Renderer::lava: its places in the pictures, in
// their texels, and how much there is of each. The place in the back is one in
// both of its pictures. The alpha hides what is under the lava.
struct LavaVertex
{
	Vec2f position;
	Vec2f edges;
	Vec2f back;
	Vec2f front;
	Vec4f shares;	// the back's two pictures, the front, the alpha
};

// The cached vertex: position and uv in texels, no colour, 16 bytes, so one
// built array can be drawn several times under another colour and offset.
struct QuadVertex
{
	QuadVertex(float px, float py, float u, float v)
		: position(px, py), uv(u, v) {}

	Vec2f position;
	Vec2f uv;
};

class Renderer : public Singleton<Renderer>
{
	friend class Singleton<Renderer>;

public:
	// Why a flush happened, for the histogram the test hook reports.
	enum FlushReason
	{
		FR_TEXTURE,   // the next quad samples another texture
		FR_BLEND,     // the next quad blends differently
		FR_SCOPE,     // a scope began or ended
		FR_FULL,      // the stream held its 16384 quads
		FR_EXPLICIT,  // a clear, a copy, a 3D draw, a target switch
		FR_FRAME,     // the end of the frame
		FR_DIRECT,    // a DirectGL bracket opening
		FR_COUNT
	};

	struct Stats
	{
		uint flushes;               // every flush, drawing or not
		uint draws;                 // the flushes that drew
		uint quads;                 // quads those draws put up
		uint drawsByReason[FR_COUNT];
	};

	// Once the GL context stands, after GLExtensions::init; stops the game
	// where the program will not link.
	void init();

	// Per frame: the frame's projection, the stack on the identity, no
	// scissor.
	void frameBegin(const Vec2i& size);
	void frameEnd();

	// Sends the GPU off with all that is drawn so far, while the processor works
	// out the rest. By itself a driver may hold the draws back until it has
	// collected enough of them, and the GPU idles meanwhile. The browser decides
	// that for itself.
	void sendOff();

	// A target of another size for the length of a bake, which
	// Engine::beginRenderToTexture binds the framebuffer around: its
	// projection, an identity transform, no scissor. endTarget puts all three
	// back. Both flush.
	void beginTarget(uint textureId, const Vec2i& size);
	void endTarget();

	// --- the state a quad is drawn under ---------------------------------
	//
	// setTexture binds for real as well, so that a raw upload or copy right
	// after it lands in that texture.
	void setTexture(const TextureRef& texture);
	void setBlend(BlendMode blend);
	const RenderState& state() const { return current; }

	// glDeleteTextures for one, after a flush.
	void deleteTexture(uint id);

	// --- the transform, baked on the CPU -----------------------------------
	//
	// A 2D affine stack, applied at submission, so a change of it never
	// breaks a batch.
	void push();
	void pop();
	void translate(float x, float y);
	void scale(float x, float y);
	void rotate(float degrees);
	void loadIdentity();
	// Where the current transform puts p.
	Vec2f transformed(const Vec2f& p) const;

	// --- drawing -------------------------------------------------------------
	//
	// Positions in the caller's space, uv in texels of the state's texture,
	// colours as given (the program clamps them to 0..1).

	// A sprite as Engine::renderSprite defines it, under the current state.
	void sprite(const Vec2f& position, const Vec2i& halfSize, const Vec2i& otherHalf,
				int u0, int u1, int v0, int v1,
				const Vec4f& color, float rotation, float scaling);

	// A built array of quads under one colour: the tile grid, the font, the
	// GUI's frames.
	void quads(const RenderState& s, const QuadVertex* p_vertices, uint count, const Vec4f& color);

	// The same from positions alone, flat: the font's keycap frames.
	void quads(const Vec2f* p_positions, uint count, const Vec4f& color);

	// Quads with a colour per vertex: the particle systems.
	void quads(const RenderState& s, const Vertex* p_vertices, uint count);

	// Quads that share their corners, each call one draw: the distortion grid. corners
	// has the numbers of four vertices for each. A vertex is worked out once however
	// many quads have it, which counts where a driver does that on the processor.
	void mesh(const RenderState& s, const std::vector<Vertex>& vertices, const std::vector<ushort>& corners);

	// One quad from four corners in order, one colour or a colour a corner;
	// the last is flat with a colour a corner, the GUI's gradients.
	void quad(const RenderState& s, const Vec2f* p_corners, const Vec2f* p_uvs, const Vec4f& color);
	void quad(const RenderState& s, const Vec2f* p_corners, const Vec2f* p_uvs, const Vec4f* p_colors);
	void quad(const Vec2f* p_corners, const Vec4f* p_colors);

	// Rectangles of the target, whatever the transform, out of a picture as large
	// as it is: every pixel from its own place. wipe() clears them to nothing.
	void rects(const RenderState& s, const ScreenRegion::Rects& rects, const Vec4f& color);
	void wipe(const ScreenRegion::Rects& rects);

	// Triangles, three vertices each: the hint's note mesh, the star wipe,
	// the scrollbar arrows.
	void triangles(const RenderState& s, const Vertex* p_vertices, uint count);
	void triangles(const Vec2f* p_positions, const Vec4f* p_colors, uint count);

	// Quads in 3D under a matrix of the caller's own, projection included
	// (vec.h's Mat4 builds one as GL did), each call one draw: the four 3D
	// crossfades and the credits' stars. The 2D stack does not apply.
	void quads3D(const RenderState& s, const Mat4& transform, const Vertex3* p_vertices, uint count, bool cullBackFaces);

	// The night vision, one draw of a program of its own: a copy of the frame in
	// shades of green, the darker the more alpha it has, under two layers of the
	// grain picture.
	void nightVision(const TextureRef& copy, const TextureRef& grain, const Vec2f* p_corners,
					 const Vec2f* p_grainUvs1, const Vec2f* p_grainUvs2);

	// A layer of the weather: a picture, and the matrix that takes the caller's
	// coordinates to those GL samples it with. The whole texture must be the
	// picture, which is only true of a WM_REPEAT one, and nothing checks it.
	struct WeatherLayer
	{
		WeatherLayer(const TextureRef& picture, const Mat4& scroll, float brightness, float alpha)
			: textureID(picture.id), scroll(scroll), brightness(brightness), alpha(alpha) {}

		uint textureID;
		Mat4 scroll;
		float brightness;
		float alpha;
	};

	// The weather, one draw of a program of its own: up to three effects (rain,
	// snow, clouds) with the same number of layers each, up to three, from the
	// bottom up. light, from 0 to 1, dims them and what they are drawn over. One
	// with a colour takes pictures that are opaque all over, and layers that leave
	// at least half of what is below.
	void weather(const std::vector<WeatherLayer>& layers, int layersPerEffect, const Vec2f* p_corners, const Vec3f& light);

	// The lava, one draw of a program of its own. It adds up the back's two pictures
	// and the front's, cuts that by the alpha of the picture of the edges and lays it
	// over what is there. Where quads overlap, only the first may have an alpha.
	void lava(const TextureRef& back1, const TextureRef& back2, const TextureRef& front, const TextureRef& edges,
			  const std::vector<LavaVertex>& vertices);

	// Flat geometry, all under the current blend; a point is the disc of
	// the built-in texture.
	void rect(const Vec2f& min, const Vec2f& max, const Vec4f& color);
	void line(const Vec2f& a, const Vec2f& b, float width, const Vec4f& color);
	void polyline(const std::vector<Vec2f>& points, float width, const Vec4f& color, bool closed = false);
	void point(const Vec2f& p, float size, const Vec4f& color);

	// A one-pixel line on the pixels GL's rasterizer lit for it, and the
	// four of a rectangle's outline; the colour runs from a to b.
	void hairline(const Vec2f& a, const Vec2f& b, const Vec4f& colorA, const Vec4f& colorB);
	void hairline(const Vec2f& a, const Vec2f& b, const Vec4f& color) { hairline(a, b, color, color); }
	void hairlineRect(const Vec2f& min, const Vec2f& max, const Vec4f& color);

	// A dashed polyline: `on` units drawn, `off` skipped, from `phase`
	// along the path - the editor's marching ants.
	void dashes(const std::vector<Vec2f>& points, float width, const Vec4f& color,
				float on, float off, float phase, bool closed);

	// Clears flush first, because they replace what was drawn; the scissor
	// and the mask apply to them as to a draw.
	void clear(const Vec4f& color);

	// The target's pixels from its origin, size wide, into a texture at
	// destination, after a flush.
	void copyFrame(uint textureId, const Vec2i& destination, const Vec2i& size);

	// The same copy from a corner of the target other than its origin: what
	// moves a picture from one atlas page to another. Source and destination
	// are both in GL's coordinates, so nothing is flipped on the way.
	void copyRegion(uint textureId, const Vec2i& destination, const Vec2i& source, const Vec2i& size);

	// Whoever uploads into a texture says so, or what is drawn from it would look
	// the same to a Recording as before. The copies above and beginTarget do it.
	void textureWritten(uint textureId) { textureWrites[textureId]++; }

	// --- the rare state, as scopes ------------------------------------------
	//
	// Each flushes at both ends and puts the previous value back. Drawing
	// inside one is ordinary batched drawing.

	class ColorMaskScope
	{
	public:
		ColorMaskScope(bool r, bool g, bool b, bool a);
		~ColorMaskScope();
	private:
		bool previous[4];
	};

	// What is drawn takes its alpha off the target's instead of adding it.
	class SubtractAlphaScope
	{
	public:
		SubtractAlphaScope();
		~SubtractAlphaScope();
	private:
		bool previous;
	};

	// Clip to a rectangle of the target, top-left origin; one inside
	// another clips to their intersection.
	class ScissorScope
	{
	public:
		ScissorScope(const Vec2i& position, const Vec2i& size);
		~ScissorScope();
	private:
		bool previousOn;
		Vec2i previousPosition;
		Vec2i previousSize;
	};

	// What a draw can reach of the target: that rectangle, or all of it
	ScreenRegion::Rect getClip() const;

	// What was drawn: enough to tell whether it is the same as another time, and
	// where on the target it would be. One that nothing was recorded into yet, or
	// that something is missing from, is like no other.
	class Recording
	{
	public:
		Recording() : complete(false) {}
		void clear();
		bool operator == (const Recording& rhs) const;
		void addTo(ScreenRegion* p_region) const;

	private:
		friend class Renderer;

		// Compared byte by byte, so there must be no padding between the members.
		struct Batch
		{
			uint textureID;
			uint textureWrites;	// as many as there had been by then
			BlendMode blend;
			uint subtractAlpha;
			bool colorMask[4];
			ScreenRegion::Rect clip;
			uint end;	// of its vertices
		};
		std::vector<Batch> batches;
		std::vector<Vertex> vertices;
		bool complete;
	};

	// What was drawn into the frame's rows from WATCHED_ROWS on, which in a level
	// are the panel's. The draws of the programs of their own and the 3D quads
	// leave no vertices here, so where one reaches into these rows, the recording
	// is not complete.
	enum { WATCHED_ROWS = 400 };
	const Recording& getWatched() const { return watched; }

	// A dry run: what is drawn goes into the recording and not onto the target,
	// all but the 3D quads, the meshes, the weather, the lava and the night vision.
	class RecordScope
	{
	public:
		RecordScope(Recording* p_recording);
		~RecordScope();
	private:
		Recording* p_previous;
	};

	// Raw GL for the length of a bracket: the constructor flushes, so that
	// what the raw code reads or replaces is on the target, and the
	// destructor makes the renderer forget what GL holds.
	class DirectGL
	{
	public:
		DirectGL();
		~DirectGL();
	};

	// --- measuring ----------------------------------------------------------
	const Stats& stats() const { return counters; }
	void resetStats();

	// -flushall: a flush after every quad.
	void setFlushAll(bool on) { flushAll = on; }
	// -vertexshader and -novertexshader, before init() and natively only: the programs
	// always or never have one. Otherwise init() takes the faster way.
	void setVertexShader(bool on) { vertexShaderUse = on ? VSU_ALWAYS : VSU_NEVER; }

private:
	Renderer();
	~Renderer();

	// Put up everything queued, under the state it was queued against: on a
	// state change, a scope, a full stream, a clear, a copy, a texture
	// deletion, a 3D draw, a target switch, -flushall, the frame's end or a
	// DirectGL bracket opening. Nothing outside asks for one.
	void flush(FlushReason reason = FR_EXPLICIT);

	// Forget what GL is holding, and nothing else; the bracket's destructor.
	void invalidate();

	// x' = m00 * x + m01 * y + tx; y' = m10 * x + m11 * y + ty. Float, as
	// GL's matrix stack was.
	struct Transform
	{
		void apply(float x, float y, float* p_outX, float* p_outY) const;

		float m00, m01, m10, m11, tx, ty;
		bool translationOnly;
	};

	// What beginTarget saves for endTarget.
	struct Target
	{
		Mat4 projection;
		Vec2i size;
		bool scissorOn;
		Vec2i scissorPosition;
		Vec2i scissorSize;
	};

	enum { MAX_EFFECTS = 3, MAX_LAYERS = 3, MAX_SETS = (MAX_EFFECTS * MAX_LAYERS + 1) / 2 };

	// A program, and what its vertices hold in this order: a position, sets of two
	// or four numbers, which are places in its pictures, and a colour.
	struct Program
	{
		Program() : id(0), uniformProjection(-1), hasColor(false) {}

		uint id;
		int uniformProjection;
		std::vector<int> sets;	// how many numbers each has
		bool hasColor;
	};

	struct WeatherProgram : public Program
	{
		int uniformLight;
		int uniformShade[MAX_EFFECTS * MAX_LAYERS];
	};

	void submit(const RenderState& s, const float* p_x, const float* p_y,
				const float* p_u, const float* p_v, const Vec4f* p_colors);
	void submitFlat(const float* p_x, const float* p_y, const Vec4f& color);
	void joinWedge(const Vec2f& a, const Vec2f& prevDir, const Vec2f& prevUp,
				   const Vec2f& dir, const Vec2f& up, const Vec4f& color);
	// A quad already in the target's pixels.
	void pushQuad(const RenderState& s, const Vec2f* p_positions, const Vec2f* p_uvs, const Vec4f* p_colors);
	void requireState(const RenderState& s);
	// Room for the next *p_count of the wanted quads, handed over by queueQuads.
	Vertex* makeRoom(const RenderState& s, uint wanted, uint* p_count);
	void queueQuads(const RenderState& s, uint count);
	void applyRareState();
	// Whether the programs go without vertex shaders
	void chooseVertexStage();
	// False where one will not be built without a vertex shader. If one won't with
	// it, the game stops.
	bool buildPrograms();
	bool buildWeatherProgram(int effects, int layersPerEffect);
	bool build(Program* p_program, const char* p_whose, const std::string& fragmentShader,
			   const std::vector<int>& sets, bool hasColor);
	void useProgram(const Program& program);
	// Switches on the arrays that the program reads and all others off, because a
	// driver may read whatever is on. Without a program all are off.
	void enableArrays(const Program* p_program);
	void loadProjection(const Program& program, const Mat4& matrix);
	// Uploads the vertices, whose positions have 2 or 3 dimensions, and draws them as
	// quads, under the program and the state that are set.
	void drawQuads(const Program& program, const void* p_vertices, uint numVertices, uint count, int dimensions = 2);
	// One draw of its own: what is queued goes up first, then the state is set, one
	// texture a unit.
	void beginOwnDraw(const Program& program, const Mat4& matrix, const std::vector<uint>& textures, BlendMode blend);
	void drawOwnQuads(const Program& program, const void* p_vertices, uint numVertices, uint count, int dimensions = 2);
	void applyState();
	void record(Recording* p_into, const RenderState& s, const Vertex* p_vertices, uint count) const;
	bool isWatched() const;
	void watch(const RenderState& s, const Vertex* p_vertices, uint count);
	void checkRecord();
	void checkTiling(const RenderState& s, const float* p_u, const float* p_v);
	void bakePoint(float x, float y, float* p_outX, float* p_outY) const;
	RenderState flatState() const;
	void bindReal(uint id);
	void applyBlendMode(BlendMode blend);
	void applyScissor();

	// What is queued, and what it was queued against.
	std::vector<Vertex> stream;
	uint queued;	// vertices in use: the stream only grows
	RenderState streamState;

	// The state the next quad is drawn under.
	RenderState current;

	std::vector<Transform> transforms;

	// The rare state as the scopes left it.
	bool colorMask[4];
	bool subtractAlpha;
	bool scissorOn;
	Vec2i scissorPosition;
	Vec2i scissorSize;

	Vec2i targetSize;
	std::vector<Target> targets;
	Recording* p_recording;	// the RecordScope's, or 0
	Recording watched;
	std::unordered_map<uint, uint> textureWrites;	// how often each has been written into, by its id

	// GL objects, and what GL is believed to hold. glKnown covers the program,
	// its buffers and arrays; the rest is known on its own.
	Program quadProgram;
	Program nightProgram;
	Program lavaProgram;
	WeatherProgram weatherPrograms[MAX_EFFECTS][MAX_LAYERS];	// [effects - 1][layers - 1]
	enum { VSU_FASTER, VSU_ALWAYS, VSU_NEVER } vertexShaderUse;
	bool fixedVertices;	// the fixed function works out the corners, not a vertex shader
	uint vertexBuffer;
	uint indexBuffer;
	uint meshIndexBuffer;
	// The block and the disc, a picture like any other so that it can share a
	// page with the rest: see Renderer::init.
	Texture* p_builtIn;
	bool glKnown;
	bool glRareKnown;
	uint glBinding;
	bool glBindingKnown;
	BlendMode glBlend;
	bool glBlendKnown;
	bool glWriteMask[4];
	bool glSubtractAlpha;
	bool glScissorOn;
	Vec2i glScissorPosition;
	Vec2i glScissorSize;
	Mat4 projection;
	bool projectionDirty;

	Stats counters;
	bool flushAll;
};

#endif
