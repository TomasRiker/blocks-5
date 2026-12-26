#include "pch.h"
#include "renderer.h"
#include "glextensions.h"
#include "fatalerror.h"
#include "texture.h"

// renderer.cpp - what renderer.h promises. The GL side is small on purpose:
// one program for everything but the weather and the night vision, two buffers,
// and a flush that applies only what changed. Everything else is arithmetic on
// the CPU.

namespace
{
	// The one shape a batch takes on every platform: GL_TRIANGLES out of a
	// static index buffer, six indices a quad, uint16 - which is where the
	// ceiling comes from: 65536 vertices are 16384 quads.
	const uint MAX_QUADS = 16384;

	// The built-in texture: a white block in the left half of its top row of
	// 16x16 cells and a soft disc in the right one. A flat draw samples the
	// centre of a texel inside the block, so that linear filtering has one
	// texel to weigh and the sample is exactly white; a point stretches the
	// disc over its own size.
	const int BUILTIN_SIZE = 32;
	const float BLOCK_U = 8.5f, BLOCK_V = 8.5f;
	const float DISC_U0 = 16.0f, DISC_V0 = 0.0f, DISC_U1 = 32.0f, DISC_V1 = 16.0f;

	// The blend functions, in the order of BlendMode.
	const GLenum BLEND_FACTORS[BM_COUNT][4] =
	{
		{GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE},                 // BM_NORMAL
		{GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE},                                 // BM_ADDITIVE
		{GL_DST_COLOR, GL_ZERO, GL_ONE, GL_ONE},                                // BM_MULTIPLY
		{GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO},                                   // BM_ZERO
		{GL_ONE, GL_ONE, GL_ONE, GL_ONE},                                       // BM_ADD_ALL
		{GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA}, // BM_BAKE
		{GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA},       // BM_PREMULTIPLIED
		{GL_SRC_ALPHA, GL_ZERO, GL_ONE, GL_ONE},                                // BM_OVER_BLACK
		{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO},                                     // BM_REPLACE
		{GL_CONSTANT_COLOR, GL_CONSTANT_COLOR, GL_ONE, GL_ONE_MINUS_SRC_ALPHA}  // BM_CONSTANT
	};

	// No #version, as in upscaler.cpp: 110 on the desktop, 100 in the browser,
	// and this compiles as both. a_position is a vec4 fed with two components,
	// which GL completes to (x, y, 0, 1), so the one program serves a 3D vertex
	// with a stride switch. The clamp is fixed function's clamp of a vertex
	// colour, on every platform: the game hands in colours above 1 on purpose.
	const char* const p_vertexShader =
		"attribute vec4 a_position;\n"
		"attribute vec2 a_uv;\n"
		"attribute vec4 a_color;\n"
		"uniform mat4 u_projection;\n"
		"varying vec2 v_uv;\n"
		"varying vec4 v_color;\n"
		"void main()\n"
		"{\n"
		"    gl_Position = u_projection * a_position;\n"
		"    v_uv = a_uv;\n"
		"    v_color = clamp(a_color, 0.0, 1.0);\n"
		"}\n";

	// highp where the browser has it: the uv of a scrolling texture is
	// what mediump quantises on a phone (.claude/rules/rendering.md).
	const char* const p_fragmentShader =
		"#ifdef GL_ES\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"precision highp float;\n"
		"#else\n"
		"precision mediump float;\n"
		"#endif\n"
		"#endif\n"
		"uniform sampler2D u_texture;\n"
		"varying vec2 v_uv;\n"
		"varying vec4 v_color;\n"
		"void main()\n"
		"{\n"
		"    vec4 color = texture2D(u_texture, v_uv) * v_color;\n"
		"    gl_FragColor = color;\n"
		"}\n";

	// The night vision, over a copy of the frame whose alpha says how dark it is.
	// Its goggles know how bright something is and not which colour it has. The
	// darkness is not quite black, or there would be no grain in it. v_color is
	// no colour here but the two places in the grain.
	const char* const p_nightFragmentShader =
		"#ifdef GL_ES\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"precision highp float;\n"
		"#else\n"
		"precision mediump float;\n"
		"#endif\n"
		"#endif\n"
		"uniform sampler2D u_texture;\n"
		"uniform sampler2D u_grain;\n"
		"varying vec2 v_uv;\n"
		"varying vec4 v_color;\n"
		"void main()\n"
		"{\n"
		"    vec4 frame = texture2D(u_texture, v_uv);\n"
		"    float brightness = dot(frame.rgb, vec3(0.299, 0.587, 0.114));\n"
		"    float seen = mix(brightness, 21.0 / 255.0, frame.a);\n"
		"    seen *= texture2D(u_grain, v_color.xy).g * texture2D(u_grain, v_color.zw).g;\n"
		"    gl_FragColor = vec4(seen * vec3(0.16, 1.0, 0.16), 1.0);\n"
		"}\n";

	// The lava. The attributes carry a LavaVertex: a_position has the place in the
	// edges' picture as well, a_uv those in the back's and the front's, and a_color
	// is no colour but the shares.
	const char* const p_lavaVertexShader =
		"attribute vec4 a_position;\n"
		"attribute vec4 a_uv;\n"
		"attribute vec4 a_color;\n"
		"uniform mat4 u_projection;\n"
		"varying vec2 v_edges;\n"
		"varying vec4 v_uv;\n"
		"varying vec4 v_shares;\n"
		"void main()\n"
		"{\n"
		"    gl_Position = u_projection * vec4(a_position.xy, 0.0, 1.0);\n"
		"    v_edges = a_position.zw;\n"
		"    v_uv = a_uv;\n"
		"    v_shares = a_color;\n"
		"}\n";

	const char* const p_lavaFragmentShader =
		"#ifdef GL_ES\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"precision highp float;\n"
		"#else\n"
		"precision mediump float;\n"
		"#endif\n"
		"#endif\n"
		"uniform sampler2D u_back1;\n"
		"uniform sampler2D u_back2;\n"
		"uniform sampler2D u_front;\n"
		"uniform sampler2D u_edges;\n"
		"varying vec2 v_edges;\n"
		"varying vec4 v_uv;\n"
		"varying vec4 v_shares;\n"
		"void main()\n"
		"{\n"
		"    vec3 lava = v_shares.x * texture2D(u_back1, v_uv.xy).rgb +\n"
		"                v_shares.y * texture2D(u_back2, v_uv.xy).rgb +\n"
		"                v_shares.z * texture2D(u_front, v_uv.zw).rgb;\n"
		"    gl_FragColor = texture2D(u_edges, v_edges).a * vec4(lava, v_shares.w);\n"
		"}\n";

	// The weather's shaders, for one to three effects (rain, snow, clouds) of one
	// to three layers. They add the layers up from the top one down, open being
	// how much of what is below still shows. Rain and clouds under a dim light
	// take an Intel HD Graphics (GL 2.1) 2.5 ms this way, and 4.8 with a blended
	// pass for each layer. The light is in it too, see Renderer::weather.
	//
	// The text holds just the layers there are, since that chip works out most of
	// what an if on a uniform leaves out. It has no functions either: the driver
	// (8.15.10.2900) crashes while compiling a vertex shader in which one reads a
	// uniform array by its parameter.
	//
	// a_uv is the place in the caller's coordinates, and a shade is a layer's
	// brightness and alpha.
	void writeWeatherShaders(int effects, int layersPerEffect, std::string* p_vertexSource, std::string* p_fragmentSource)
	{
		const int layers = effects * layersPerEffect;
		std::string pictures, matrices, shades, varyings, places, sum;
		char text[512];
		for(int i = 0; i < effects; i++)
		{
			sprintf(text, "uniform sampler2D u_picture%d;\n", i);
			pictures += text;
		}
		for(int i = 0; i < layers; i++)
		{
			sprintf(text, "uniform mat4 u_scroll%d;\n", i);
			matrices += text;
			sprintf(text, "uniform vec2 u_shade%d;\n", i);
			shades += text;
		}
		for(int i = 0; i < layers; i += 2)
		{
			// two layers' places in one varying
			sprintf(text, "varying vec4 v_uv%d;\n", i / 2);
			varyings += text;
			sprintf(text, "    v_uv%d = vec4((u_scroll%d * place).xy, (u_scroll%d * place).xy);\n",
					i / 2, i, min(i + 1, layers - 1));
			places += text;
		}
		for(int i = layers - 1; i >= 0; i--)
		{
			sprintf(text,
					"    texel = texture2D(u_picture%d, v_uv%d.%s);\n"
					"    weight = texel.a * u_shade%d.y * open;\n"
					"    sum += texel.rgb * (weight * u_shade%d.x);\n"
					"    open -= weight;\n",
					i / layersPerEffect, i / 2, i % 2 ? "zw" : "xy", i, i);
			sum += text;
		}
		*p_vertexSource = "attribute vec4 a_position;\n"
						  "attribute vec2 a_uv;\n"
						  "uniform mat4 u_projection;\n" + matrices + varyings +
						  "void main()\n"
						  "{\n"
						  "    gl_Position = u_projection * a_position;\n"
						  "    vec4 place = vec4(a_uv, 0.0, 1.0);\n" + places +
						  "}\n";
		*p_fragmentSource = "#ifdef GL_ES\n"
							"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
							"precision highp float;\n"
							"#else\n"
							"precision mediump float;\n"
							"#endif\n"
							"#endif\n"
							"uniform float u_light;\n" + pictures + shades + varyings +
							"void main()\n"
							"{\n"
							"    vec3 sum = vec3(0.0);\n"
							"    float open = 1.0;\n"
							"    float weight;\n"
							"    vec4 texel;\n" + sum +
							"    gl_FragColor = vec4(sum, 1.0 - open * u_light);\n"
							"}\n";
	}

