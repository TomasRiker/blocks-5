#include "pch.h"
#include "glextensions.h"
#include "fatalerror.h"

#ifndef __EMSCRIPTEN__

PFNGLGENFRAMEBUFFERSEXTPROC         glExtGenFramebuffers         = 0;
PFNGLBINDFRAMEBUFFEREXTPROC         glExtBindFramebuffer         = 0;
PFNGLDELETEFRAMEBUFFERSEXTPROC      glExtDeleteFramebuffers      = 0;
PFNGLFRAMEBUFFERTEXTURE2DEXTPROC    glExtFramebufferTexture2D    = 0;
PFNGLCHECKFRAMEBUFFERSTATUSEXTPROC  glExtCheckFramebufferStatus  = 0;

PFNGLACTIVETEXTUREPROC               glExtActiveTexture = 0;
PFNGLCREATESHADERPROC                glExtCreateShader = 0;
PFNGLSHADERSOURCEPROC                glExtShaderSource = 0;
PFNGLCOMPILESHADERPROC               glExtCompileShader = 0;
PFNGLGETSHADERIVPROC                 glExtGetShaderiv = 0;
PFNGLGETSHADERINFOLOGPROC            glExtGetShaderInfoLog = 0;
PFNGLDELETESHADERPROC                glExtDeleteShader = 0;
PFNGLCREATEPROGRAMPROC               glExtCreateProgram = 0;
PFNGLATTACHSHADERPROC                glExtAttachShader = 0;
PFNGLBINDATTRIBLOCATIONPROC          glExtBindAttribLocation = 0;
PFNGLLINKPROGRAMPROC                 glExtLinkProgram = 0;
PFNGLGETPROGRAMIVPROC                glExtGetProgramiv = 0;
PFNGLGETPROGRAMINFOLOGPROC           glExtGetProgramInfoLog = 0;
PFNGLUSEPROGRAMPROC                  glExtUseProgram = 0;
PFNGLDELETEPROGRAMPROC               glExtDeleteProgram = 0;
PFNGLGETUNIFORMLOCATIONPROC          glExtGetUniformLocation = 0;
PFNGLUNIFORM1IPROC                   glExtUniform1i = 0;
PFNGLUNIFORM1FPROC                   glExtUniform1f = 0;
PFNGLUNIFORM2FPROC                   glExtUniform2f = 0;
PFNGLUNIFORMMATRIX4FVPROC            glExtUniformMatrix4fv = 0;
PFNGLENABLEVERTEXATTRIBARRAYPROC     glExtEnableVertexAttribArray = 0;
PFNGLDISABLEVERTEXATTRIBARRAYPROC    glExtDisableVertexAttribArray = 0;
PFNGLVERTEXATTRIBPOINTERPROC         glExtVertexAttribPointer = 0;
PFNGLGENBUFFERSPROC                  glExtGenBuffers = 0;
PFNGLBINDBUFFERPROC                  glExtBindBuffer = 0;
PFNGLBUFFERDATAPROC                  glExtBufferData = 0;
PFNGLDELETEBUFFERSPROC               glExtDeleteBuffers = 0;

namespace
{
	// Fences, the one group that may be missing. Spelled out here because
	// SDL 1.2's header is older than they are.
	void*  (APIENTRY* glExtFenceSync)     (GLenum condition, GLbitfield flags) = 0;
	GLenum (APIENTRY* glExtClientWaitSync)(void* p_fence, GLbitfield flags, uint64 nanoseconds) = 0;
	void   (APIENTRY* glExtDeleteSync)    (void* p_fence) = 0;

	// The EXT name first, then the core name. Drivers with GL 3.0 carry both,
	// older ones only the suffixed one, and the semantics are the same for
	// everything used here.
	void* getProc(const char* p_name, const char* p_fallback)
	{
		void* p_proc = SDL_GL_GetProcAddress(p_name);
		if(!p_proc) p_proc = SDL_GL_GetProcAddress(p_fallback);
		return p_proc;
	}

	// A missing group ends the game. The message is all the player can act
	// on: GL_VERSION and GL_RENDERER say which machine this is, and "GDI
	// Generic" there means Windows has no graphics driver in play (a fresh
	// installation, safe mode, a remote desktop). English, because init()
	// runs before main() loads languages.txt.
	void require(bool present, const char* p_what)
	{
		if(present) return;

		const char* p_version  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
		const char* p_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
		const char* p_vendor   = reinterpret_cast<const char*>(glGetString(GL_VENDOR));

		std::string message("Blocks 5 needs a graphics driver with OpenGL 2.0.\n\n");
		message += "Missing:   ";
		message += p_what;
		message += "\n\nOpenGL:    ";
		message += p_version  ? p_version  : "(none)";
		message += "\nRenderer:  ";
		message += p_renderer ? p_renderer : "(none)";
		message += "\nVendor:    ";
		message += p_vendor   ? p_vendor   : "(none)";
		message += "\n\nThis usually means that no graphics driver is installed, or\n"
		           "that the game is running through a remote desktop session.\n"
		           "Installing the driver for your graphics card should fix it.";

		fatalError("Blocks 5 - graphics driver too old", message);
	}
}