	uint compileStage(GLenum type, const std::string& source, const char* p_what, std::string* p_log)
	{
		const uint shader = glExtCreateShader(type);
		if(!shader) return 0;
		const char* p_source = source.c_str();
		glExtShaderSource(shader, 1, &p_source, 0);
		glExtCompileShader(shader);
		GLint ok = 0;
		glExtGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
		if(!ok)
		{
			char log[1024] = "";
			glExtGetShaderInfoLog(shader, sizeof(log) - 1, 0, log);
			*p_log = std::string(p_what) + " shader: " + log;
			glExtDeleteShader(shader);
			return 0;
		}
		return shader;
	}

	// The game needs all of its programs and gives up where one will not be built.
	uint buildProgram(const char* p_whose, const std::string& vertexSource, const std::string& fragmentSource)
	{
		std::string log;
		uint program = 0;
		const uint vs = compileStage(GL_VERTEX_SHADER, vertexSource, "vertex", &log);
		const uint fs = vs ? compileStage(GL_FRAGMENT_SHADER, fragmentSource, "fragment", &log) : 0;
		if(vs && fs)
		{
			program = glExtCreateProgram();
			glExtAttachShader(program, vs);
			glExtAttachShader(program, fs);
			glExtBindAttribLocation(program, 0, "a_position");
			glExtBindAttribLocation(program, 1, "a_uv");
			glExtBindAttribLocation(program, 2, "a_color");
			glExtLinkProgram(program);
			GLint ok = 0;
			glExtGetProgramiv(program, GL_LINK_STATUS, &ok);
			if(!ok)
			{
				char info[1024] = "";
				glExtGetProgramInfoLog(program, sizeof(info) - 1, 0, info);
				log = std::string("program: ") + info;
				glExtDeleteProgram(program);
				program = 0;
			}
		}
		if(vs) glExtDeleteShader(vs);
		if(fs) glExtDeleteShader(fs);
		if(!program)
		{
			const char* p_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
			const char* p_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
			graphicsError(std::string(p_whose) + " shader program could not be built (" + log + ").\n\n"
						  "OpenGL reports version \"" + std::string(p_version ? p_version : "?") +
						  "\" on \"" + std::string(p_renderer ? p_renderer : "?") + "\".");
		}
		return program;
	}

	typedef void (APIENTRY* BlendFuncSeparateProc)(GLenum, GLenum, GLenum, GLenum);
	BlendFuncSeparateProc p_blendFuncSeparate = 0;
	typedef void (APIENTRY* BlendColorProc)(GLclampf, GLclampf, GLclampf, GLclampf);
	BlendColorProc p_blendColor = 0;
	typedef void (APIENTRY* BlendEquationSeparateProc)(GLenum, GLenum);
	BlendEquationSeparateProc p_blendEquationSeparate = 0;

#ifndef __EMSCRIPTEN__
	// A function of OpenGL 2.0, which an old driver may only know by the name it
	// had as an extension.
	template<typename T>
	T findFunction(const std::string& name)
	{
		void* p_function = SDL_GL_GetProcAddress(name.c_str());
		if(!p_function) p_function = SDL_GL_GetProcAddress((name + "EXT").c_str());
		if(!p_function)
			graphicsError("This OpenGL driver has no " + name + ", which OpenGL 2.0 and every later version have.");
		return reinterpret_cast<T>(p_function);
	}
#endif

	void applyBlend(BlendMode mode)
	{
		const GLenum* f = BLEND_FACTORS[mode];
		p_blendFuncSeparate(f[0], f[1], f[2], f[3]);
	}

	// The attribute pointers, set again after every glBufferData of the
	// stream. A driver may give the buffer new storage when its size changes
	// and keep the pointers aimed at the old one: an Intel HD Graphics on GL
	// 2.1 (driver 8.15.10.2900) did, so every draw after the first read
	// stale vertices - the menu a colour ramp, a window's controls gone - and
	// only one quad a draw, which never changes the size, came out right.
	void pointAttributes2D()
	{
		glExtVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(0));
		glExtVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(2 * sizeof(float)));
		glExtVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(4 * sizeof(float)));
	}

	void pointAttributes3D()
	{
		glExtVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex3), reinterpret_cast<const void*>(0));
		glExtVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex3), reinterpret_cast<const void*>(3 * sizeof(float)));
		glExtVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex3), reinterpret_cast<const void*>(5 * sizeof(float)));
	}

	void pointAttributesLava()
	{
		glExtVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(LavaVertex), reinterpret_cast<const void*>(0));
		glExtVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(LavaVertex), reinterpret_cast<const void*>(4 * sizeof(float)));
		glExtVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(LavaVertex), reinterpret_cast<const void*>(8 * sizeof(float)));
	}

	// Where a caller's texels become the coordinate GL samples with - quads3D
	// repeats it for its own path - so no caller adds the atlas origin itself:
	// a cache holding uv in its own picture's texels (the tile grid, the font,
	// the lightning) stays right when a repack moves the picture.
	struct UVMap
	{
		explicit UVMap(const TextureRef& texture) : scale(texture.texelScale), origin(texture.uvOrigin) {}

		void apply(float u, float v, Vec2f* p_out) const
		{
			p_out->x = u * scale.x + origin.x;
			p_out->y = v * scale.y + origin.y;
		}

		Vec2f scale;
		Vec2f origin;
	};

	// The pixels a one-pixel GL line lit along its length, measured on
	// llvmpipe: those whose centre lies in the half-open span from the start
	// point (inclusive) to the end point (exclusive). So a line on whole
	// coordinates lights the same pixels whichever way it runs, and one
	// through pixel centres lights the pixel it starts in and not the one it
	// ends in. Returns the [first, last) pixel span.
	void lineSpan(float start, float end, float* p_first, float* p_last)
	{
		if(start <= end)
		{
			*p_first = ceilf(start - 0.5f);
			*p_last = ceilf(end - 0.5f);
		}
		else
		{
			*p_first = floorf(end - 0.5f) + 1.0f;
			*p_last = floorf(start - 0.5f) + 1.0f;
		}
	}

	// The two triangles of a quad, 0 1 2 and 0 2 3, split from the first corner to
	// the third. The diagonal shows wherever an attribute is not affine across the
	// quad (the lava's alphas, the lightning's trapezoids). Mesa splits a GL_QUADS
	// quad along this one and an array's quad along the other; the oracle's quads
	// are mostly GL_QUADS, so this one is kept, and the lightning, drawn from an
	// array, is off by up to twelve levels inside the bolt.
	void splitQuad(const ushort* p_corners, ushort* p_indices)
	{
		p_indices[0] = p_corners[0]; p_indices[1] = p_corners[1]; p_indices[2] = p_corners[2];
		p_indices[3] = p_corners[0]; p_indices[4] = p_corners[2]; p_indices[5] = p_corners[3];
	}

	// Whether the pixel k lies in the span lineSpan() gives from start to end.
	bool lineSpanHas(float start, float end, float k)
	{
		float first, last;
		lineSpan(start, end, &first, &last);
		return k >= first && k < last;
	}
}

inline void Renderer::Transform::apply(float x, float y, float* p_outX, float* p_outY) const
{
	// The arithmetic a GL vertex stage does with a float matrix: float
	// throughout, rounded at every step, so a corner lands where the matrix
	// would have put it on the GPU.
	//
	// Promoting the entries and rounding the sum once would be exact and buys
	// nothing: over 20 million rotated and scaled transforms the two differ
	// for 41% of corners but by at most 0.000488 px, 0.89% survive the
	// rasterizer's 1/256 subpixel snap, and no oracle scene moves a pixel.
	// This is the renderer's hottest arithmetic, four calls a quad.
	if(translationOnly)
	{
		*p_outX = x + tx;
		*p_outY = y + ty;
	}
	else
	{
		*p_outX = m00 * x + m01 * y + tx;
		*p_outY = m10 * x + m11 * y + ty;
	}
}

Renderer::Renderer()
{
	colorMask[0] = colorMask[1] = colorMask[2] = colorMask[3] = true;
	subtractAlpha = false;
	scissorOn = false;
	scissorPosition = scissorSize = Vec2i(0, 0);
	targetSize = Vec2i(0, 0);
	program = nightProgram = lavaProgram = vertexBuffer = indexBuffer = meshIndexBuffer = 0;
	memset(weatherPrograms, 0, sizeof(weatherPrograms));
	p_builtIn = 0;
	uniformProjection = uniformTexture = uniformNightProjection = uniformLavaProjection = -1;
	glKnown = false;
	glRareKnown = false;
	glBinding = 0;
	glBindingKnown = false;
	glBlend = BM_NORMAL;
	glBlendKnown = false;
	glWriteMask[0] = glWriteMask[1] = glWriteMask[2] = glWriteMask[3] = true;
	glSubtractAlpha = false;
	glScissorOn = false;
	glScissorPosition = glScissorSize = Vec2i(0, 0);
	projection = Mat4::identity();
	projectionDirty = true;
	flushAll = false;
	p_recording = 0;
	queued = 0;
	resetStats();

	Transform identity;
	identity.m00 = identity.m11 = 1.0f;
	identity.m01 = identity.m10 = identity.tx = identity.ty = 0.0f;
	identity.translationOnly = true;
	transforms.push_back(identity);
}

Renderer::~Renderer()
{
}

void Renderer::init()
{
#ifdef __EMSCRIPTEN__
	p_blendFuncSeparate = reinterpret_cast<BlendFuncSeparateProc>(&glBlendFuncSeparate);
	p_blendColor = reinterpret_cast<BlendColorProc>(&glBlendColor);
	p_blendEquationSeparate = reinterpret_cast<BlendEquationSeparateProc>(&glBlendEquationSeparate);
#else
	p_blendFuncSeparate = findFunction<BlendFuncSeparateProc>("glBlendFuncSeparate");
	p_blendColor = findFunction<BlendColorProc>("glBlendColor");
	p_blendEquationSeparate = findFunction<BlendEquationSeparateProc>("glBlendEquationSeparate");
#endif

	// The programs: nine for the weather, one each for the night vision and the
	// lava, and one for everything else. All are built here, so that a driver that
	// refuses one says so at the start and not in the middle of a game. The
	// weather's take an old one a third of a second.
	program = buildProgram("The renderer's", p_vertexShader, p_fragmentShader);
	nightProgram = buildProgram("The night vision's", p_vertexShader, p_nightFragmentShader);
	lavaProgram = buildProgram("The lava's", p_lavaVertexShader, p_lavaFragmentShader);
	uniformProjection = glExtGetUniformLocation(program, "u_projection");
	uniformTexture = glExtGetUniformLocation(program, "u_texture");
	uniformNightProjection = glExtGetUniformLocation(nightProgram, "u_projection");
	uniformLavaProjection = glExtGetUniformLocation(lavaProgram, "u_projection");

	// Which picture is on which unit stays as it is set here. Uniforms live in
	// the program, not in the context, so nothing outside this file can change
	// them.
	glExtUseProgram(program);
	glExtUniform1i(uniformTexture, 0);
	glExtUseProgram(nightProgram);
	glExtUniform1i(glExtGetUniformLocation(nightProgram, "u_texture"), 0);
	glExtUniform1i(glExtGetUniformLocation(nightProgram, "u_grain"), 1);
	glExtUseProgram(lavaProgram);
	glExtUniform1i(glExtGetUniformLocation(lavaProgram, "u_back1"), 0);
	glExtUniform1i(glExtGetUniformLocation(lavaProgram, "u_back2"), 1);
	glExtUniform1i(glExtGetUniformLocation(lavaProgram, "u_front"), 2);
	glExtUniform1i(glExtGetUniformLocation(lavaProgram, "u_edges"), 3);
	for(int effects = 1; effects <= MAX_EFFECTS; effects++)
	{
		for(int layers = 1; layers <= MAX_LAYERS; layers++) initWeatherProgram(effects, layers);
	}
	glExtUseProgram(0);

	// The buffers. The index buffer is built once, for quads with four vertices
	// each.
	glExtGenBuffers(1, &vertexBuffer);
	glExtGenBuffers(1, &indexBuffer);
	glExtGenBuffers(1, &meshIndexBuffer);
	{
		std::vector<ushort> indices(MAX_QUADS * 6);
		for(uint q = 0; q < MAX_QUADS; q++)
		{
			const ushort base = static_cast<ushort>(q * 4);
			const ushort corners[4] = {base, static_cast<ushort>(base + 1), static_cast<ushort>(base + 2), static_cast<ushort>(base + 3)};
			splitQuad(corners, &indices[q * 6]);
		}
		glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
		glExtBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(ushort), &indices[0], GL_STATIC_DRAW);
		glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}

	// The built-in picture. Linear filtering and a clamped edge, which is what
	// a page gives it and what place() gives it when the atlas is full: the
	// block is sampled at one point and the disc's own edge is what a point's
	// edge becomes, so neither may bleed into the other or wrap.
	{
		std::vector<uchar> pixels(BUILTIN_SIZE * BUILTIN_SIZE * 4, 0);
		for(int y = 0; y < 16; y++)
		{
			for(int x = 0; x < 16; x++)
			{
				uchar* p_block = &pixels[(y * BUILTIN_SIZE + x) * 4];
				p_block[0] = p_block[1] = p_block[2] = p_block[3] = 255;

				// Alpha 1 to a radius of 7, 0 from 8, a ramp between: one
				// texel of edge, which linear filtering spreads over the
				// size the point is drawn at. (x, y) is local to the cell.
				const float dx = static_cast<float>(x) + 0.5f - 8.0f;
				const float dy = static_cast<float>(y) + 0.5f - 8.0f;
				const float distance = sqrtf(dx * dx + dy * dy);
				float alpha = 8.0f - distance;
				if(alpha < 0.0f) alpha = 0.0f;
				if(alpha > 1.0f) alpha = 1.0f;
				uchar* p_disc = &pixels[(y * BUILTIN_SIZE + 16 + x) * 4];
				p_disc[0] = p_disc[1] = p_disc[2] = 255;
				p_disc[3] = static_cast<uchar>(alpha * 255.0f + 0.5f);
			}
		}
		// The disc's left and bottom edge copied outward, the clamp the page's
		// gutter makes at its other two: a point drawn between pixels samples
		// half a texel past the disc, and would otherwise reach the block's
		// opaque white on the left and transparent black below. The block is
		// sampled at its centre alone and loses nothing.
		for(int y = 0; y < 16; y++)
			memcpy(&pixels[(y * BUILTIN_SIZE + 15) * 4], &pixels[(y * BUILTIN_SIZE + 16) * 4], 4);
		memcpy(&pixels[(16 * BUILTIN_SIZE + 15) * 4], &pixels[(15 * BUILTIN_SIZE + 15) * 4], 17 * 4);
		// A Texture, so that it packs: a flat quad then carries the same GL
		// name as the pictures around it and does not end their batch.
		//
		// At the foot of init() because placing it runs the atlas, which
		// makes a page through Renderer::DirectGL: everything that call needs
		// is built by now.
		p_builtIn = Texture::createFromPixels(Vec2i(BUILTIN_SIZE, BUILTIN_SIZE), &pixels[0],
											  "(renderer built-in)");
	}

	stream.resize(4 * 4096);
	glKnown = false;
	printfLog("  Renderer: program %u, built-in in texture %u, %u quads a draw.\n",
			  program, p_builtIn ? p_builtIn->ref().id : 0, MAX_QUADS);
}

void Renderer::frameBegin(const Vec2i& size)
{
	targetSize = size;
	targets.clear();
	projection = Mat4::ortho(0.0f, static_cast<float>(size.x), static_cast<float>(size.y), 0.0f, -1.0f, 1.0f);
	projectionDirty = true;
	// Every frame starts on the identity: a push without its pop would
	// otherwise carry into the next frame, where nothing would explain it.
	transforms.resize(1);
	loadIdentity();
	scissorOn = false;
	watched.clear();
}

void Renderer::frameEnd()
{
	flush(FR_FRAME);
	sendOff();
}

void Renderer::sendOff()
{
#ifndef __EMSCRIPTEN__
	flush(FR_EXPLICIT);
	glFlush();
#endif
}

void Renderer::beginTarget(uint textureId, const Vec2i& size)
{
	flush(FR_EXPLICIT);
	textureWritten(textureId);
	Target target;
	target.projection = projection;
	target.size = targetSize;
	target.scissorOn = scissorOn;
	target.scissorPosition = scissorPosition;
	target.scissorSize = scissorSize;
	targets.push_back(target);

	// A scissor set for the frame is in the frame's pixels and would clip
	// the texture here, the clear included.
	scissorOn = false;
	targetSize = size;
	projection = Mat4::ortho(0.0f, static_cast<float>(size.x), static_cast<float>(size.y), 0.0f, -1.0f, 1.0f);
	projectionDirty = true;
	// A bake starts from the texture's origin whichever transform the
	// caller stood under.
	transforms.push_back(transforms.back());
	loadIdentity();
}

void Renderer::endTarget()
{
	flush(FR_EXPLICIT);
	if(targets.empty()) return;
	const Target& target = targets.back();
	projection = target.projection;
	targetSize = target.size;
	scissorOn = target.scissorOn;
	scissorPosition = target.scissorPosition;
	scissorSize = target.scissorSize;
	targets.pop_back();
	projectionDirty = true;
	if(transforms.size() > 1) transforms.pop_back();
}

RenderState Renderer::flatState() const
{
	// The picture's own ref, so that uv stays in its texels and pushQuad puts
	// it wherever the atlas has moved it to.
	return RenderState(p_builtIn->ref(), current.blend);
}

// --- the GL calls behind the state -------------------------------------------

void Renderer::bindReal(uint id)
{
	if(glBindingKnown && glBinding == id) return;
	glBindTexture(GL_TEXTURE_2D, id);
	glBinding = id;
	glBindingKnown = true;
}

void Renderer::applyBlendMode(BlendMode blend)
{
	if(glBlendKnown && glBlend == blend) return;
	// The enable is this file's state as much as the function is: a
	// DirectGL bracket that switched it off - the present does - drops the
	// record, and the next flush puts both back.
	if(blend == BM_REPLACE) glDisable(GL_BLEND);
	else glEnable(GL_BLEND);
	applyBlend(blend);
	glBlend = blend;
	glBlendKnown = true;
}

void Renderer::applyScissor()
{
	if(scissorOn)
	{
		// GL's box has its origin at the bottom left of the target.
		glEnable(GL_SCISSOR_TEST);
		glScissor(scissorPosition.x, targetSize.y - scissorPosition.y - scissorSize.y,
				  scissorSize.x, scissorSize.y);
	}
	else glDisable(GL_SCISSOR_TEST);
}

// --- state -----------------------------------------------------------------

void Renderer::setTexture(const TextureRef& texture)
{
	current.texture = texture;
	bindReal(texture.id);
}

void Renderer::setBlend(BlendMode blend)
{
	current.blend = blend;
}

void Renderer::deleteTexture(uint id)
{
	flush(FR_EXPLICIT);
	glDeleteTextures(1, &id);
	if(current.texture.id == id) current.texture = TextureRef();
	// GL unbinds a deleted texture itself.
	if(glBindingKnown && glBinding == id) glBinding = 0;
}

// --- the transform ---------------------------------------------------------

void Renderer::push()
{
	transforms.push_back(transforms.back());
}

void Renderer::pop()
{
	if(transforms.size() > 1) transforms.pop_back();
}

void Renderer::translate(float x, float y)
{
	// In Mesa's order of operations for glTranslate - the products first, the
	// old translation last - so that the same corner then lands in the same
	// place it did under the matrix stack.
	Transform& t = transforms.back();
	t.tx = t.m00 * x + t.m01 * y + t.tx;
	t.ty = t.m10 * x + t.m11 * y + t.ty;
}