#endif

namespace
{
	// Read by init(), which runs before anything asks for it.
	int theMaxTextureSize = 0;
}

int GLExtensions::maxTextureSize()
{
	return theMaxTextureSize;
}

void GLExtensions::init()
{
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &theMaxTextureSize);
	printfLog("  GL: the largest texture this machine takes is %dx%d.\n",
			  theMaxTextureSize, theMaxTextureSize);

#ifdef __EMSCRIPTEN__

	// Framebuffer objects, shaders and vertex buffers are all core in WebGL 1,
	// so there is nothing to load here and nothing that can be missing.
	printfLog("  GL: framebuffer objects, shaders and buffers are core in WebGL.\n");

#else

	const char* p_extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
	const bool advertised = p_extensions &&
	                        (strstr(p_extensions, "GL_EXT_framebuffer_object") ||
	                         strstr(p_extensions, "GL_ARB_framebuffer_object"));

	glExtGenFramebuffers         = reinterpret_cast<PFNGLGENFRAMEBUFFERSEXTPROC>        (getProc("glGenFramebuffersEXT",         "glGenFramebuffers"));
	glExtBindFramebuffer         = reinterpret_cast<PFNGLBINDFRAMEBUFFEREXTPROC>        (getProc("glBindFramebufferEXT",         "glBindFramebuffer"));
	glExtDeleteFramebuffers      = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSEXTPROC>     (getProc("glDeleteFramebuffersEXT",      "glDeleteFramebuffers"));
	glExtFramebufferTexture2D    = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DEXTPROC>   (getProc("glFramebufferTexture2DEXT",    "glFramebufferTexture2D"));
	glExtCheckFramebufferStatus  = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSEXTPROC> (getProc("glCheckFramebufferStatusEXT",  "glCheckFramebufferStatus"));

	// The extension list is only information; what decides is whether all five
	// pointers are there. A driver that carries the names but does not
	// advertise them is usable - the other way round is not.
	printfLog("  Framebuffer objects: %s in the extension string\n",
			  advertised ? "advertised" : "NOT advertised");
	require(glExtGenFramebuffers && glExtBindFramebuffer && glExtDeleteFramebuffers &&
	        glExtFramebufferTexture2D && glExtCheckFramebufferStatus,
	        "framebuffer objects");

	// GL 2.0: the programs the renderer and the present filters draw with, and
	// the vertex buffers they draw from.
	glExtActiveTexture            = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(SDL_GL_GetProcAddress("glActiveTexture"));
	glExtCreateShader             = reinterpret_cast<PFNGLCREATESHADERPROC>(SDL_GL_GetProcAddress("glCreateShader"));
	glExtShaderSource             = reinterpret_cast<PFNGLSHADERSOURCEPROC>(SDL_GL_GetProcAddress("glShaderSource"));
	glExtCompileShader            = reinterpret_cast<PFNGLCOMPILESHADERPROC>(SDL_GL_GetProcAddress("glCompileShader"));
	glExtGetShaderiv              = reinterpret_cast<PFNGLGETSHADERIVPROC>(SDL_GL_GetProcAddress("glGetShaderiv"));
	glExtGetShaderInfoLog         = reinterpret_cast<PFNGLGETSHADERINFOLOGPROC>(SDL_GL_GetProcAddress("glGetShaderInfoLog"));
	glExtDeleteShader             = reinterpret_cast<PFNGLDELETESHADERPROC>(SDL_GL_GetProcAddress("glDeleteShader"));
	glExtCreateProgram            = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(SDL_GL_GetProcAddress("glCreateProgram"));
	glExtAttachShader             = reinterpret_cast<PFNGLATTACHSHADERPROC>(SDL_GL_GetProcAddress("glAttachShader"));
	glExtBindAttribLocation       = reinterpret_cast<PFNGLBINDATTRIBLOCATIONPROC>(SDL_GL_GetProcAddress("glBindAttribLocation"));
	glExtLinkProgram              = reinterpret_cast<PFNGLLINKPROGRAMPROC>(SDL_GL_GetProcAddress("glLinkProgram"));
	glExtGetProgramiv             = reinterpret_cast<PFNGLGETPROGRAMIVPROC>(SDL_GL_GetProcAddress("glGetProgramiv"));
	glExtGetProgramInfoLog        = reinterpret_cast<PFNGLGETPROGRAMINFOLOGPROC>(SDL_GL_GetProcAddress("glGetProgramInfoLog"));
	glExtUseProgram               = reinterpret_cast<PFNGLUSEPROGRAMPROC>(SDL_GL_GetProcAddress("glUseProgram"));
	glExtDeleteProgram            = reinterpret_cast<PFNGLDELETEPROGRAMPROC>(SDL_GL_GetProcAddress("glDeleteProgram"));
	glExtGetUniformLocation       = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(SDL_GL_GetProcAddress("glGetUniformLocation"));
	glExtUniform1i                = reinterpret_cast<PFNGLUNIFORM1IPROC>(SDL_GL_GetProcAddress("glUniform1i"));
	glExtUniform1f                = reinterpret_cast<PFNGLUNIFORM1FPROC>(SDL_GL_GetProcAddress("glUniform1f"));
	glExtUniform2f                = reinterpret_cast<PFNGLUNIFORM2FPROC>(SDL_GL_GetProcAddress("glUniform2f"));
	glExtUniformMatrix4fv         = reinterpret_cast<PFNGLUNIFORMMATRIX4FVPROC>(SDL_GL_GetProcAddress("glUniformMatrix4fv"));
	glExtEnableVertexAttribArray  = reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(SDL_GL_GetProcAddress("glEnableVertexAttribArray"));
	glExtDisableVertexAttribArray = reinterpret_cast<PFNGLDISABLEVERTEXATTRIBARRAYPROC>(SDL_GL_GetProcAddress("glDisableVertexAttribArray"));
	glExtVertexAttribPointer      = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(SDL_GL_GetProcAddress("glVertexAttribPointer"));
	glExtGenBuffers               = reinterpret_cast<PFNGLGENBUFFERSPROC>(SDL_GL_GetProcAddress("glGenBuffers"));
	glExtBindBuffer               = reinterpret_cast<PFNGLBINDBUFFERPROC>(SDL_GL_GetProcAddress("glBindBuffer"));
	glExtBufferData               = reinterpret_cast<PFNGLBUFFERDATAPROC>(SDL_GL_GetProcAddress("glBufferData"));
	glExtDeleteBuffers            = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteBuffers"));

	require(glExtActiveTexture &&
	        glExtCreateShader &&
	        glExtShaderSource &&
	        glExtCompileShader &&
	        glExtGetShaderiv &&
	        glExtGetShaderInfoLog &&
	        glExtDeleteShader &&
	        glExtCreateProgram &&
	        glExtAttachShader &&
	        glExtBindAttribLocation &&
	        glExtLinkProgram &&
	        glExtGetProgramiv &&
	        glExtGetProgramInfoLog &&
	        glExtUseProgram &&
	        glExtDeleteProgram &&
	        glExtGetUniformLocation &&
	        glExtUniform1i &&
	        glExtUniform1f &&
	        glExtUniform2f &&
	        glExtUniformMatrix4fv &&
	        glExtEnableVertexAttribArray &&
	        glExtDisableVertexAttribArray &&
	        glExtVertexAttribPointer,
	        "shaders (OpenGL 2.0)");
	require(glExtGenBuffers && glExtBindBuffer && glExtBufferData && glExtDeleteBuffers,
	        "vertex buffer objects");

	// Here the extension list does decide: under Linux a pointer comes back
	// for every name, whether the driver has the function or not.
	if(p_extensions && strstr(p_extensions, "GL_ARB_sync"))
	{
		glExtFenceSync      = reinterpret_cast<void*  (APIENTRY*)(GLenum, GLbitfield)>        (SDL_GL_GetProcAddress("glFenceSync"));
		glExtClientWaitSync = reinterpret_cast<GLenum (APIENTRY*)(void*, GLbitfield, uint64)> (SDL_GL_GetProcAddress("glClientWaitSync"));
		glExtDeleteSync     = reinterpret_cast<void   (APIENTRY*)(void*)>                     (SDL_GL_GetProcAddress("glDeleteSync"));
	}
#endif
}

#ifndef __EMSCRIPTEN__

void GLExtensions::finish()
{
	glFinish();

	// Not every driver waits there. Intel's for Windows from 2012 returns at
	// once and queues up to seven frames, but it does wait for a fence. One
	// whose fences never come is given up on after a second in all.
	static int misses = 0;
	if(!glExtFenceSync || !glExtClientWaitSync || !glExtDeleteSync || misses == 10) return;
	const GLenum GPU_COMMANDS_COMPLETE = 0x9117, ALREADY_SIGNALED = 0x911A, CONDITION_SATISFIED = 0x911C;
	const GLbitfield FLUSH_COMMANDS = 1;
	void* const p_fence = glExtFenceSync(GPU_COMMANDS_COMPLETE, 0);
	const GLenum result = glExtClientWaitSync(p_fence, FLUSH_COMMANDS, 100000000);
	glExtDeleteSync(p_fence);
	if(result == ALREADY_SIGNALED || result == CONDITION_SATISFIED) misses = 0;
	else if(++misses == 10) printfLog("- WARNING: Fences do not work here (0x%x), so the GPU may lag behind.\n", result);
}

#endif