void Renderer::scale(float x, float y)
{
	Transform& t = transforms.back();
	t.m00 *= x; t.m10 *= x;
	t.m01 *= y; t.m11 *= y;
	t.translationOnly = false;
}

void Renderer::rotate(float degrees)
{
	float s, c;
	Mat4::rotationTerms(degrees, &s, &c);
	Transform& t = transforms.back();
	const float m00 = t.m00 * c + t.m01 * s;
	const float m01 = t.m00 * -s + t.m01 * c;
	const float m10 = t.m10 * c + t.m11 * s;
	const float m11 = t.m10 * -s + t.m11 * c;
	t.m00 = m00; t.m01 = m01; t.m10 = m10; t.m11 = m11;
	t.translationOnly = false;
}

void Renderer::loadIdentity()
{
	Transform& t = transforms.back();
	t.m00 = t.m11 = 1.0f;
	t.m01 = t.m10 = t.tx = t.ty = 0.0f;
	t.translationOnly = true;
}

Vec2f Renderer::transformed(const Vec2f& p) const
{
	Vec2f out;
	bakePoint(p.x, p.y, &out.x, &out.y);
	return out;
}

void Renderer::bakePoint(float x, float y, float* p_outX, float* p_outY) const
{
	transforms.back().apply(x, y, p_outX, p_outY);
}

// --- drawing -----------------------------------------------------------------

void Renderer::requireState(const RenderState& s)
{
	if(!queued) { streamState = s; return; }
	if(streamState.texture.id != s.texture.id) flush(FR_TEXTURE);
	else if(streamState.blend != s.blend) flush(FR_BLEND);
	else if(queued >= 4 * MAX_QUADS) flush(FR_FULL);
	if(!queued) streamState = s;
}

Vertex* Renderer::makeRoom(const RenderState& s, uint wanted, uint* p_count)
{
	// The caller writes the vertices, baked and normalised, straight into the
	// stream. It keeps its size from flush to flush and queued says how much of
	// it is used, because a vector clears every element that it grows by.
	requireState(s);
	*p_count = flushAll ? 1 : min(wanted, MAX_QUADS - queued / 4);
	const uint needed = queued + 4 * *p_count;
	if(stream.size() < needed) stream.resize(max<size_t>(needed, 2 * stream.size()));
	return &stream[queued];
}

void Renderer::queueQuads(const RenderState& s, uint count)
{
	for(uint q = 0; q < count; q++)
	{
		const Vertex* const p_quad = &stream[queued + 4 * q];
		const float u[4] = {p_quad[0].uv.x, p_quad[1].uv.x, p_quad[2].uv.x, p_quad[3].uv.x};
		const float v[4] = {p_quad[0].uv.y, p_quad[1].uv.y, p_quad[2].uv.y, p_quad[3].uv.y};
		checkTiling(s, u, v);
	}
	queued += 4 * count;
	if(flushAll) flush(FR_EXPLICIT);
}

void Renderer::pushQuad(const RenderState& s, const Vec2f* p_positions, const Vec2f* p_uvs, const Vec4f* p_colors)
{
	const UVMap uvMap(s.texture);
	uint count;
	Vertex* const p_out = makeRoom(s, 1, &count);
	for(int i = 0; i < 4; i++)
	{
		p_out[i].position = p_positions[i];
		uvMap.apply(p_uvs[i].x, p_uvs[i].y, &p_out[i].uv);
		p_out[i].color = p_colors[i];
	}
	queueQuads(s, count);
}

void Renderer::submit(const RenderState& s, const float* p_x, const float* p_y,
					  const float* p_u, const float* p_v, const Vec4f* p_colors)
{
	const Transform transform = transforms.back();
	const UVMap uvMap(s.texture);
	uint count;
	Vertex* const p_out = makeRoom(s, 1, &count);
	for(int i = 0; i < 4; i++)
	{
		transform.apply(p_x[i], p_y[i], &p_out[i].position.x, &p_out[i].position.y);
		uvMap.apply(p_u[i], p_v[i], &p_out[i].uv);
		p_out[i].color = p_colors[i];
	}
	queueQuads(s, count);
}

void Renderer::submitFlat(const float* p_x, const float* p_y, const Vec4f& color)
{
	const float u[4] = {BLOCK_U, BLOCK_U, BLOCK_U, BLOCK_U};
	const float v[4] = {BLOCK_V, BLOCK_V, BLOCK_V, BLOCK_V};
	const Vec4f colors[4] = {color, color, color, color};
	submit(flatState(), p_x, p_y, u, v, colors);
}

void Renderer::sprite(const Vec2f& position, const Vec2i& halfSize, const Vec2i& otherHalf,
					  int u0, int u1, int v0, int v1,
					  const Vec4f& color, float rotation, float scaling)
{
	// The sprite's own transform: rotate, then scale, then translate to the
	// centre. Mirroring is already in the texture coordinates.
	float c = scaling;
	float s = 0.0f;
	if(rotation != 0.0f)
	{
		const float a = rotation * (3.1415926535897932384626433832795f / 180.0f);
		c = scaling * cosf(a);
		s = scaling * sinf(a);
	}

	// The box is whole pixels and the transform below is not, so both halves
	// are converted here once rather than at each use.
	const Vec2f half = static_cast<Vec2f>(halfSize);
	const Vec2f other = static_cast<Vec2f>(otherHalf);

	const float tx = position.x + half.x;
	const float ty = position.y + half.y;
	const float lx[4] = {-half.x, other.x, other.x, -half.x};
	const float ly[4] = {-half.y, -half.y, other.y, other.y};
	const float u[4] = {static_cast<float>(u0), static_cast<float>(u1), static_cast<float>(u1), static_cast<float>(u0)};
	const float v[4] = {static_cast<float>(v0), static_cast<float>(v0), static_cast<float>(v1), static_cast<float>(v1)};

	float x[4], y[4];
	for(int i = 0; i < 4; i++)
	{
		x[i] = tx + c * lx[i] - s * ly[i];
		y[i] = ty + s * lx[i] + c * ly[i];
	}
	const Vec4f colors[4] = {color, color, color, color};
	submit(current, x, y, u, v, colors);
}

// The two array calls carry most of a frame - the tiles, every text, the
// particles - and so write the stream in one loop over the whole array, with
// the state asked for once.

void Renderer::quads(const RenderState& s, const QuadVertex* p_vertices, uint count, const Vec4f& color)
{
	// Copies, all three: the compiler could not tell that a write into the
	// stream leaves the originals alone, and would load them for every vertex.
	const Transform transform = transforms.back();
	const UVMap uvMap(s.texture);
	const Vec4f sameColor = color;
	for(uint left = count / 4; left > 0; )
	{
		uint now;
		Vertex* const p_out = makeRoom(s, left, &now);
		for(uint i = 0; i < 4 * now; i++)
		{
			transform.apply(p_vertices[i].position.x, p_vertices[i].position.y, &p_out[i].position.x, &p_out[i].position.y);
			uvMap.apply(p_vertices[i].uv.x, p_vertices[i].uv.y, &p_out[i].uv);
			p_out[i].color = sameColor;
		}
		queueQuads(s, now);
		p_vertices += 4 * now;
		left -= now;
	}
}

void Renderer::quads(const RenderState& s, const Vertex* p_vertices, uint count)
{
	const Transform transform = transforms.back();
	const UVMap uvMap(s.texture);
	for(uint left = count / 4; left > 0; )
	{
		uint now;
		Vertex* const p_out = makeRoom(s, left, &now);
		for(uint i = 0; i < 4 * now; i++)
		{
			transform.apply(p_vertices[i].position.x, p_vertices[i].position.y, &p_out[i].position.x, &p_out[i].position.y);
			uvMap.apply(p_vertices[i].uv.x, p_vertices[i].uv.y, &p_out[i].uv);
			p_out[i].color = p_vertices[i].color;
		}
		queueQuads(s, now);
		p_vertices += 4 * now;
		left -= now;
	}
}

void Renderer::quad(const RenderState& s, const Vec2f* p_corners, const Vec2f* p_uvs, const Vec4f& color)
{
	const Vec4f colors[4] = {color, color, color, color};
	quad(s, p_corners, p_uvs, colors);
}

void Renderer::quad(const RenderState& s, const Vec2f* p_corners, const Vec2f* p_uvs, const Vec4f* p_colors)
{
	float x[4], y[4];
	float u[4], v[4];
	for(int i = 0; i < 4; i++)
	{
		x[i] = p_corners[i].x; y[i] = p_corners[i].y;
		u[i] = p_uvs[i].x; v[i] = p_uvs[i].y;
	}
	submit(s, x, y, u, v, p_colors);
}

void Renderer::quad(const Vec2f* p_corners, const Vec4f* p_colors)
{
	float x[4], y[4];
	const float u[4] = {BLOCK_U, BLOCK_U, BLOCK_U, BLOCK_U};
	const float v[4] = {BLOCK_V, BLOCK_V, BLOCK_V, BLOCK_V};
	for(int i = 0; i < 4; i++)
	{
		x[i] = p_corners[i].x; y[i] = p_corners[i].y;
	}
	submit(flatState(), x, y, u, v, p_colors);
}

void Renderer::rects(const RenderState& s, const ScreenRegion::Rects& rects, const Vec4f& color)
{
	const Vec4f colors[4] = {color, color, color, color};
	for(ScreenRegion::Rects::const_iterator i = rects.begin(); i != rects.end(); ++i)
	{
		const Vec2f from = static_cast<Vec2f>(i->from), to = static_cast<Vec2f>(i->to);
		const Vec2f corners[4] = {from, Vec2f(to.x, from.y), to, Vec2f(from.x, to.y)};
		pushQuad(s, corners, corners, colors);
	}
}

void Renderer::wipe(const ScreenRegion::Rects& rects)
{
#ifdef __EMSCRIPTEN__
	// All of the target: that is free on a phone, while a part would have it load
	// what the target held before.
	clear(Vec4f(0.0f));
#else
	const RenderState nothing = flatState().with(BM_ZERO);
	const Vec2f uvs[4] = {Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V)};
	const Vec4f colors[4] = {Vec4f(0.0f), Vec4f(0.0f), Vec4f(0.0f), Vec4f(0.0f)};
	for(ScreenRegion::Rects::const_iterator i = rects.begin(); i != rects.end(); ++i)
	{
		const Vec2f from = static_cast<Vec2f>(i->from), to = static_cast<Vec2f>(i->to);
		const Vec2f corners[4] = {from, Vec2f(to.x, from.y), to, Vec2f(from.x, to.y)};
		pushQuad(nothing, corners, uvs, colors);
	}
#endif
}

void Renderer::triangles(const RenderState& s, const Vertex* p_vertices, uint count)
{
	// A triangle is a quad whose fourth corner repeats its third: the
	// second triangle of the split has no area and no pixel, and the first
	// keeps the three vertices in the order given.
	for(uint t = 0; t + 3 <= count; t += 3)
	{
		float x[4], y[4];
		float u[4], v[4];
		Vec4f colors[4];
		for(int i = 0; i < 4; i++)
		{
			const Vertex& vertex = p_vertices[t + (i < 3 ? i : 2)];
			x[i] = vertex.position.x;
			y[i] = vertex.position.y;
			u[i] = vertex.uv.x;
			v[i] = vertex.uv.y;
			colors[i] = vertex.color;
		}
		submit(s, x, y, u, v, colors);
	}
}

void Renderer::triangles(const Vec2f* p_positions, const Vec4f* p_colors, uint count)
{
	const float u[4] = {BLOCK_U, BLOCK_U, BLOCK_U, BLOCK_U};
	const float v[4] = {BLOCK_V, BLOCK_V, BLOCK_V, BLOCK_V};
	for(uint t = 0; t + 3 <= count; t += 3)
	{
		float x[4], y[4];
		Vec4f colors[4];
		for(int i = 0; i < 4; i++)
		{
			const uint k = t + (i < 3 ? i : 2);
			x[i] = p_positions[k].x;
			y[i] = p_positions[k].y;
			colors[i] = p_colors[k];
		}
		submit(flatState(), x, y, u, v, colors);
	}
}

void Renderer::mesh(const RenderState& s, const std::vector<Vertex>& vertices, const std::vector<ushort>& corners)
{
	const uint count = static_cast<uint>(corners.size()) / 4;
	if(!count) return;

	const Transform transform = transforms.back();
	const UVMap uvMap(s.texture);
	std::vector<Vertex> baked(vertices);
	for(std::vector<Vertex>::iterator i = baked.begin(); i != baked.end(); ++i)
	{
		transform.apply(i->position.x, i->position.y, &i->position.x, &i->position.y);
		uvMap.apply(i->uv.x, i->uv.y, &i->uv);
	}
	std::vector<ushort> indices(6 * count);
	for(uint q = 0; q < count; q++)
	{
		const ushort* const p_quad = &corners[4 * q];
		const float u[4] = {baked[p_quad[0]].uv.x, baked[p_quad[1]].uv.x, baked[p_quad[2]].uv.x, baked[p_quad[3]].uv.x};
		const float v[4] = {baked[p_quad[0]].uv.y, baked[p_quad[1]].uv.y, baked[p_quad[2]].uv.y, baked[p_quad[3]].uv.y};
		checkTiling(s, u, v);
		splitQuad(p_quad, &indices[6 * q]);
	}

	// One draw of its own, because its indices are. They are uploaded before
	// applyState() binds the other index buffer and bound again after it: the driver
	// that pointAttributes2D() is about may hold on to old storage here as well.
	flush(FR_EXPLICIT);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshIndexBuffer);
	glExtBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(ushort), &indices[0], GL_STREAM_DRAW);
	glKnown = false;
	streamState = s;
	applyState();
	glExtBufferData(GL_ARRAY_BUFFER, baked.size() * sizeof(Vertex), &baked[0], GL_STREAM_DRAW);
	pointAttributes2D();
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshIndexBuffer);
	drawOwnQuads(count);
}

void Renderer::quads3D(const RenderState& s, const Mat4& transform, const Vertex3* p_vertices, uint count, bool cullBackFaces)
{
	// One draw of its own: the batch goes up first, then the 3D layout and
	// the caller's matrix take the program over for this draw, and the
	// next flush puts the 2D layout and the projection back - glKnown and
	// projectionDirty see to that.
	flush(FR_EXPLICIT);
	applyRareState();
	useProgram(program);
	glExtUniformMatrix4fv(uniformProjection, 1, GL_FALSE, transform.m);
	projectionDirty = true;
	bindReal(s.texture.id);
	applyBlendMode(s.blend);
	if(cullBackFaces) glEnable(GL_CULL_FACE);

	// The uv normalised on the way in, as for a 2D quad.
	std::vector<Vertex3> baked;
	for(uint q = 0; q + 4 <= count; q += MAX_QUADS * 4)
	{
		const uint n = min(count - q, MAX_QUADS * 4) / 4 * 4;
		baked.assign(p_vertices + q, p_vertices + q + n);
		for(uint i = 0; i < n; i++)
		{
			baked[i].uv.x = baked[i].uv.x * s.texture.texelScale.x + s.texture.uvOrigin.x;
			baked[i].uv.y = baked[i].uv.y * s.texture.texelScale.y + s.texture.uvOrigin.y;
		}
		// The same rule as a 2D quad's, checked here because this path does
		// not go through pushQuad.
		for(uint q4 = 0; q4 + 4 <= n; q4 += 4)
		{
			const float u[4] = {baked[q4].uv.x, baked[q4 + 1].uv.x, baked[q4 + 2].uv.x, baked[q4 + 3].uv.x};
			const float v[4] = {baked[q4].uv.y, baked[q4 + 1].uv.y, baked[q4 + 2].uv.y, baked[q4 + 3].uv.y};
			checkTiling(s, u, v);
		}
		glExtBufferData(GL_ARRAY_BUFFER, n * sizeof(Vertex3), &baked[0], GL_STREAM_DRAW);
		pointAttributes3D();
		glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(n / 4 * 6), GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(0));
		counters.draws++;
		counters.drawsByReason[FR_EXPLICIT]++;
		counters.quads += n / 4;
	}
	if(isWatched()) watched.complete = false;

	if(cullBackFaces) glDisable(GL_CULL_FACE);
	bindReal(current.texture.id);
	glKnown = false;
}

void Renderer::nightVision(const TextureRef& copy, const TextureRef& grain, const Vec2f* p_corners,
						   const Vec2f* p_grainUvs1, const Vec2f* p_grainUvs2)
{
	// One draw of its own, as in quads3D().
	flush(FR_EXPLICIT);
	applyRareState();
	useProgram(nightProgram);
	glExtUniformMatrix4fv(uniformNightProjection, 1, GL_FALSE, projection.m);

	// The copy holds each pixel where the target does.
	const TextureRef pictures[3] = {copy, grain, grain};
	Vertex vertices[4];
	float u[3][4], v[3][4];
	for(int i = 0; i < 4; i++)
	{
		Vertex& vertex = vertices[i];
		bakePoint(p_corners[i].x, p_corners[i].y, &vertex.position.x, &vertex.position.y);
		const Vec2f texels[3] = {vertex.position, p_grainUvs1[i], p_grainUvs2[i]};
		for(int k = 0; k < 3; k++)
		{
			u[k][i] = texels[k].x * pictures[k].texelScale.x + pictures[k].uvOrigin.x;
			v[k][i] = texels[k].y * pictures[k].texelScale.y + pictures[k].uvOrigin.y;
		}
		vertex.uv = Vec2f(u[0][i], v[0][i]);
		vertex.color = Vec4f(u[1][i], v[1][i], u[2][i], v[2][i]);
	}
	for(int k = 0; k < 3; k++) checkTiling(RenderState(pictures[k], BM_NORMAL), u[k], v[k]);

	glExtActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, grain.id);
	glExtActiveTexture(GL_TEXTURE0);
	bindReal(copy.id);

	// It replaces what is there, the alpha included.
	applyBlendMode(BM_REPLACE);
	drawOwnQuad(vertices);
}

void Renderer::initWeatherProgram(int effects, int layersPerEffect)
{
	WeatherProgram& shader = weatherPrograms[effects - 1][layersPerEffect - 1];
	std::string vertexSource, fragmentSource;
	writeWeatherShaders(effects, layersPerEffect, &vertexSource, &fragmentSource);
	shader.id = buildProgram("The weather's", vertexSource, fragmentSource);
	shader.uniformProjection = glExtGetUniformLocation(shader.id, "u_projection");
	shader.uniformLight = glExtGetUniformLocation(shader.id, "u_light");
	char name[32];
	for(int i = 0; i < effects * layersPerEffect; i++)
	{
		sprintf(name, "u_scroll%d", i);
		shader.uniformScroll[i] = glExtGetUniformLocation(shader.id, name);
		sprintf(name, "u_shade%d", i);
		shader.uniformShade[i] = glExtGetUniformLocation(shader.id, name);
	}
	glExtUseProgram(shader.id);
	for(int i = 0; i < effects; i++)
	{
		sprintf(name, "u_picture%d", i);
		glExtUniform1i(glExtGetUniformLocation(shader.id, name), i);
	}
}

void Renderer::weather(const std::vector<WeatherLayer>& layers, int layersPerEffect, const Vec2f* p_corners, const Vec3f& light)
{
	const int effects = static_cast<int>(layers.size()) / layersPerEffect;
	if(!effects) return;

	// One draw of its own, as in quads3D().
	flush(FR_EXPLICIT);
	applyRareState();
	const WeatherProgram& shader = weatherPrograms[effects - 1][layersPerEffect - 1];
	useProgram(shader.id);
	glExtUniformMatrix4fv(shader.uniformProjection, 1, GL_FALSE, projection.m);

	// The shader's alpha dims red, green and blue of what is below alike. A light
	// with a colour is the constant of the blend instead, together with how much of
	// what is below still shows, which is the same everywhere under opaque pictures.
	// The constant dims the layers as well, so they are brightened for that.
	const bool colored = light.r != light.g || light.g != light.b;
	float open = 1.0f;
	for(size_t i = 0; i < layers.size(); i++) open *= 1.0f - layers[i].alpha;
	const float shade = colored ? 1.0f / open : light.r;
	glExtUniform1f(shader.uniformLight, colored ? 1.0f : light.r);
	for(size_t i = 0; i < layers.size(); i++)
	{
		glExtUniformMatrix4fv(shader.uniformScroll[i], 1, GL_FALSE, layers[i].scroll.m);
		glExtUniform2f(shader.uniformShade[i], layers[i].brightness * shade, layers[i].alpha);
	}
	if(colored) p_blendColor(open * light.r, open * light.g, open * light.b, 1.0f);

	for(int i = 1; i < effects; i++)
	{
		glExtActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, layers[i * layersPerEffect].textureID);
	}
	glExtActiveTexture(GL_TEXTURE0);
	bindReal(layers[0].textureID);
	applyBlendMode(colored ? BM_CONSTANT : BM_PREMULTIPLIED);

	Vertex vertices[4];
	for(int i = 0; i < 4; i++)
	{
		bakePoint(p_corners[i].x, p_corners[i].y, &vertices[i].position.x, &vertices[i].position.y);
		vertices[i].uv = p_corners[i];
	}
	drawOwnQuad(vertices);
}

void Renderer::lava(const TextureRef& back1, const TextureRef& back2, const TextureRef& front, const TextureRef& edges,
					const std::vector<LavaVertex>& vertices)
{
	const uint count = min(static_cast<uint>(vertices.size()) / 4, MAX_QUADS);
	if(!count) return;

	// One draw of its own, as in quads3D().
	flush(FR_EXPLICIT);
	applyRareState();
	useProgram(lavaProgram);
	glExtUniformMatrix4fv(uniformLavaProjection, 1, GL_FALSE, projection.m);

	const TextureRef pictures[4] = {back1, back2, front, edges};
	for(int i = 1; i < 4; i++)
	{
		glExtActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, pictures[i].id);
	}
	glExtActiveTexture(GL_TEXTURE0);
	bindReal(back1.id);
	applyBlendMode(BM_PREMULTIPLIED);

	const UVMap backMap(back1), frontMap(front), edgesMap(edges);
	std::vector<LavaVertex> baked(vertices.begin(), vertices.begin() + 4 * count);
	for(std::vector<LavaVertex>::iterator i = baked.begin(); i != baked.end(); ++i)
	{
		bakePoint(i->position.x, i->position.y, &i->position.x, &i->position.y);
		backMap.apply(i->back.x, i->back.y, &i->back);
		frontMap.apply(i->front.x, i->front.y, &i->front);
		edgesMap.apply(i->edges.x, i->edges.y, &i->edges);
	}
	glExtBufferData(GL_ARRAY_BUFFER, baked.size() * sizeof(LavaVertex), &baked[0], GL_STREAM_DRAW);
	pointAttributesLava();
	drawOwnQuads(count);
}

void Renderer::rect(const Vec2f& min, const Vec2f& max, const Vec4f& color)
{
	const float x[4] = {min.x, max.x, max.x, min.x};
	const float y[4] = {min.y, min.y, max.y, max.y};
	submitFlat(x, y, color);
}

void Renderer::quads(const Vec2f* p_positions, uint count, const Vec4f& color)
{
	for(uint q = 0; q + 4 <= count; q += 4)
	{
		float x[4], y[4];
		for(int i = 0; i < 4; i++)
		{
			x[i] = p_positions[q + i].x;
			y[i] = p_positions[q + i].y;
		}
		submitFlat(x, y, color);
	}
}

void Renderer::line(const Vec2f& a, const Vec2f& b, float width, const Vec4f& color)
{
	std::vector<Vec2f> points;
	points.push_back(a);
	points.push_back(b);
	polyline(points, width, color, false);
}

void Renderer::polyline(const std::vector<Vec2f>& points, float width, const Vec4f& color, bool closed)
{
	// One quad per segment, half the width to either side, and at a turn of
	// up to ninety degrees a wedge on the outside of the corner between the
	// two segments' ends, so a beam has no notch where it bends. A closed
	// loop's seam is a corner like the others, joined once the last segment
	// has come round to the first.
	const size_t n = points.size();
	if(n < 2) return;
	const size_t segments = closed ? n : n - 1;

	Vec2f prevDir(0.0f, 0.0f), prevUp(0.0f, 0.0f);
	Vec2f firstDir(0.0f, 0.0f), firstUp(0.0f, 0.0f), seam(0.0f, 0.0f);
	bool havePrev = false;
	for(size_t i = 0; i < segments; i++)
	{
		const Vec2f& a = points[i];
		const Vec2f& b = points[(i + 1) % n];
		Vec2f dir(b.x - a.x, b.y - a.y);
		const float length = sqrtf(dir.x * dir.x + dir.y * dir.y);
		if(length <= 0.0f) continue;
		dir.x /= length; dir.y /= length;
		const Vec2f up(dir.y * 0.5f * width, -dir.x * 0.5f * width);

		if(havePrev) joinWedge(a, prevDir, prevUp, dir, up, color);
		else
		{
			firstDir = dir;
			firstUp = up;
			seam = a;
		}

		const float x[4] = {a.x + up.x, b.x + up.x, b.x - up.x, a.x - up.x};
		const float y[4] = {a.y + up.y, b.y + up.y, b.y - up.y, a.y - up.y};
		submitFlat(x, y, color);

		prevDir = dir;
		prevUp = up;
		havePrev = true;
	}

	if(closed && havePrev) joinWedge(seam, prevDir, prevUp, firstDir, firstUp, color);
}

// The wedge at a, where a segment going in prevDir meets one going in dir: a
// quad with two corners on the point, which is a triangle, on the outside of
// a turn of at most ninety degrees. Both tests are dot products - the first
// says how far the line turns, the second's sign which side is the outside.
void Renderer::joinWedge(const Vec2f& a, const Vec2f& prevDir, const Vec2f& prevUp,
						 const Vec2f& dir, const Vec2f& up, const Vec4f& color)
{
	if(prevDir.x * dir.x + prevDir.y * dir.y < 0.0f) return;

	const float dot = prevUp.x * dir.x + prevUp.y * dir.y;
	if(dot > 0.0f)
	{
		const float x[4] = {a.x, a.x, a.x - up.x, a.x - prevUp.x};
		const float y[4] = {a.y, a.y, a.y - up.y, a.y - prevUp.y};
		submitFlat(x, y, color);
	}
	else if(dot < 0.0f)
	{
		const float x[4] = {a.x, a.x, a.x + prevUp.x, a.x + up.x};
		const float y[4] = {a.y, a.y, a.y + prevUp.y, a.y + up.y};
		submitFlat(x, y, color);
	}
}

void Renderer::point(const Vec2f& p, float size, const Vec4f& color)
{
	const float half = size * 0.5f;
	const float x[4] = {p.x - half, p.x + half, p.x + half, p.x - half};
	const float y[4] = {p.y - half, p.y - half, p.y + half, p.y + half};
	const float u[4] = {DISC_U0, DISC_U1, DISC_U1, DISC_U0};
	const float v[4] = {DISC_V0, DISC_V0, DISC_V1, DISC_V1};
	const Vec4f colors[4] = {color, color, color, color};
	submit(flatState(), x, y, u, v, colors);
}

void Renderer::hairline(const Vec2f& a, const Vec2f& b, const Vec4f& colorA, const Vec4f& colorB)
{
	// Baked first, so that the rule below is applied where the pixels are.
	// Across the line a pixel is the one containing the coordinate, a
	// boundary going to the lower side in GL's own coordinates - the column
	// to the left, the row below on the screen - which is llvmpipe's
	// tie-break, measured; along it, lineSpan. A line that is not
	// axis-aligned is the quad polyline would build for it.
	Vec2f p, q;
	bakePoint(a.x, a.y, &p.x, &p.y);
	bakePoint(b.x, b.y, &q.x, &q.y);
	Vec2f corners[4];
	Vec4f colors[4];
	if(p.y == q.y)
	{
		const float row = floorf(p.y);
		float first, last;
		lineSpan(p.x, q.x, &first, &last);
		corners[0] = Vec2f(first, row);
		corners[1] = Vec2f(last, row);
		corners[2] = Vec2f(last, row + 1.0f);
		corners[3] = Vec2f(first, row + 1.0f);
		const bool aFirst = p.x <= q.x;
		colors[0] = colors[3] = aFirst ? colorA : colorB;
		colors[1] = colors[2] = aFirst ? colorB : colorA;
	}
	else if(p.x == q.x)
	{
		const float column = ceilf(p.x) - 1.0f;
		float first, last;
		lineSpan(p.y, q.y, &first, &last);
		corners[0] = Vec2f(column, first);
		corners[1] = Vec2f(column + 1.0f, first);
		corners[2] = Vec2f(column + 1.0f, last);
		corners[3] = Vec2f(column, last);
		const bool aFirst = p.y <= q.y;
		colors[0] = colors[1] = aFirst ? colorA : colorB;
		colors[2] = colors[3] = aFirst ? colorB : colorA;
	}
	else
	{
		Vec2f dir(q.x - p.x, q.y - p.y);
		const float length = sqrtf(dir.x * dir.x + dir.y * dir.y);
		dir.x /= length; dir.y /= length;
		const Vec2f up(dir.y * 0.5f, -dir.x * 0.5f);
		corners[0] = Vec2f(p.x + up.x, p.y + up.y);
		corners[1] = Vec2f(q.x + up.x, q.y + up.y);
		corners[2] = Vec2f(q.x - up.x, q.y - up.y);
		corners[3] = Vec2f(p.x - up.x, p.y - up.y);
		colors[0] = colors[3] = colorA;
		colors[1] = colors[2] = colorB;
	}
	const Vec2f uvs[4] = {Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V), Vec2f(BLOCK_U, BLOCK_V)};
	pushQuad(flatState(), corners, uvs, colors);
}

void Renderer::hairlineRect(const Vec2f& min, const Vec2f& max, const Vec4f& color)
{
	// The four lines of a loop drawn clockwise from the top left, each on
	// its own, so a pixel two of them share is lit twice, as GL lit it.
	//
	// hairline() puts a horizontal line on the row floorf() gives and a
	// vertical one on the column ceilf() - 1 gives, opposite sides of a
	// boundary, and lineSpan() stops every side at the same end whichever
	// way it runs. With the corners on whole pixels that leaves the
	// bottom-left pixel (the left edge's column, the bottom edge's row) lit
	// by neither line; on pixel centres, as the editor draws its pin frames,
	// the left line already lights it. So that pixel is tested, baked,
	// against both lines' rules, and the bottom line reaches one further
	// only where neither lights it.
	const Vec2f topRight(max.x, min.y), bottomLeft(min.x, max.y);
	Vec2f p0, p1, p2;
	bakePoint(min.x, min.y, &p0.x, &p0.y);
	bakePoint(max.x, max.y, &p1.x, &p1.y);
	bakePoint(bottomLeft.x, bottomLeft.y, &p2.x, &p2.y);
	const float cornerColumn = ceilf(p2.x) - 1.0f;
	const float cornerRow = floorf(p2.y);
	const bool leftLightsCorner = lineSpanHas(p2.y, p0.y, cornerRow);
	const bool bottomLightsCorner = lineSpanHas(p1.x, p2.x, cornerColumn);
	const bool extend = !leftLightsCorner && !bottomLightsCorner;

	hairline(min, topRight, color);
	hairline(topRight, max, color);
	hairline(max, extend ? bottomLeft - Vec2f(1.0f, 0.0f) : bottomLeft, color);
	hairline(bottomLeft, min, color);
}

void Renderer::dashes(const std::vector<Vec2f>& points, float width, const Vec4f& color,
					  float on, float off, float phase, bool closed)
{
	const size_t n = points.size();
	const float period = on + off;
	if(n < 2 || period <= 0.0f) return;
	const size_t segments = closed ? n : n - 1;

	// Where along the pattern the path stands; it runs on across corners.
	float travelled = phase;
	for(size_t i = 0; i < segments; i++)
	{
		const Vec2f& a = points[i];
		const Vec2f& b = points[(i + 1) % n];
		Vec2f dir(b.x - a.x, b.y - a.y);
		const float length = sqrtf(dir.x * dir.x + dir.y * dir.y);
		if(length <= 0.0f) continue;
		dir.x /= length; dir.y /= length;
		const Vec2f up(dir.y * 0.5f * width, -dir.x * 0.5f * width);

		float at = 0.0f;
		while(at < length)
		{
			float inPattern = fmodf(travelled + at, period);
			if(inPattern < 0.0f) inPattern += period;
			if(inPattern < on)
			{
				const float run = min(on - inPattern, length - at);
				const Vec2f from(a.x + dir.x * at, a.y + dir.y * at);
				const Vec2f to(a.x + dir.x * (at + run), a.y + dir.y * (at + run));
				const float x[4] = {from.x + up.x, to.x + up.x, to.x - up.x, from.x - up.x};
				const float y[4] = {from.y + up.y, to.y + up.y, to.y - up.y, from.y - up.y};
				submitFlat(x, y, color);
				at += run;
			}
			else at += period - inPattern;
		}
		travelled += length;
	}
}

// --- the flush ---------------------------------------------------------------

void Renderer::applyRareState()
{
	if(!glRareKnown || memcmp(glWriteMask, colorMask, sizeof(colorMask)))
	{
		glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
		memcpy(glWriteMask, colorMask, sizeof(colorMask));
	}
	if(!glRareKnown || glSubtractAlpha != subtractAlpha)
	{
		p_blendEquationSeparate(GL_FUNC_ADD, subtractAlpha ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
		glSubtractAlpha = subtractAlpha;
	}
	if(!glRareKnown || glScissorOn != scissorOn ||
	   (scissorOn && (glScissorPosition != scissorPosition || glScissorSize != scissorSize)))
	{
		applyScissor();
		glScissorOn = scissorOn;
		glScissorPosition = scissorPosition;
		glScissorSize = scissorSize;
	}
	glRareKnown = true;
}

void Renderer::useProgram(uint id)
{
	glExtUseProgram(id);
	glExtBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
	glExtBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
	glExtEnableVertexAttribArray(0);
	glExtEnableVertexAttribArray(1);
	glExtEnableVertexAttribArray(2);
}

void Renderer::drawOwnQuad(const Vertex* p_vertices)
{
	glExtBufferData(GL_ARRAY_BUFFER, 4 * sizeof(Vertex), p_vertices, GL_STREAM_DRAW);
	pointAttributes2D();
	drawOwnQuads(1);
}

void Renderer::drawOwnQuads(uint count)
{
	// Under a program or with indices of its own, so the next flush has to put the
	// others back.
	glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(count * 6), GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(0));
	counters.draws++;
	counters.drawsByReason[FR_EXPLICIT]++;
	counters.quads += count;
	if(isWatched()) watched.complete = false;

	bindReal(current.texture.id);
	glKnown = false;
}

void Renderer::applyState()
{
	const RenderState& s = streamState;
	if(!glKnown)
	{
		useProgram(program);
		glKnown = true;
	}
	applyRareState();

	// The uniforms live in the program and are set only where they moved.
	if(projectionDirty)
	{
		glExtUniformMatrix4fv(uniformProjection, 1, GL_FALSE, projection.m);
		projectionDirty = false;
	}

	bindReal(s.texture.id);
	applyBlendMode(s.blend);
}

void Renderer::draw()
{
	glExtBufferData(GL_ARRAY_BUFFER, queued * sizeof(Vertex), &stream[0], GL_STREAM_DRAW);
	pointAttributes2D();
	glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(queued / 4 * 6), GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(0));
}

void Renderer::flush(FlushReason reason)
{
	counters.flushes++;
	if(!queued) return;

	if(p_recording)
	{
		record(p_recording, streamState, &stream[0], queued);
		queued = 0;
		return;
	}

	applyState();
	draw();
	watch(streamState, &stream[0], queued);

	counters.draws++;
	counters.drawsByReason[reason]++;
	counters.quads += queued / 4;
	checkRecord();
	queued = 0;

	// The binding is the current texture again, which a raw upload or copy
	// after a setTexture relies on.
	bindReal(current.texture.id);
}

void Renderer::record(Recording* p_into, const RenderState& s, const Vertex* p_vertices, uint count) const
{
	p_into->vertices.insert(p_into->vertices.end(), p_vertices, p_vertices + count);
	const std::unordered_map<uint, uint>::const_iterator writes = textureWrites.find(s.texture.id);
	const Recording::Batch batch = {s.texture.id, writes == textureWrites.end() ? 0 : writes->second, s.blend, subtractAlpha,
									{colorMask[0], colorMask[1], colorMask[2], colorMask[3]},
									getClip(), static_cast<uint>(p_into->vertices.size())};
	p_into->batches.push_back(batch);
}

bool Renderer::isWatched() const
{
	return targets.empty() && getClip().to.y > WATCHED_ROWS;
}

void Renderer::watch(const RenderState& s, const Vertex* p_vertices, uint count)
{
	if(!isWatched()) return;

	// A run of quads that reach into the rows at a time
	uint from = 0;
	for(uint q = 0; q <= count; q += 4)
	{
		if(q < count)
		{
			const Vertex* const p = p_vertices + q;
			if(max(max(p[0].position.y, p[1].position.y), max(p[2].position.y, p[3].position.y)) > WATCHED_ROWS) continue;
		}
		if(q > from) record(&watched, s, p_vertices + from, q - from);
		from = q + 4;
	}
}

void Renderer::clear(const Vec4f& color)
{
	flush(FR_EXPLICIT);
	applyRareState();
	glClearColor(color.r, color.g, color.b, color.a);
	glClear(GL_COLOR_BUFFER_BIT);

	// To the watched rows it is a quad like any other.
	const ScreenRegion::Rect clip = getClip();
	const Vec2f from = static_cast<Vec2f>(clip.from), to = static_cast<Vec2f>(clip.to);
	const Vec2f corners[4] = {from, Vec2f(to.x, from.y), to, Vec2f(from.x, to.y)};
	Vertex vertices[4];
	for(int i = 0; i < 4; i++)
	{
		vertices[i].position = corners[i];
		vertices[i].uv = Vec2f(0.0f, 0.0f);
		vertices[i].color = color;
	}
	RenderState s;
	s.blend = BM_REPLACE;
	watch(s, vertices, 4);
}

void Renderer::copyRegion(uint textureId, const Vec2i& destination, const Vec2i& source, const Vec2i& size)
{
	flush(FR_EXPLICIT);
	bindReal(textureId);
	textureWritten(textureId);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, destination.x, destination.y, source.x, source.y, size.x, size.y);
	bindReal(current.texture.id);
}

void Renderer::copyFrame(uint textureId, const Vec2i& destination, const Vec2i& size)
{
	flush(FR_EXPLICIT);
	bindReal(textureId);
	textureWritten(textureId);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, destination.x, destination.y, 0, 0, size.x, size.y);
	bindReal(current.texture.id);
}

void Renderer::invalidate()
{
	glKnown = false;
	glRareKnown = false;
	glBindingKnown = false;
	glBlendKnown = false;
}

void Renderer::resetStats()
{
	memset(&counters, 0, sizeof(counters));
}

// --- the scopes --------------------------------------------------------------

Renderer::ColorMaskScope::ColorMaskScope(bool r, bool g, bool b, bool a)
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	memcpy(previous, renderer.colorMask, sizeof(previous));
	renderer.colorMask[0] = r; renderer.colorMask[1] = g;
	renderer.colorMask[2] = b; renderer.colorMask[3] = a;
}

Renderer::ColorMaskScope::~ColorMaskScope()
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	memcpy(renderer.colorMask, previous, sizeof(previous));
}

Renderer::SubtractAlphaScope::SubtractAlphaScope()
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	previous = renderer.subtractAlpha;
	renderer.subtractAlpha = true;
}

Renderer::SubtractAlphaScope::~SubtractAlphaScope()
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	renderer.subtractAlpha = previous;
}

Renderer::ScissorScope::ScissorScope(const Vec2i& position, const Vec2i& size)
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	previousOn = renderer.scissorOn;
	previousPosition = renderer.scissorPosition;
	previousSize = renderer.scissorSize;

	Vec2i lower = position, upper = position + size;
	if(previousOn)
	{
		lower.x = max(lower.x, previousPosition.x);
		lower.y = max(lower.y, previousPosition.y);
		upper.x = min(upper.x, previousPosition.x + previousSize.x);
		upper.y = min(upper.y, previousPosition.y + previousSize.y);
	}
	renderer.scissorOn = true;
	renderer.scissorPosition = lower;
	renderer.scissorSize = Vec2i(max(0, upper.x - lower.x), max(0, upper.y - lower.y));
}

Renderer::ScissorScope::~ScissorScope()
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	renderer.scissorOn = previousOn;
	renderer.scissorPosition = previousPosition;
	renderer.scissorSize = previousSize;
}

ScreenRegion::Rect Renderer::getClip() const
{
	return scissorOn ? ScreenRegion::Rect(scissorPosition, scissorPosition + scissorSize)
					 : ScreenRegion::Rect(Vec2i(0, 0), targetSize);
}

void Renderer::Recording::clear()
{
	batches.clear();
	vertices.clear();
	complete = true;
}

bool Renderer::Recording::operator == (const Recording& rhs) const
{
	if(!complete || !rhs.complete) return false;
	if(batches.size() != rhs.batches.size() || vertices.size() != rhs.vertices.size()) return false;
	return batches.empty() || (!memcmp(&batches[0], &rhs.batches[0], batches.size() * sizeof(Batch)) &&
							   !memcmp(&vertices[0], &rhs.vertices[0], vertices.size() * sizeof(Vertex)));
}

void Renderer::Recording::addTo(ScreenRegion* p_region) const
{
	uint q = 0;
	for(std::vector<Batch>::const_iterator batch = batches.begin(); batch != batches.end(); ++batch)
	{
		const Vec2f lower = static_cast<Vec2f>(batch->clip.from), upper = static_cast<Vec2f>(batch->clip.to);
		for(; q < batch->end; q += 4)
		{
			Vec2f from = vertices[q].position, to = from;
			for(uint i = q + 1; i < q + 4; i++)
			{
				const Vec2f& p = vertices[i].position;
				from = Vec2f(min(from.x, p.x), min(from.y, p.y));
				to = Vec2f(max(to.x, p.x), max(to.y, p.y));
			}
			from = Vec2f(max(from.x, lower.x), max(from.y, lower.y));
			to = Vec2f(min(to.x, upper.x), min(to.y, upper.y));
			if(from.x < to.x && from.y < to.y) p_region->add(from, to);
		}
	}
}

Renderer::RecordScope::RecordScope(Recording* p_recording)
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	p_previous = renderer.p_recording;
	renderer.p_recording = p_recording;
}

Renderer::RecordScope::~RecordScope()
{
	Renderer& renderer = Renderer::inst();
	renderer.flush(FR_SCOPE);
	renderer.p_recording = p_previous;
}

Renderer::DirectGL::DirectGL()
{
	Renderer::inst().flush(FR_DIRECT);
}

Renderer::DirectGL::~DirectGL()
{
	// What the raw code left in GL is its business; the next flush applies
	// everything again.
	Renderer::inst().invalidate();
}

// --- the read-back -----------------------------------------------------------

#if defined(BLOCKS5_TEST_HOOKS) && !defined(__EMSCRIPTEN__)
void Renderer::checkRecord()
{
	// After a draw: what GL is holding against what the renderer applied.
	// The first twenty disagreements are reported and the rest dropped, or a
	// wrong record would flood the log at every flush.
	static int reported = 0;
	if(reported >= 20) return;

	const RenderState& s = streamState;
	std::string wrong;
	GLint value = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &value);
	if(static_cast<uint>(value) != s.texture.id) wrong += " texture";
	GLint blend[4];
	glGetIntegerv(GL_BLEND_SRC_RGB, &blend[0]);
	glGetIntegerv(GL_BLEND_DST_RGB, &blend[1]);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend[2]);
	glGetIntegerv(GL_BLEND_DST_ALPHA, &blend[3]);
	for(int i = 0; i < 4; i++)
		if(static_cast<GLenum>(blend[i]) != BLEND_FACTORS[s.blend][i]) { wrong += " blend"; break; }
	if((glIsEnabled(GL_BLEND) != 0) == (s.blend == BM_REPLACE)) wrong += " blend-enable";
	glGetIntegerv(GL_CURRENT_PROGRAM, &value);
	if(static_cast<uint>(value) != program) wrong += " program";
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &value);
	if(static_cast<uint>(value) != vertexBuffer) wrong += " vertex-buffer";
	glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &value);
	if(static_cast<uint>(value) != indexBuffer) wrong += " index-buffer";
	GLboolean mask[4];
	glGetBooleanv(GL_COLOR_WRITEMASK, mask);
	for(int i = 0; i < 4; i++)
		if((mask[i] != 0) != colorMask[i]) { wrong += " color-mask"; break; }
	glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &value);
	if((value == GL_FUNC_REVERSE_SUBTRACT) != subtractAlpha) wrong += " alpha-equation";
	const bool scissorIsOn = glIsEnabled(GL_SCISSOR_TEST) != 0;
	if(scissorIsOn != scissorOn) wrong += " scissor";
	else if(scissorOn)
	{
		GLint box[4];
		glGetIntegerv(GL_SCISSOR_BOX, box);
		if(box[0] != scissorPosition.x || box[1] != targetSize.y - scissorPosition.y - scissorSize.y ||
		   box[2] != scissorSize.x || box[3] != scissorSize.y) wrong += " scissor-box";
	}
	if(!wrong.empty())
	{
		reported++;
		printfLog("+ ERROR: the renderer's record disagrees with OpenGL after a draw:%s.\n", wrong.c_str());
	}
}
#else
void Renderer::checkRecord()
{
}
#endif

#if defined(BLOCKS5_TEST_HOOKS) && !defined(__EMSCRIPTEN__)
void Renderer::checkTiling(const RenderState& s, const float* p_u, const float* p_v)
{
	// A quad that samples outside its own picture relies on GL_REPEAT, which
	// only a ref that tiles has (a Texture::WM_REPEAT picture, the frame
	// copy); anything else lands in whatever was packed beside it. Checked on
	// every quad, and frames.sh fails on the line.
	//
	// Against the picture and not the texture: a page holds many pictures,
	// so [0, 1] is the page's edge, a long way past the picture's own. Each
	// axis on its own, because a picture in a page has a different origin
	// and extent in u than in v.
	static int reported = 0;
	if(reported >= 20 || s.texture.tiles || !s.texture.id) return;

	// A texel's worth of slack, so that a coordinate that lands on the far
	// edge by rounding is not a finding: clamping and repeating agree there,
	// and so does the gutter.
	// A copy of the frame runs bottom up, so there scale and extent are negative.
	const float slackU = fabsf(s.texture.texelScale.x), slackV = fabsf(s.texture.texelScale.y);
	const float endU = s.texture.uvOrigin.x + s.texture.uvExtent.x;
	const float endV = s.texture.uvOrigin.y + s.texture.uvExtent.y;
	const float loU = min(s.texture.uvOrigin.x, endU) - slackU;
	const float hiU = max(s.texture.uvOrigin.x, endU) + slackU;
	const float loV = min(s.texture.uvOrigin.y, endV) - slackV;
	const float hiV = max(s.texture.uvOrigin.y, endV) + slackV;

	// Names the last coordinate found outside on each axis, not the
	// furthest: one is enough to point at the quad.
	float badU = p_u[0], badV = p_v[0];
	bool bad = false;
	for(int i = 0; i < 4; i++)
	{
		if(p_u[i] < loU || p_u[i] > hiU) { bad = true; badU = p_u[i]; }
		if(p_v[i] < loV || p_v[i] > hiV) { bad = true; badV = p_v[i]; }
	}
	if(!bad) return;

	// In the picture's own texels, which is what the caller wrote.
	const Vec2f scale(slackU > 0.0f ? s.texture.texelScale.x : 1.0f, slackV > 0.0f ? s.texture.texelScale.y : 1.0f);
	const float texelU = (badU - s.texture.uvOrigin.x) / scale.x;
	const float texelV = (badV - s.texture.uvOrigin.y) / scale.y;
	reported++;
	printfLog("+ ERROR: a quad samples texel %.1f, %.1f of a picture %.0f x %.0f in texture %u, "
			  "which was not declared as tiling.\n",
			  texelU, texelV,
			  s.texture.uvExtent.x / scale.x,
			  s.texture.uvExtent.y / scale.y,
			  s.texture.id);
}
#else
void Renderer::checkTiling(const RenderState&, const float*, const float*)
{
}
#endif
