#include "pch.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#include "web_audio.h"
// Defined further down, with the other browser fullscreen helpers.
static EM_BOOL engineFullScreenHotkey(int, const EmscriptenKeyboardEvent*, void*);
#endif
#ifdef _WIN32
// For the fullscreen switch: the window style is set directly, bypassing SDL.
#include <SDL_syswm.h>
// The tablet gestures turned off for the game's window (hookWindowProc).
#include <tpcshrd.h>
#elif !defined(__EMSCRIPTEN__)
// The same for X11, but in a translation unit of its own: <X11/Xlib.h> takes
// Font, Window, Screen and Cursor as type names of its own, and the game's
// classes are called exactly that.
#include "linux_window.h"
#endif
// For followOutput(): whether the output is still there, whether the system's
// default is another by now, and moving to it.
#include <AL/alext.h>
#include <atomic>
#include "engine.h"
#include "inputtime.h"
#include "glextensions.h"
#include "fatalerror.h"
#include "testhooks.h"
#include "u_all.h"
#ifdef __EMSCRIPTEN__
#include "web_bluescreen.h"
#include "web_transfer.h"
#endif
#include "gamestate.h"
#include "soundinstance.h"
#include "texture.h"
#include "textureatlas.h"
#include "sprite.h"
#include "teleportspiral.h"
#include "font.h"
#include "sound.h"
#include "streamedsound.h"
#include "gui.h"
#include "tileset.h"
#include "crossfade.h"
#include "filesystem.h"
#include "img_save.h"
#include "videorecorder.h"
#include "audiocapture.h"

// Headroom for the audio mix. Music and a dozen effects at full volume sum past
// full scale: without it the menu demo, the passage measured, reaches -9.6 LUFS
// with 0.64% of its samples beyond full scale, clipped wherever the mix becomes
// integers on its way to the speakers or into a video - audible distortion.
// The ceiling picks the number: a true peak no higher than -1 dBTP, since a
// lossy encoder (the videos' MP3) can overshoot on decoding. Measured off
// OpenAL Soft's float output, which it hands on unclamped, in ten recordings of
// the demo: its worst true peak, explosions landing on the music, stands 16.5 dB
// above its loudness, so 0.38 gives -1.4 dBTP at worst and -18.0 LUFS. That is
// under the -14 to -16 LUFS the video portals normalise to, and no number meets
// both; the ceiling is the one that keeps the distortion out. A property of the
// mixture, not a matter of taste, so not an option: the player's own sliders
// are untouched and still read 100%.
const float MASTER_HEADROOM = 0.38f;

#ifdef __EMSCRIPTEN__
// The touch id pre.js gives a touch the browser cancelled, handed on to SDL as
// the lift it needs: the SDL_FINGERUP made of it carries this, and the release
// SDL made just before it is none (mainLoopIteration). 'CANC', and in no
// danger of meeting a real id: SDL gives a touch of the page its default of 0
// and a mouse's -1.
const Uint32 CANCELLED_TOUCH = 0x43414e43;
#endif

#ifdef _WIN32
// wglSwapIntervalEXT and its query, fetched in init() and called again by the
// frame cap. 0 where the driver has neither.
namespace
{
	typedef BOOL (WINAPI* SwapIntervalFunction)(int);
	typedef int (WINAPI* GetSwapIntervalFunction)();
	SwapIntervalFunction p_setSwapInterval = 0;
	GetSwapIntervalFunction p_getSwapInterval = 0;
}
#endif

Engine::Engine()
{
	initialized = false;
	appActive = true;

	for(int i = 0; i < NUM_KEY_SLOTS; i++)
	{
		keyData[i] = 0;
		keyHeld[i] = false;
		keyPressNumber[i] = 0;
		buttonData[i] = 0;
	}
	fingerPress = false;
	penPress = false;
	fingerPending = false;
	penPending = false;
	inputTime = 0;
	numPresses = 0;
	numResets = 0;

	time = 0;
	dragButtons = 0;
	dragAxis = -1;
	dragBlocked = false;
	grabbingKey = false;
	grabResult = GRAB_WAITING;
	grabDeadline = 0;
	grabHasDeadline = false;
	p_crossfade = 0;
	p_display = 0;
	p_audioDevice = 0;
	p_audioContext = 0;
	outputLost = false;
	outputCheckedAt = 0;
	p_currentMusic = 0;
	soundVolume = musicVolume = menuMusicVolume = 1.0f;
	p_stateToBeEntered = 0;
	p_stateToGetFocus = 0;
	p_stateToLoseFocus = 0;
	p_recordingIconTexture = 0;
	crossfadeTime = -1.0f;
	crossfadeDuration = 0.0f;
	p_videoRecorder = 0;
	p_audioCapture = 0;
	p_muteIconTexture = 0;
	p_cursor1x = 0;
	p_cursor2x = 0;
	cursorScale = 0;
	frameBufferID = 0;
	frameTextureID = 0;
	renderTargetID = 0;
	presentVertexBuffer = 0;
	// The four filters. They stand before loadConfig(), which looks one of them
	// up by name, and that is long before the GL context; their GL state comes
	// into being only in createUpscalerGL(). The order is the options dialog's:
	// the best first, the matter of style last.
	p_sharpFit = new U_SharpFit();
	p_crt      = new U_Crt();
	upscalers.push_back(p_sharpFit);
	upscalers.push_back(new U_Sharp());
	upscalers.push_back(new U_Smooth());
	upscalers.push_back(p_crt);
	crtAvailable = true;
	p_wantedUpscaler = p_sharpFit;
	turningOff = false;
	turnOffBegin = 0;
	fullScreen = false;
	fullScreenOverride = -1;
	leftFullScreen = false;
	splashSkipped = false;
	frameDelay = 0;
	ticksToCrash = 0;
	frameCapped = true;
	vsync = true;
	soundWanted = true;
	refreshDivider = 0;
	frameCapCheckedAt = 0;
	p_frameCapMonitor = 0;
	displayChanged = false;
	frameCapHz = 0.0f;
	frameGapCount = 0;
	frameGapSum = 0.0f;
	refreshPeriod = 0.0f;
	lastCallbackAt = 0.0;
	lastPassAt = 0.0;
	framesSkipped = 0;
	tickFraction = 0.0f;
	betweenTicks = false;
	renderStep = 1.0f;
	lastRenderTime = 0;
	lastRenderFraction = 0.0f;
	recordingStartTime = 0;
	recordingStartTicks = 0;
	nextRecordedFrame = 0;
	logicMinusTicks = 0;
	performanceShown = false;
	renderDraws = 0;
	renderedFrames = 0;
	sceneTick = 0;
	lastFrameBegin = 0;
	swallowedReturn = false;
	windowedSize = Vec2i(0, 0);      // 0 = nothing chosen yet, init() decides
	windowedPosition = Vec2i(0, 0);
	windowedPositionKnown = false;
	maximized = false;
#ifdef _WIN32
	inSizeMove = false;
#endif
	rowsBelowScreen = 0;
	savedWindowStyle = 0;
	muted = false;
	checkForUpdates = false;
	timePlayed = 0;
	doScreenshot = false;
}

Engine::~Engine()
{
	exit();

	// The GL state fell in exit(); here only the objects fall.
	for(std::vector<Upscaler*>::iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		delete *i;
	}
	upscalers.clear();
	p_sharpFit = 0;
	p_crt = 0;
	p_wantedUpscaler = 0;
}

namespace
{
	// What a key is called in config.xml. The number is no good for that:
	// SDLK_LEFT is 276 under SDL 1.2 and 1104 in the browser.
	struct KeyName
	{
		const char* p_name;
		int         key;
	};

	const KeyName p_keyNames[] =
	{
		{"UNKNOWN", SDLK_UNKNOWN}     , {"BACKSPACE", SDLK_BACKSPACE} , {"TAB", SDLK_TAB},
		{"CLEAR", SDLK_CLEAR}         , {"RETURN", SDLK_RETURN}       , {"PAUSE", SDLK_PAUSE},
		{"ESCAPE", SDLK_ESCAPE}       , {"SPACE", SDLK_SPACE}         , {"EXCLAIM", SDLK_EXCLAIM},
		{"QUOTEDBL", SDLK_QUOTEDBL}   , {"HASH", SDLK_HASH}           , {"DOLLAR", SDLK_DOLLAR},
		{"AMPERSAND", SDLK_AMPERSAND} , {"QUOTE", SDLK_QUOTE}         , {"LEFTPAREN", SDLK_LEFTPAREN},
		{"RIGHTPAREN", SDLK_RIGHTPAREN}, {"ASTERISK", SDLK_ASTERISK}   , {"PLUS", SDLK_PLUS},
		{"COMMA", SDLK_COMMA}         , {"MINUS", SDLK_MINUS}         , {"PERIOD", SDLK_PERIOD},
		{"SLASH", SDLK_SLASH}         , {"0", SDLK_0}                 , {"1", SDLK_1},
		{"2", SDLK_2}                 , {"3", SDLK_3}                 , {"4", SDLK_4},
		{"5", SDLK_5}                 , {"6", SDLK_6}                 , {"7", SDLK_7},
		{"8", SDLK_8}                 , {"9", SDLK_9}                 , {"COLON", SDLK_COLON},
		{"SEMICOLON", SDLK_SEMICOLON} , {"LESS", SDLK_LESS}           , {"EQUALS", SDLK_EQUALS},
		{"GREATER", SDLK_GREATER}     , {"QUESTION", SDLK_QUESTION}   , {"AT", SDLK_AT},
		{"LEFTBRACKET", SDLK_LEFTBRACKET}, {"BACKSLASH", SDLK_BACKSLASH} , {"RIGHTBRACKET", SDLK_RIGHTBRACKET},
		{"CARET", SDLK_CARET}         , {"UNDERSCORE", SDLK_UNDERSCORE}, {"BACKQUOTE", SDLK_BACKQUOTE},
		{"a", SDLK_a}                 , {"b", SDLK_b}                 , {"c", SDLK_c},
		{"d", SDLK_d}                 , {"e", SDLK_e}                 , {"f", SDLK_f},
		{"g", SDLK_g}                 , {"h", SDLK_h}                 , {"i", SDLK_i},
		{"j", SDLK_j}                 , {"k", SDLK_k}                 , {"l", SDLK_l},
		{"m", SDLK_m}                 , {"n", SDLK_n}                 , {"o", SDLK_o},
		{"p", SDLK_p}                 , {"q", SDLK_q}                 , {"r", SDLK_r},
		{"s", SDLK_s}                 , {"t", SDLK_t}                 , {"u", SDLK_u},
		{"v", SDLK_v}                 , {"w", SDLK_w}                 , {"x", SDLK_x},
		{"y", SDLK_y}                 , {"z", SDLK_z}                 , {"DELETE", SDLK_DELETE},
		{"KP0", SDLK_KP0}             , {"KP1", SDLK_KP1}             , {"KP2", SDLK_KP2},
		{"KP3", SDLK_KP3}             , {"KP4", SDLK_KP4}             , {"KP5", SDLK_KP5},
		{"KP6", SDLK_KP6}             , {"KP7", SDLK_KP7}             , {"KP8", SDLK_KP8},
		{"KP9", SDLK_KP9}             , {"KP_PERIOD", SDLK_KP_PERIOD} , {"KP_DIVIDE", SDLK_KP_DIVIDE},
		{"KP_MULTIPLY", SDLK_KP_MULTIPLY}, {"KP_MINUS", SDLK_KP_MINUS}   , {"KP_PLUS", SDLK_KP_PLUS},
		{"KP_ENTER", SDLK_KP_ENTER}   , {"KP_EQUALS", SDLK_KP_EQUALS} , {"UP", SDLK_UP},
		{"DOWN", SDLK_DOWN}           , {"RIGHT", SDLK_RIGHT}         , {"LEFT", SDLK_LEFT},
		{"INSERT", SDLK_INSERT}       , {"HOME", SDLK_HOME}           , {"END", SDLK_END},
		{"PAGEUP", SDLK_PAGEUP}       , {"PAGEDOWN", SDLK_PAGEDOWN}   , {"F1", SDLK_F1},
		{"F2", SDLK_F2}               , {"F3", SDLK_F3}               , {"F4", SDLK_F4},
		{"F5", SDLK_F5}               , {"F6", SDLK_F6}               , {"F7", SDLK_F7},
		{"F8", SDLK_F8}               , {"F9", SDLK_F9}               , {"F10", SDLK_F10},
		{"F11", SDLK_F11}             , {"F12", SDLK_F12}             , {"F13", SDLK_F13},
		{"F14", SDLK_F14}             , {"F15", SDLK_F15}             , {"NUMLOCK", SDLK_NUMLOCK},
		{"CAPSLOCK", SDLK_CAPSLOCK}   , {"SCROLLOCK", SDLK_SCROLLOCK} , {"RSHIFT", SDLK_RSHIFT},
		{"LSHIFT", SDLK_LSHIFT}       , {"RCTRL", SDLK_RCTRL}         , {"LCTRL", SDLK_LCTRL},
		{"RALT", SDLK_RALT}           , {"LALT", SDLK_LALT}           , {"RMETA", SDLK_RMETA},
		{"LMETA", SDLK_LMETA}         , {"LSUPER", SDLK_LSUPER}       , {"RSUPER", SDLK_RSUPER},
		{"MODE", SDLK_MODE}           , {"COMPOSE", SDLK_COMPOSE}     , {"HELP", SDLK_HELP},
		{"PRINT", SDLK_PRINT}         , {"SYSREQ", SDLK_SYSREQ}       , {"BREAK", SDLK_BREAK},
		{"MENU", SDLK_MENU}           , {"POWER", SDLK_POWER}         , {"EURO", SDLK_EURO},
		{"UNDO", SDLK_UNDO},
	};

	std::string keyboardVKId(int key)
	{
		for(uint i = 0; i < sizeof(p_keyNames) / sizeof(p_keyNames[0]); i++)
		{
			if(p_keyNames[i].key == key) return std::string("key:") + p_keyNames[i].p_name;
		}

		// If this build knows the key but the table does not: as a number.
		char temp[32] = "";
		sprintf(temp, "key:#%d", key);
		return temp;
	}

	// What the player reads for a key, as against the id above, which
	// config.xml holds and so can never be translated. Only keys somebody is
	// likely to bind; the rest fall back to SDL's own name. The ids are spelled
	// out rather than composed so that verify.py, which collects "$..."
	// literals, fails on one that languages.txt lacks.
	const struct { int key; const char* p_id; } p_keyDisplayNames[] =
	{
		{SDLK_LEFT, "$VK_KEYBOARD_LEFT"},           {SDLK_RIGHT, "$VK_KEYBOARD_RIGHT"},
		{SDLK_UP, "$VK_KEYBOARD_UP"},               {SDLK_DOWN, "$VK_KEYBOARD_DOWN"},
		{SDLK_RETURN, "$VK_KEYBOARD_RETURN"},       {SDLK_KP_ENTER, "$VK_KEYBOARD_KP_ENTER"},
		{SDLK_ESCAPE, "$VK_KEYBOARD_ESCAPE"},       {SDLK_SPACE, "$VK_KEYBOARD_SPACE"},
		{SDLK_TAB, "$VK_KEYBOARD_TAB"},             {SDLK_BACKSPACE, "$VK_KEYBOARD_BACKSPACE"},
		{SDLK_DELETE, "$VK_KEYBOARD_DELETE"},       {SDLK_INSERT, "$VK_KEYBOARD_INSERT"},
		{SDLK_HOME, "$VK_KEYBOARD_HOME"},           {SDLK_END, "$VK_KEYBOARD_END"},
		{SDLK_PAGEUP, "$VK_KEYBOARD_PAGEUP"},       {SDLK_PAGEDOWN, "$VK_KEYBOARD_PAGEDOWN"},
		{SDLK_LSHIFT, "$VK_KEYBOARD_LSHIFT"},       {SDLK_RSHIFT, "$VK_KEYBOARD_RSHIFT"},
		{SDLK_LCTRL, "$VK_KEYBOARD_LCTRL"},         {SDLK_RCTRL, "$VK_KEYBOARD_RCTRL"},
		{SDLK_LALT, "$VK_KEYBOARD_LALT"},           {SDLK_RALT, "$VK_KEYBOARD_RALT"},
		{SDLK_PAUSE, "$VK_KEYBOARD_PAUSE"},
		{SDLK_KP0, "$VK_KEYBOARD_KP0"},             {SDLK_KP1, "$VK_KEYBOARD_KP1"},
		{SDLK_KP2, "$VK_KEYBOARD_KP2"},             {SDLK_KP3, "$VK_KEYBOARD_KP3"},
		{SDLK_KP4, "$VK_KEYBOARD_KP4"},             {SDLK_KP5, "$VK_KEYBOARD_KP5"},
		{SDLK_KP6, "$VK_KEYBOARD_KP6"},             {SDLK_KP7, "$VK_KEYBOARD_KP7"},
		{SDLK_KP8, "$VK_KEYBOARD_KP8"},             {SDLK_KP9, "$VK_KEYBOARD_KP9"},
		// These five need an entry more than the rest do: SDL names them
		// "[+]", "[-]", "[*]", "[/]" and "[.]", and a keycap drawn around a
		// pair of brackets reads as a fault rather than as a key.
		{SDLK_KP_PLUS, "$VK_KEYBOARD_KP_PLUS"},     {SDLK_KP_MINUS, "$VK_KEYBOARD_KP_MINUS"},
		{SDLK_KP_MULTIPLY, "$VK_KEYBOARD_KP_MULTIPLY"},
		{SDLK_KP_DIVIDE, "$VK_KEYBOARD_KP_DIVIDE"}, {SDLK_KP_PERIOD, "$VK_KEYBOARD_KP_PERIOD"},
	};

	std::string keyboardNiceName(int key, const char* p_sdlName)
	{
		for(uint i = 0; i < sizeof(p_keyDisplayNames) / sizeof(p_keyDisplayNames[0]); i++)
		{
			if(p_keyDisplayNames[i].key == key) return p_keyDisplayNames[i].p_id;
		}

		// SDL's own name otherwise, with the first letter raised: it hands back
		// "f5" and "a", and a button captioned "f5" reads as a fault. The
		// function keys need nothing more than this.
		std::string name = p_sdlName ? p_sdlName : "";
		if(name.empty()) return "?";
		name[0] = static_cast<char>(toupper(static_cast<unsigned char>(name[0])));
		return name;
	}
}

bool Engine::init(const std::string& windowCaption,
				  const std::string& windowIconFilename,
				  uint width,
				  uint height,
				  bool defaultFullScreen)
{
	if(initialized) return false;

	screenSize = Vec2i(width, height);
	screenPow2Size = Vec2i(nextPow2(width), nextPow2(height));

	// Order: default, config.xml, command line. From here on only fullScreen
	// counts, never defaultFullScreen again.
	fullScreen = defaultFullScreen;
#ifdef __EMSCRIPTEN__
	// The Fullscreen API needs a user gesture, so the browser starts windowed.
	fullScreen = false;
#endif
	// Load the configuration. Sets windowedSize if the file says anything
	// about it.
	loadConfig();

	if(fullScreenOverride >= 0) fullScreen = (fullScreenOverride != 0);

	printfLog("* Language: %s\n", language.c_str());

	// initialize SDL
	printfLog("* Initializing SDL ...\n");
	InputTime::beforeSDLInit();
	if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_JOYSTICK))
	{
		graphicsError("The game could not get access to the screen.",
					  "Das Spiel hat keinen Zugriff auf den Bildschirm bekommen.", SDL_GetError());
	}
	InputTime::afterSDLInit();

	SDL_WM_SetCaption(windowCaption.c_str(), windowCaption.c_str());
	SDL_EnableKeyRepeat(140, 60);
	SDL_EnableUNICODE(1);

	// add every key as a VK
	for(int k = 0; k < SDLK_LAST; k++)
	{
		VirtualKey vk;
		const char* p_name = SDL_GetKeyName(static_cast<SDLKey>(k));
		vk.name = std::string("Keyboard ") + (p_name ? p_name : "???");
		vk.niceName = keyboardNiceName(k, p_name);
		vk.id = keyboardVKId(k);
		vk.key = k;
		vk.down = false;
		virtualKeys.push_back(vk);
	}

	// The six keys of the mouse drag, directly behind the keyboard block:
	// main.cpp registers its actions before init() runs, so a binding must be
	// nameable before this table exists. A keyboard VK is its own key code;
	// these have the constant base SDLK_LAST whatever joysticks turn up
	// (getMouseDragVK). updateMouseDrag() sets them as a hat's four are
	// polled, so nothing above the input layer learns a mouse can steer. The
	// ids are structural and carry no $ID: the drag is an action's third
	// source, which the options dialog never shows.
	{
		static const char* p_ids[NUM_MOUSE_DRAG_VKS] =
			{"Mouse DragW", "Mouse DragE", "Mouse DragN", "Mouse DragS",
			 "Mouse DragB2", "Mouse DragB12"};
		static const char* p_names[NUM_MOUSE_DRAG_VKS] =
			{"Mouse drag left", "Mouse drag right", "Mouse drag up",
			 "Mouse drag down", "Mouse drag, right button",
			 "Mouse drag, both buttons"};
		for(int i = 0; i < NUM_MOUSE_DRAG_VKS; i++)
		{
			VirtualKey vk;
			vk.device = VK_DEVICE_MOUSE;
			vk.key = i;
			vk.id = p_ids[i];
			vk.name = p_names[i];
			vk.niceName = p_names[i];
			vk.down = false;
			virtualKeys.push_back(vk);
		}
	}

	// open every joystick
	int n = SDL_NumJoysticks();
	int index = 0;
	for(int j = 0; j < n; j++)
	{
		SDL_Joystick* p_joystick = SDL_JoystickOpen(j);
		if(p_joystick)
		{
			// add every button as a VK
			int nk = SDL_JoystickNumButtons(p_joystick);
			for(int k = 0; k < nk; k++)
			{
				VirtualKey vk;
				std::ostringstream str;
				str << index + 1 << " B" << k + 1;
				vk.niceName = str.str();
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.device = index;
				vk.key = k;
				vk.down = false;
				virtualKeys.push_back(vk);
			}

			// add every axis as a VK
			int na = SDL_JoystickNumAxes(p_joystick);
			for(int a = 0; a < na; a++)
			{
				VirtualKey vk;

				std::ostringstream str;
				str << index + 1 << " A" << a + 1 << "-";
				vk.niceName = str.str();
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.device = index;
				vk.axis = a;
				vk.positive = false;
				virtualKeys.push_back(vk);

				str.str("");
				str << index + 1 << " A" << a + 1 << "+";
				vk.niceName = str.str();
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.device = index;
				vk.axis = a;
				vk.positive = true;
				virtualKeys.push_back(vk);
			}

			// add all hats with all directions as VKs
			int nh = SDL_JoystickNumHats(p_joystick);
			for(int h = 0; h < nh; ++h)
			{
				VirtualKey vk;

				std::ostringstream str;
				str << index + 1 << " H" << h + 1;
				vk.device = index;
				vk.hat = h;

				vk.niceName = str.str() + "N";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_UP;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "NE";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_RIGHTUP;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "E";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_RIGHT;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "SE";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_RIGHTDOWN;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "S";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_DOWN;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "SW";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_LEFTDOWN;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "W";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_LEFT;
				virtualKeys.push_back(vk);

				vk.niceName = str.str() + "NW";
				vk.name = "Joystick" + vk.niceName;
				vk.id = vk.name;
				vk.hatDir = SDL_HAT_LEFTUP;
				virtualKeys.push_back(vk);
			}

			joysticks.push_back(p_joystick);
			index++;
		}
	}

	resolveActionKeys();
	limitActionKeys();
	repairLostBindings();

	// Only now: getDesktopSize() needs SDL, and after the first
	// SDL_SetVideoMode, SDL_GetVideoInfo reports the window size rather than
	// the desktop size.
	if(windowedSize.x <= 0 || windowedSize.y <= 0) windowedSize = getDefaultWindowSize();
	// A window that no longer fits on the screen is cut back to size.
	const Vec2i desktop = getDesktopSize();
	if(windowedSize.x > desktop.x || windowedSize.y > desktop.y)
		windowedSize = getDefaultWindowSize();

	char videoDriver[256] = "";
	SDL_VideoDriverName(videoDriver, 256);
	printfLog("  Video driver: %s\n", videoDriver);

	// initialize OpenGL
	printfLog("* Initializing OpenGL ...\n");

	// Only a colour buffer: the game draws into its framebuffer object, which
	// needs neither depth nor stencil, and the window receives only the present.
	// SDL 1.2 cannot ask for a GL version; GLExtensions::init resolves what the
	// game needs from whatever context the driver gives, and stops where
	// something is missing.
	SDL_GL_SetAttribute(SDL_GL_BUFFER_SIZE, 32);
	SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#ifndef __EMSCRIPTEN__
	// Vsync: the loop draws a picture each time the screen can show one, and
	// a picture swapped in mid-refresh would tear. A driver set to override
	// the application keeps its own setting; the loop copes with either.
	SDL_GL_SetAttribute(SDL_GL_SWAP_CONTROL, vsync ? 1 : 0);
#endif

	// Load the icon. Without it the game goes on: the file is in data.zip,
	// and a missing or broken data.zip is better reported by whatever needs
	// it next than by a crash here, before anything useful is in the log.
	File* p_iconFile = windowIconFilename.empty() ? 0 : FileSystem::inst().openFile(windowIconFilename);
	SDL_Surface* p_iconSurface = p_iconFile ? IMG_Load_RW(p_iconFile->getRWOps(), 1) : 0;
	if(p_iconSurface)
	{
		SDL_Surface* p_surface = p_iconSurface;
		SDL_Surface* p_rgba = SDL_CreateRGBSurface(SDL_SWSURFACE, p_surface->w, p_surface->h, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
		SDL_SetAlpha(p_surface, 0, 0);
		SDL_BlitSurface(p_surface, 0, p_rgba, 0);
		SDL_FreeSurface(p_surface);

		// build the mask
		SDL_LockSurface(p_rgba);
		Uint8* p_mask = new Uint8[(p_rgba->w + 7) / 8 * p_rgba->h];
		uint cursor = 0;
		for(int y = 0; y < p_rgba->h; y++)
		{
			Uint8 byte = 0;
			for(int x = 0; x < p_rgba->w; x++)
			{
				// get the pixel colour
				uint rgba = reinterpret_cast<uint*>(p_rgba->pixels)[y * (p_rgba->pitch / 4) + x];

				// extract the alpha value
				rgba &= p_rgba->format->Amask;
				rgba >>= p_rgba->format->Ashift;

				// set the bit, or not
				byte <<= 1;
				if(rgba >= 127) byte |= 1;

				if(!((x + 1) % 8) || x == p_rgba->w - 1)
				{
					// write the finished byte
					p_mask[cursor++] = byte;
					byte = 0;
				}
			}
		}

		SDL_UnlockSurface(p_rgba);

		SDL_WM_SetIcon(p_rgba, p_mask);
		SDL_FreeSurface(p_rgba);
		delete[] p_mask;
	}

	// SDL's flags stay unchanged from here on - SDL_OPENGL | SDL_RESIZABLE, for
	// the whole life of the process. Only then does DIB_SetVideoMode hit its
	// fast path, and the GL context survives every resize.
	displaySize = windowedSize;
#ifdef _WIN32
	// SDL_Init made the window, still hidden, and SDL_SetVideoMode shows it:
	// our own window procedure goes in front before that, to paint it black
	// while OpenGL is not there yet.
	hookWindowProc();
#endif
	p_display = SDL_SetVideoMode(displaySize.x, displaySize.y, 32, SDL_OPENGL | SDL_RESIZABLE);
	if(!p_display)
	{
		graphicsError("The game could not open a window with OpenGL.",
					  "Das Spiel konnte kein Fenster mit OpenGL \xC3\xB6" "ffnen.", SDL_GetError());
	}
#ifdef __EMSCRIPTEN__
	// SDL returns a display here even where the browser gave it no WebGL, and
	// the first GL call would throw, which leaves the page black.
	if(!emscripten_webgl_get_current_context())
	{
		graphicsError("Blocks 5 draws with WebGL, which this browser does not have or has switched off.",
					  "Blocks 5 zeichnet mit WebGL, das dieser Browser nicht hat oder das in ihm abgeschaltet ist.");
	}
#endif

	// Back to where it last stood, black before the move and after it, which
	// can bring the window a new size.
	showBlack();
	restoreWindowPosition();
	showBlack();

#ifdef __EMSCRIPTEN__
	// The Fullscreen API wants a real gesture, so Alt+Return is taken at the
	// DOM. The first gesture of all and the pad's button are the page's own
	// business (pre.js, touch_controls.js).
	emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, 0, EM_TRUE,
									engineFullScreenHotkey);
#endif

	SDL_ShowCursor(0);

	// The swap interval the driver works by, -1 where it cannot say.
	int swapInterval = -1;
#ifdef _WIN32
	// SDL 1.2 passes SDL_GL_SWAP_CONTROL on only where WGL_EXT_swap_control
	// stands in GL_EXTENSIONS, and many drivers name it in the WGL extension
	// string alone, so the request never reached them. That shows in
	// fullscreen, a popup over the whole desktop, which Windows scans out
	// directly past the compositor: without the interval every swap tears.
	p_setSwapInterval = reinterpret_cast<SwapIntervalFunction>(wglGetProcAddress("wglSwapIntervalEXT"));
	p_getSwapInterval = reinterpret_cast<GetSwapIntervalFunction>(wglGetProcAddress("wglGetSwapIntervalEXT"));
	if(p_setSwapInterval) p_setSwapInterval(vsync ? 1 : 0);
	if(p_getSwapInterval) swapInterval = p_getSwapInterval();
#elif !defined(__EMSCRIPTEN__)
	if(SDL_GL_GetAttribute(SDL_GL_SWAP_CONTROL, &swapInterval) != 0) swapInterval = -1;
#endif

	const char* p_vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
	const char* p_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
	const char* p_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	int buffer, red, green, blue, alpha, depth, stencil, dbuffer;
	SDL_GL_GetAttribute(SDL_GL_BUFFER_SIZE, &buffer);
	SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &red);
	SDL_GL_GetAttribute(SDL_GL_GREEN_SIZE, &green);
	SDL_GL_GetAttribute(SDL_GL_BLUE_SIZE, &blue);
	SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &alpha);
	SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &depth);
	SDL_GL_GetAttribute(SDL_GL_STENCIL_SIZE, &stencil);
	SDL_GL_GetAttribute(SDL_GL_DOUBLEBUFFER, &dbuffer);

	printfLog("  ============================================================\n");
	printfLog("  Vendor:           %s\n", p_vendor);
	printfLog("  Renderer:         %s\n", p_renderer);
	printfLog("  Version:          %s\n", p_version);
	printfLog("  Resolution:       %dx%d\n", displaySize.x, displaySize.y);
	printfLog("  Bits per pixel:   %d (R=%d, G=%d, B=%d, A=%d)\n", buffer, red, green, blue, alpha);
	printfLog("  Depth bits:       %d\n", depth);
	printfLog("  Stencil bits:     %d\n", stencil);
	printfLog("  Double buffering: %s\n", dbuffer ? "On" : "Off");
#ifndef __EMSCRIPTEN__
	if(swapInterval < 0) printfLog("  Swap interval:    unknown\n");
	else printfLog("  Swap interval:    %d%s\n", swapInterval, swapInterval ? "" : " (no vsync)");
#endif
	printfLog("  SDL display:      Flags=%x, BPP=%d, Masks=(%x, %x, %x, %x)\n", p_display->flags, p_display->format->BitsPerPixel, p_display->format->Rmask, p_display->format->Gmask, p_display->format->Bmask, p_display->format->Amask);
	printfLog("  ============================================================\n");

	// All four end the program with a message where this machine cannot do
	// what the game is built on - see fatalerror.h.
	GLExtensions::init();
	Renderer::inst().init();
	createFrameBuffer();
	createUpscalerGL();

	// If the game starts in fullscreen, the style change comes now.
	if(fullScreen)
	{
		applyWindowStyle(true, getDesktopSize());
		showBlack();
	}
	printfLog("  Upscaling:        %s\n", p_wantedUpscaler->getName());

	// Only here: setupCursor() ends in updateCursorSize(), which measures the
	// rectangle presentFrame() fills - so the window must have its final size
	// and the filter must be the one that will draw.
	setupCursor();

	// create the textures for crossfading
	oldImageID = createFrameCopyTexture(true);
	newImageID = createFrameCopyTexture(true);

	// initialize OpenAL
	printfLog("* Initializing OpenAL ...\n");

	if(!openSound()) printfLog("  Going on without sound.\n");

	// OpenAL records only input devices, the microphone; a video needs the
	// output, so audiocapture.cpp takes it by loopback - opened for each
	// recording and closed after it, so that nothing records in between.
	p_audioCapture = new AudioCapture;
	if(p_audioCapture->prepare(48000))
	{
		printfLog("  Recording audio by loopback, for each video while it runs\n");
		printfLog("  ============================================================\n");
	}
	else
	{
		delete p_audioCapture;
		p_audioCapture = 0;
		// Every browser prints it, and WebBuild/test/harness.js expects its words.
		printfLog("+ WARNING: No loopback capture here. Captured videos will be without audio!\n");
	}

	printfLog("* Initializing GUI ...\n");
	if(!GUI::inst().init())
	{
		missingFileError("data.zip");
	}

	Renderer::inst().setBlend(BM_NORMAL);

	setLogicRate(20);

	p_stateToBeEntered = p_stateToGetFocus = p_stateToLoseFocus = 0;
	p_currentMusic = 0;
	currentMusicFilename = "";
	volumeChanged = false;

	FileSystem& fs = FileSystem::inst();
	const std::string timePlayedStr = fs.fileExists(fs.getAppHomeDirectory() + ".time_played") ? fs.readStringFromFile(fs.getAppHomeDirectory() + ".time_played") : "";
	if(!timePlayedStr.empty()) timePlayed = static_cast<uint>(atoi(timePlayedStr.c_str()));

	initialized = true;

	return true;
}

void Engine::exit()
{
	if(!initialized) return;

	// Window size, position and fullscreen state are to survive to the next
	// start, even if the player never opened the options dialog.
	rememberWindowPlacement();
	saveConfig();

	if(p_videoRecorder)
	{
		// stop the recording
		delete p_videoRecorder;
		p_videoRecorder = 0;
	}

	// Leave every game state, now and not at a next tick that never comes:
	// setGameState() only queues the change, and an onLeave() that never ran
	// would leave behind what it gives up - the menu's open file dialog, for
	// one, which under Linux is a program of its own and outlived the game.
	setGameState("");
	processGameStateChanges();

	// shut down the GUI
	printfLog("* Shutting down GUI ...\n");
	GUI::inst().exit();

#ifdef _WIN32
	// Our own window procedure back out before SDL tears the window down.
	unhookWindowProc();
#endif

	// release the framebuffer while the GL context still stands
	destroyUpscalerGL();
	destroyFrameBuffer();

	// delete the crossfade and the textures - before the managers go, since a
	// crossfade may hold a resource of theirs (CF_Rewind's OSD picture)
	crossfade(0, 0.0f);
	Renderer::inst().deleteTexture(oldImageID);
	Renderer::inst().deleteTexture(newImageID);

	// shut down the managers
	printfLog("* Shutting down resource managers ...\n");
	Manager<TileSet>::inst().exit();
	Manager<Font>::inst().exit();
	Manager<Texture>::inst().exit();
	// After the pictures, or every one of them would give its rectangle back
	// to an atlas whose pages were already deleted.
	TextureAtlas::inst().exit();
	Manager<Sound>::inst().exit();
	Manager<StreamedSound>::inst().exit();

	// shut down OpenAL
	printfLog("* Shutting down OpenAL ...\n");
	closeSound();
	delete p_audioCapture;
	p_audioCapture = 0;

	// close the joysticks
	for(std::vector<SDL_Joystick*>::const_iterator it = joysticks.begin();
		it != joysticks.end();
		++it)
	{
		SDL_JoystickClose(*it);
	}

	joysticks.clear();

	// shut down SDL
	printfLog("* Shutting down SDL ...\n");
	SDL_FreeCursor(p_cursor1x);
	SDL_FreeCursor(p_cursor2x);
	p_cursor1x = p_cursor2x = 0;
	SDL_Quit();

	// delete the actions
	for(size_t i = 0; i < actionsVector.size(); i++) delete actionsVector[i];
	actionsVector.clear();
	actions.clear();

	saveTimePlayed();

	initialized = false;
}

// #define RECORD
// #define PROFILE_VIDEO_CAPTURE

#ifdef __EMSCRIPTEN__
// In the browser emscripten_set_main_loop_arg calls one pass per frame,
// letting the page draw in between - which puts the loop state here.
namespace
{
	bool   done = false;
	Uint32 timeToProcess = 0;
	uint   timeProcessed = 1;
#ifdef RECORD
	uint   firstEventRecorded = ~0u;
#endif
}

static void emMainLoopIteration(void* p_engine);
#endif

#ifndef __EMSCRIPTEN__
// The shortest pass natively, in ms, where vsync does not pace the loop: 250
// a second, above any screen's refresh, so that it never holds back a pass a
// 240 Hz screen would show.
static const uint MIN_PASS_MS = 4;
#endif

void Engine::handleAppFocus(bool gained)
{
	if(gained == appActive) return;
	appActive = gained;

	// The effective volumes just changed; the sounds re-read them next tick.
	volumeChanged = true;

	if(gained)
	{
		GameState* p_gs = getGameState();
		if(p_gs) p_gs->onAppGetFocus();
		return;
	}

	// Nothing promises a release for what was held as the focus went: SDL 1.2
	// posts button-ups only on minimizing, and the drag recogniser reads the
	// buttons every tick, so a button let go of in another window would still
	// steer on the way back. Held keys are forgotten too, so the next key-down
	// is a press. updateMouseDrag() ends the drag on its next tick. What is
	// still queued goes in first, or a press played out after this would
	// hold its key for good.
	drainInput();
	for(int i = 0; i < NUM_KEY_SLOTS; i++)
	{
		keyHeld[i] = false;
		buttonData[i] &= ~1;
	}

	GameState* p_gs = getGameState();
	if(p_gs) p_gs->onAppLoseFocus();

	// stop the video recording if one is running
	if(p_videoRecorder)
	{
		delete p_videoRecorder;
		p_videoRecorder = 0;
	}
}

namespace
{
	// A query and no state, so it stands outside a bracket.
	void reportGLError()
	{
		const uint err = glGetError();
		if(err != GL_NO_ERROR)
		{
			printfLog("+ An OpenGL error occured (Error: %d).\n", err);
		}
	}
}

void Engine::mainLoop()
{
#ifndef __EMSCRIPTEN__
	bool done = false;
	Uint32 timeToProcess = 0;
	uint timeProcessed = 1;
#ifdef RECORD
	// Only the demo recorder needs this. In the browser it lives in the
	// namespace above, because the loop saves nothing across a frame.
	uint firstEventRecorded = ~0u;
#endif
#endif

	// query the cursor position
	SDL_GetMouseState(&cursorPosition.x, &cursorPosition.y);

	processGameStateChanges();

#ifdef RECORD
	FILE* p_out = fopen("keyboard.dat", "wb");
#endif

#ifdef __EMSCRIPTEN__
	emscripten_set_main_loop_arg(emMainLoopIteration, this, 0, 1);
}

void Engine::mainLoopIteration()
{
	// The whole pass is left out, the logic clock with it: the next one
	// catches up on the time.
	if(frameCapSkips()) return;

	// do/while(0), which keeps continue and break in the body meaning "end this
	// frame".
	do
	{
#else
	do
	{
#endif
		Uint32 start = SDL_GetTicks();

		// What this turn costs, in ms. RENDER and PRESENT time the issuing of
		// the draw calls; the GPU is paid for wherever the pipeline next
		// catches up, natively the flush inside the swap, hence SWAP of its
		// own. In the browser the page composites after this returns, so
		// nothing here sees the GPU. See framestats.h.
		const uint64 frameBegin = getExactTimeUS();
		float phases[FrameStats::FS_NUM_PHASES];
		for(int i = 0; i < FrameStats::FS_NUM_PHASES; i++) phases[i] = 0.0f;

		// The renderer's own draw counter, which every build has, unlike the
		// link-time count of a test-hooks build. It is cumulative and reset
		// from outside, so this turn's share is the difference across it.
		const uint drawsAtStart = Renderer::inst().stats().draws;

#ifdef __EMSCRIPTEN__
		// SDL 1.2 makes no SDL_VIDEORESIZE out of a change of canvas size;
		// looking once per frame catches both the window and the API.
		{
			int canvasWidth = 0, canvasHeight = 0;
			emscripten_get_canvas_element_size("#canvas", &canvasWidth, &canvasHeight);
			if(canvasWidth > 0 && canvasHeight > 0 &&
			   (canvasWidth != displaySize.x || canvasHeight != displaySize.y))
				handleResize(canvasWidth, canvasHeight);
		}
#endif

		updateFrameCap();

		// has an OpenGL error occurred?
		reportGLError();

		// Without a context the question itself is an error.
		uint err = hasSound() ? alGetError() : AL_NO_ERROR;
		if(err != AL_NO_ERROR)
		{
			printfLog("+ An OpenAL error occured (Error: %d).\n", err);
		}


		// process the SDL events
		SDL_Event event;
		while(SDL_PollEvent(&event))
		{
			switch(event.type)
			{
			case SDL_ACTIVEEVENT:
				if(event.active.state & SDL_APPACTIVE || event.active.state & SDL_APPINPUTFOCUS)
					handleAppFocus(event.active.gain != 0);
				break;
#ifdef __EMSCRIPTEN__
			// Emscripten's SDL reports focus and visibility as
			// SDL_WINDOWEVENT, an SDL 2 shape, and never sends
			// SDL_ACTIVEEVENT; without this the browser build never halts.
			case SDL_WINDOWEVENT:
				switch(event.window.event)
				{
				case SDL_WINDOWEVENT_FOCUS_GAINED:
				case SDL_WINDOWEVENT_SHOWN:
					handleAppFocus(true);
					break;
				case SDL_WINDOWEVENT_FOCUS_LOST:
				case SDL_WINDOWEVENT_HIDDEN:
					handleAppFocus(false);
					break;
				default:
					break;
				}
				break;
#endif
			// Key and mouse events wait in a queue of the engine's own, each
			// with when it happened, for the tick that stands for that moment
			// (replayInput). Natively the event filter hands them over as SDL
			// makes them, and they come this way only if SDL had them before
			// the filter went in (InputTime). In the browser, whose SDL has no
			// filter, every one does.
			case SDL_KEYDOWN:
			case SDL_KEYUP:
			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP:
			case SDL_MOUSEMOTION:
				queueInput(event, InputTime::ofPolled());
				break;
#ifdef __EMSCRIPTEN__
			case SDL_FINGERDOWN:
				// Queued right behind the SDL_MOUSEBUTTONDOWN Emscripten's SDL
				// makes of the same touch, by one handler, so that press is
				// still waiting in the queue and takes the mark. SDL queues one
				// with every mouse press as well, ahead of it, from the device
				// SDL_TOUCH_MOUSEID, which is no finger. The cast is what makes
				// that comparison hold: the JavaScript side writes the id as -1
				// into a 64-bit field, which is not the Uint32
				// SDL_TOUCH_MOUSEID until it is cut to 32 bits.
				if(static_cast<Uint32>(event.tfinger.touchId) != SDL_TOUCH_MOUSEID)
				{
					logFingerPress();
					TimedInput* p_press = lastQueuedLeftButton(SDL_MOUSEBUTTONDOWN);
					if(p_press) p_press->finger = true;
					else fingerPress = true;
				}
				break;
			case SDL_FINGERUP:
				// Queued right behind the SDL_MOUSEBUTTONUP SDL makes of the
				// same lift, by one handler. Of a touch the browser cancelled -
				// the system took it - that release is none: the button is up
				// with no release, as after a lost focus, and the GUI lets go
				// of what the touch held without the click, the selection or
				// the glide a lift would bring (GUI::dropGesture).
				if(static_cast<Uint32>(event.tfinger.touchId) == CANCELLED_TOUCH)
				{
					TimedInput* p_release = lastQueuedLeftButton(SDL_MOUSEBUTTONUP);
					if(p_release) p_release->cancelled = true;
					else buttonData[SDL_BUTTON_LEFT] &= ~4;
				}
				break;
#endif
			case SDL_VIDEORESIZE:
				// Comes from dragging the window border as well as from the
				// style change in applyWindowStyle(): one path for both.
				handleResize(event.resize.w, event.resize.h);
				break;
			case SDL_QUIT:
				if(beginTurnOff()) break;
#ifdef __EMSCRIPTEN__
				// In the browser a program cannot close itself; the blue
				// screen halts the main loop as well.
				WebBlueScreen::show();
#else
				done = true;
#endif
				break;
			}
		}
		InputTime::pumped();

		if(turningOff)
		{
			// The tube shows the last frame going dark, and the game stands
			// still behind it: no tick, so nothing pressed in the meantime
			// acts, and no render, so the picture that collapses is the one
			// the player quit from.
			drainInput();
			if(getTurnOffProgress() >= 1.0f)
			{
#ifdef __EMSCRIPTEN__
				WebBlueScreen::show();
#else
				done = true;
#endif
				continue;
			}
			showLastFrame();
			updateSounds();
#ifndef __EMSCRIPTEN__
			// As at the end of a pass that ticks: only where vsync does not
			// pace the loop, or a fast screen would miss refreshes.
			const uint passTime = SDL_GetTicks() - start;
			if(passTime < MIN_PASS_MS) SDL_Delay(MIN_PASS_MS - passTime);
#endif
			lastFrameBegin = 0;
			continue;
		}

#ifdef __EMSCRIPTEN__
		// The time since the last pass began goes in before this one's ticks,
		// so that the picture stands where the clock does. Natively a pass
		// ends where the next begins and adds its own time at the end; here
		// the wait for the next animation frame lies between the two. Taken
		// on every pass, so that the time the game stands still is left out.
		static Uint32 lastPassStart = 0;
		const Uint32 sinceLastPass = lastPassStart ? start - lastPassStart : 0;
		lastPassStart = start;
#endif

		if(!appActive)
		{
			// No tick will come for a while, so the input goes in as it
			// stands, for the first tick after the focus comes back - the
			// click that brings it back among it.
			drainInput();

			// Do not compute, do not draw - but keep presenting. A window
			// that puts nothing up any more shows whatever Windows last had
			// of it, and that can be seconds old.
			showLastFrame();

			updateSounds();
#ifndef __EMSCRIPTEN__
			// Not in the browser, where requestAnimationFrame sets the pace
			// and SDL_Delay is a busy-wait on the main thread.
			SDL_Delay(50);
#endif
			// Or the first frame after the return would report the whole
			// inactive stretch as its interval.
			lastFrameBegin = 0;
			continue;
		}

#ifdef __EMSCRIPTEN__
		timeToProcess = min<uint>(250, timeToProcess + sinceLastPass);
#endif

		// move
		timeProcessed = 0;
		const uint64 updateBegin = getExactTimeUS();
		// The ticks this pass runs stand for moments a tick apart, the last
		// of them now, and each is handed the input up to its own: the ticks
		// a slow frame catches up on see the keys and the mouse as they were
		// when each was due, not all as they stand at the end of the frame.
		const Uint32 inputNow = SDL_GetTicks();
		uint ticksAhead = timeToProcess / logicRate;

		// Where now lies on the logic clock: the last tick's time and what has
		// gathered since. The recording places its frames by it.
		logicMinusTicks = static_cast<int>(time + timeToProcess) - static_cast<int>(start);
#ifdef BLOCKS5_TEST_HOOKS
		if(TestHooks::lockstep()) ticksAhead = min<uint>(ticksAhead, 1);
#endif
		while(timeToProcess >= logicRate)
		{
#ifdef BLOCKS5_TEST_HOOKS
			// Asked before the tick, so the clock stops on exactly the tick
			// asked for. A frozen clock still answers the harness, or it could
			// neither take its picture nor quit, but nothing else of the tick
			// runs and every frame from here on is the same one. The input
			// goes in as it comes, for the tick the next freeze lets through.
			TestHooks::checkFreeze(sceneTick, p_crossfade ? static_cast<int>(crossfadeTime * 1000.0f) : -1);
			if(TestHooks::frozen())
			{
#ifndef __EMSCRIPTEN__
				TestHooks::pollRequests();
#endif
				drainInput();
				timeToProcess = 0;
				break;
			}
#endif
			// Never before the tick ahead of it: the backlog is counted from
			// where a pass begins and the input from where it stands now, and
			// a long render one pass and a short one the next set the two
			// apart.
			// Before the input: a video frame shows the picture as the last
			// tick left it, and the tick about to run moves everything on.
			if(p_videoRecorder) recordFramesBefore(time + logicRate);

			if(ticksAhead > 0) ticksAhead--;
			Uint32 due = inputNow - ticksAhead * logicRate;
			if(static_cast<Sint32>(due - inputTime) < 0) due = inputTime;
			inputTime = due;
			replayInput(due);

#ifdef RECORD
			// Home starts the recording over. Asked here, after the tick's input
			// has been played out: before it, no key has been pressed yet.
			if(wasKeyPressed(SDLK_HOME))
			{
				fclose(p_out);
				p_out = fopen("keyboard.dat", "wb");
				firstEventRecorded = ~0;
			}
#endif

			update();

#ifdef RECORD
			bool output = false;
			for(int i = 0; i < NUM_KEY_SLOTS; i++)
			{
				if(keyData[i])
				{
					output = true;
					break;
				}
			}

			if(output)
			{
				if(firstEventRecorded == ~0) firstEventRecorded = time;
				uint t = time - firstEventRecorded;
				fwrite(&t, 4, 1, p_out);
			}
#endif

			// reset the keyboard and mouse data
			for(int i = 0; i < NUM_KEY_SLOTS; i++)
			{
#ifdef RECORD
				if(output && keyData[i])
				{
					fwrite(&i, 4, 1, p_out);
					fwrite(&keyData[i], 4, 1, p_out);
				}
#endif

				keyData[i] &= ~(2 | 4);
				buttonData[i] &= ~(2 | 4);
			}
			fingerPress = false;
			penPress = false;

			while(!keyEventQueue.empty()) keyEventQueue.pop();

			// reset the action data
			clearActionEdges();

#ifdef RECORD
			if(output)
			{
				uint end = ~0;
				fwrite(&end, 4, 1, p_out);
			}
#endif

			timeToProcess -= logicRate;
			timeProcessed += logicRate;
			time += logicRate;

#ifdef BLOCKS5_TEST_HOOKS
			// One tick per rendered frame while the harness asks for it, so
			// that a screen drawing its last frame into the next (the
			// credits) sees the same frames however many a machine drops.
			// The backlog is thrown away, not caught up.
			if(TestHooks::lockstep()) { timeToProcess = 0; break; }
#endif
		}

		phases[FrameStats::FS_UPDATE] = 0.001f * static_cast<float>(getExactTimeUS() - updateBegin);

		// The transition's old picture before anything draws over it: the
		// framebuffer object still holds the last frame put up.
		captureOldImage();

		if(timeProcessed)
		{
			// update the crossfade
			if(crossfadeTime >= 0.0f)
			{
				crossfadeTime += 0.001f * timeProcessed;
				if(crossfadeTime > crossfadeDuration)
				{
					// The crossfade is over!
					crossfadeTime = -1.0f;
					crossfadeDuration = 0.0f;
					delete p_crossfade;
					p_crossfade = 0;
				}
			}
			else if(crossfadeTime == -0.5f) crossfadeTime = -0.25f;
			else if(crossfadeTime == -0.25f) crossfadeTime = 0.0f;
		}

		// Drawn after the ticks of this pass and not before them, so that what
		// a tick changed is on the screen at the next refresh; and drawn every
		// pass, not only after a tick, each time a little further past it
		// (getTickFraction), so that what moves moves on at the screen's own
		// rate. A harness in lockstep, or frozen, gets the frames it always got:
		// one per tick, at the tick.
		bool frameRendered = false;
		bool everyPass = true;
#ifdef BLOCKS5_TEST_HOOKS
		// The harness photographs a frame rendered after the clock stopped,
		// with the engine's clock pinned to zero for that one render: the
		// caret, the editor's marching ants and the contamination pulse read
		// getTime(), which counts from startup and so stands wherever the
		// harness's timing left it.
		const bool frozenFrame = TestHooks::frozenFrameDue();
		if(TestHooks::lockstep() || TestHooks::frozen()) everyPass = false;
#else
		const bool frozenFrame = false;
#endif
		// Nothing before the first tick: the game state has not run yet.
		if(appActive && (timeProcessed || frozenFrame || (everyPass && time > 0)))
		{
			const uint64 renderBegin = getExactTimeUS();
			float fraction = 0.0f;
			if(everyPass && !frozenFrame)
			{
				// What has gathered towards the next tick, as of this pass's
				// start: always less than a tick, or the loop above would
				// have run it.
				fraction = static_cast<float>(timeToProcess) / static_cast<float>(logicRate);
			}
#ifdef BLOCKS5_TEST_HOOKS
			const uint realTime = time;
			if(frozenFrame) time = 0;
#endif
			renderFrame(fraction, !everyPass);
#ifdef BLOCKS5_TEST_HOOKS
			if(frozenFrame) time = realTime;
#endif
			// -framedelay, inside the render phase so that the overlay's r:
			// shows it. Natively a sleep, behind which the input piles up in
			// the system's queue as it does behind any slow frame. The
			// browser's SDL_Delay busy-waits too, but warns of an endless loop.
			if(frameDelay > 0)
			{
#ifdef __EMSCRIPTEN__
				const uint64 until = getExactTimeUS() + 1000 * static_cast<uint64>(frameDelay);
				while(getExactTimeUS() < until) {}
#else
				SDL_Delay(frameDelay);
#endif
			}
			phases[FrameStats::FS_RENDER] = 0.001f * static_cast<float>(getExactTimeUS() - renderBegin);
			frameRendered = true;
		}

		if(frameRendered)
		{
			drawOverlays();

			// Before presenting, so the screenshot captures the clean 640x480
			// frame and not the scaled version with its black bars.
			if(doScreenshot)
			{
				doScreenshot = false;
				// The sound confirms the picture; with no picture it
				// confirms nothing.
				if(screenshot()) playSound("screenshot.ogg");
			}
#if defined(BLOCKS5_TEST_HOOKS) && !defined(__EMSCRIPTEN__)
			TestHooks::checkWatchedRows();
#endif

			// put the framebuffer on the screen
			const uint64 presentBegin = getExactTimeUS();
			unbindFrameBuffer();
			presentFrame();
			const uint64 swapBegin = getExactTimeUS();
			phases[FrameStats::FS_PRESENT] = 0.001f * static_cast<float>(swapBegin - presentBegin);

			// show the rendered frame
			SDL_GL_SwapBuffers();
#ifndef __EMSCRIPTEN__
			// Waits for the picture to be up, the vertical blank under vsync.
			// Without it a driver may queue two or three frames ahead, and
			// each is a refresh more between a key and the screen; with it
			// the next pass starts as the picture goes up, so what its tick
			// changes is up at the following one. The browser composites
			// after the pass returns, and has nothing here to wait for.
			{
				Renderer::DirectGL direct;
				GLExtensions::finish();
			}
#endif
			phases[FrameStats::FS_SWAP] = 0.001f * static_cast<float>(getExactTimeUS() - swapBegin);
		}

#ifndef __EMSCRIPTEN__
		Uint32 end = SDL_GetTicks();
#endif

		// TOTAL ends before the SDL_Delay below: the work, not the wait.
		// INTERVAL, start to start, carries the wait.
		{
			const uint64 frameEnd = getExactTimeUS();
			phases[FrameStats::FS_TOTAL] = 0.001f * static_cast<float>(frameEnd - frameBegin);
			if(lastFrameBegin > 0)
				phases[FrameStats::FS_INTERVAL] = 0.001f * static_cast<float>(frameBegin - lastFrameBegin);
			// An iteration that rendered nothing records its zero, as its
			// timings do, or the percentile would answer another question. The
			// counter may have been reset since the capture (the test hook's
			// resetstats runs inside this iteration), and an unsigned
			// difference across that would read four billion.
			const uint drawsNow = Renderer::inst().stats().draws;
			phases[FrameStats::FS_DRAWS] =
				static_cast<float>(drawsNow >= drawsAtStart ? drawsNow - drawsAtStart : 0);
			lastFrameBegin = frameBegin;
			frameStats.addFrame(phases);
			if(frameRendered)
				noteFrameForCap(phases[FrameStats::FS_INTERVAL],
								phases[FrameStats::FS_TOTAL] - phases[FrameStats::FS_SWAP]);
		}

#ifndef __EMSCRIPTEN__
		// wait if there is still enough time
		uint dt = end - start;
		if(!everyPass)
		{
			// One pass a tick, as a harness in lockstep expects.
			if(timeToProcess + dt < logicRate)
			{
				SDL_Delay(logicRate - (timeToProcess + dt));
				end = SDL_GetTicks();
				dt = end - start;
			}
		}
		else if(dt < MIN_PASS_MS)
		{
			// Vsync paces the passes, the swap waiting for the screen. Where
			// it is off - a driver set to override it, or Xvfb - this keeps
			// the loop from spinning.
			SDL_Delay(MIN_PASS_MS - dt);
			end = SDL_GetTicks();
			dt = end - start;
		}

		timeToProcess += dt;
		timeToProcess = min<uint>(250, timeToProcess);
#endif

#ifdef __EMSCRIPTEN__
	} while(0);
}

static void emMainLoopIteration(void* p_engine)
{
	static_cast<Engine*>(p_engine)->mainLoopIteration();
}
#else
	} while(!done);

#ifdef RECORD
	fclose(p_out);
#endif
}
#endif

namespace
{
	// Height of one toast bar. The stack moves in exactly these steps, and a
	// toast slides in and out again by exactly this much.
	const int TOAST_HEIGHT = 35;

	// How long the slide in and the slide out take. Both are added to the hold
	// time and not counted against it.
	const uint TOAST_FADE = 100;

	// Hold times where showToast names none. An error stands longer, because
	// it has to be read and usually acted on as well.
	const float TOAST_SECONDS_OK    = 2.0f;
	const float TOAST_SECONDS_ERROR = 4.0f;
}

void Engine::showToast(ToastType type,
					   const std::string& text,
					   float duration,
					   bool suppressSound)
{
	if(duration <= 0.0f) duration = (type == TOAST_ERROR) ? TOAST_SECONDS_ERROR : TOAST_SECONDS_OK;
	const uint durationMS = static_cast<uint>(duration * 1000.0f);

	// The sound hangs off the click and not off the message: it comes even
	// when the same message already stands and merely stays longer.
	if(type == TOAST_ERROR && !suppressSound) playSound("teleport_failed.ogg", false, 0.0f, 100);

	// If the same message already stands, no second copy but the longer hold
	// time of the two. One that is already sliding out does not count.
	for(std::list<Toast>::iterator i = toasts.begin(); i != toasts.end(); ++i)
	{
		if(i->phase == 2 || i->type != type || i->text != text) continue;

		if(i->phase == 0)
		{
			// It is still sliding in, its hold time has not started yet.
			i->duration = max(i->duration, durationMS);
		}
		else
		{
			const uint left = i->duration > i->phaseTime ? i->duration - i->phaseTime : 0;
			if(durationMS > left) i->duration = i->phaseTime + durationMS;
		}

		return;
	}

	// A new toast comes in at the top and pushes the others down.
	Toast toast;
	toast.type = type;
	toast.text = text;
	toast.phase = 0;
	toast.phaseTime = 0;
	toast.duration = durationMS;
	toast.y = -static_cast<float>(TOAST_HEIGHT);
	toast.targetY = 0.0f;
	toasts.push_back(toast);

	reflowToasts();
}

void Engine::endToast(const std::string& text)
{
	// Its hold time is over, and updateToasts() slides it out - one still
	// sliding in once it is there.
	for(std::list<Toast>::iterator i = toasts.begin(); i != toasts.end(); ++i)
		if(i->text == text) i->duration = 0;
}

std::vector<std::string> Engine::getToastTexts() const
{
	std::vector<std::string> texts;
	for(std::list<Toast>::const_reverse_iterator i = toasts.rbegin(); i != toasts.rend(); ++i)
		if(i->phase != 2) texts.push_back(i->text);
	return texts;
}

void Engine::reflowToasts()
{
	// Back to front: the newest toast gets the topmost slot. One that is
	// sliding out keeps its target one slot above.
	int slot = 0;
	for(std::list<Toast>::reverse_iterator i = toasts.rbegin(); i != toasts.rend(); ++i)
	{
		if(i->phase == 2) continue;
		i->targetY = static_cast<float>(slot * TOAST_HEIGHT);
		slot++;
	}
}

void Engine::updateToasts()
{
	if(toasts.empty()) return;

	// A toast gets this far in one tick: one bar height in the time of a fade.
	// A change of slot therefore takes as long as the slide in.
	const float step = static_cast<float>(TOAST_HEIGHT) * logicRate / TOAST_FADE;

	bool slotsFreed = false;

	for(std::list<Toast>::iterator i = toasts.begin(); i != toasts.end(); )
	{
		i->phaseTime += logicRate;

		if(i->phase == 0)
		{
			if(i->phaseTime >= TOAST_FADE)
			{
				i->phase = 1;
				i->phaseTime = 0;
			}
		}
		else if(i->phase == 1)
		{
			if(i->phaseTime >= i->duration)
			{
				// Out: one slot upward, hence either off the screen or behind
				// the toast above.
				i->phase = 2;
				i->phaseTime = 0;
				i->targetY -= TOAST_HEIGHT;
				slotsFreed = true;
			}
		}
		else if(i->phaseTime >= TOAST_FADE)
		{
			i = toasts.erase(i);
			continue;
		}

		if(i->y < i->targetY) i->y = min(i->y + step, i->targetY);
		else if(i->y > i->targetY) i->y = max(i->y - step, i->targetY);

		++i;
	}

	if(slotsFreed) reflowToasts();
}

void Engine::renderToasts()
{
	if(toasts.empty()) return;

	Font* p_font = GUI::inst().getFont();

	Renderer& renderer = Renderer::inst();
	renderer.setBlend(BM_NORMAL);

	// Oldest first: the newer ones then lie on top, and a toast sliding out
	// disappears behind its younger neighbour.
	for(std::list<Toast>::const_iterator i = toasts.begin(); i != toasts.end(); ++i)
	{
		// Fading in and out goes together with the movement: the bar is not
		// fully opaque, and a sudden disappearance would show.
		float alpha = 1.0f;
		if(i->phase == 0) alpha = static_cast<float>(i->phaseTime) / TOAST_FADE;
		else if(i->phase == 2) alpha = 1.0f - static_cast<float>(i->phaseTime) / TOAST_FADE;
		alpha = clamp(alpha, 0.0f, 1.0f);

		const Vec3f color = i->type == TOAST_ERROR ? Vec3f(0.5f, 0.0f, 0.0f) : Vec3f(0.0f, 0.5f, 0.0f);

		renderer.push();
		renderer.translate(0.0f, floorf(i->y + 0.5f));

		const Vec2f corners[4] = {Vec2f(0.0f, 0.0f), Vec2f(640.0f, 0.0f), Vec2f(640.0f, TOAST_HEIGHT), Vec2f(0.0f, TOAST_HEIGHT)};
		const Vec4f top(color.r, color.g, color.b, 0.75f * alpha);
		const Vec4f bottom(color.r, color.g, color.b, 0.9f * alpha);
		const Vec4f colors[4] = {top, top, bottom, bottom};
		renderer.quad(corners, colors);
		renderer.hairline(Vec2f(0.0f, TOAST_HEIGHT), Vec2f(640.0f, TOAST_HEIGHT), Vec4f(0.0f, 0.0f, 0.0f, 0.9f * alpha));

		if(p_font) p_font->renderText(localizeString(i->text), Vec2i(10, 9), Vec4f(1.0f, 1.0f, 1.0f, alpha));

		renderer.pop();
	}
}

// #define PROFILE_ENGINE_RENDER

#ifdef BLOCKS5_TEST_HOOKS
// What B5_SEED asks for, or 0 for "leave the generator alone". Asked once:
// getenv is not free and this sits at the top of two per-tick functions.
static uint testSeed()
{
	static uint seed = 0;
	static bool asked = false;
	if(!asked)
	{
		asked = true;
		const char* p_seed = ::getenv("B5_SEED");
		if(p_seed && *p_seed) seed = static_cast<uint>(atoi(p_seed));
	}
	return seed;
}

// The load's own stream, clear of the two the tick uses. Those are
// 2 * sceneTick and 2 * sceneTick + 1, and a level's clock is an int counting
// milliseconds, so nothing a run reaches comes near this.
const uint LOAD_STREAM = 0x40000000;
#endif

// Declared without a guard so that Level::load can call it without one:
// BLOCKS5_TEST_HOOKS reaches engine.cpp and testhooks.cpp and not level.cpp,
// and in a normal build this is an empty function the loader calls once.
void Engine::seedForLoad()
{
#ifdef BLOCKS5_TEST_HOOKS
	// A level's objects draw from the generator in their constructors (a
	// Diamond's animation phase), and a load happens between ticks, where
	// neither per-tick stream reaches: those draws would continue a sequence
	// as long as the frames the machine managed on the way to the load.
	if(testSeed()) seedRandom(testSeed() * 2 + LOAD_STREAM);
#endif
}

void Engine::render()
{
#ifdef PROFILE_ENGINE_RENDER
	BEGIN_PROFILE(engineRender)
#endif

#ifdef BLOCKS5_TEST_HOOKS
	// One random stream per rendered frame, keyed on sceneTick alone: nothing
	// in the render path should draw (objects.md), and should a draw slip in,
	// a slow machine renders fewer frames than it runs ticks, so the picture
	// at a tick would depend on the frames dropped on the way. The odd half
	// of the pair; update() takes the even one. sceneTick and not getTime(),
	// which counts from startup where a scene's clock starts at zero with the
	// scene.
	if(testSeed()) seedRandom(testSeed() * 2 + sceneTick * 2 + 1);
#endif

	// Does the cursor still match the picture's scale? Asked every frame:
	// window size, fullscreen, filter and canvas all move the answer, and
	// asking is one computePresentRect() and a division.
	updateCursorSize();

#ifdef BLOCKS5_TEST_HOOKS
	// Every draw call between here and the end of this function, so that the
	// present's own quad and showLastFrame() stay out of the count.
	const uint drawsBefore = TestHooks::drawCalls;
#endif

	Renderer& renderer = Renderer::inst();
	renderer.frameBegin(screenSize);

	// The GUI's picture first, before anything is drawn into the frame: it has a
	// target of its own.
	GUI::inst().render();

#ifdef BLOCKS5_TEST_HOOKS
	// Loud wherever the game state leaves a hole: the last frame would show
	// there, which on most frames nobody would notice.
	renderer.clear(Vec4f(1.0f, 0.0f, 1.0f, 1.0f));
#elif defined(__EMSCRIPTEN__)
	// Free on a phone, whose GPU would otherwise load the last picture back into
	// its tiles.
	renderer.clear(Vec4f(0.0f, 0.0f, 0.0f, 1.0f));
#endif

	// Render the game, over all of the frame, which still holds the last picture.
	GameState* p_gs = getGameState();
	if(p_gs) p_gs->onRender();

	// display the GUI
	GUI::inst().display();

	// Toasts last: they sit over the GUI and over the editors' panes.
	renderToasts();

	renderer.frameEnd();

#ifdef BLOCKS5_TEST_HOOKS
	renderDraws += TestHooks::drawCalls - drawsBefore;
	renderedFrames++;
#endif

#ifdef PROFILE_ENGINE_RENDER
	END_PROFILE(engineRender)
#endif
}

// #define PROFILE_ENGINE_UPDATE

void Engine::update()
{
#ifdef PROFILE_ENGINE_UPDATE
	BEGIN_PROFILE(engineUpdate)
#endif

	if(ticksToCrash && !--ticksToCrash)
	{
#ifdef __EMSCRIPTEN__
		// Address zero is memory like any other there.
		__builtin_trap();
#else
		int* volatile p_nowhere = 0;
		*p_nowhere = 1;
#endif
	}

#ifdef BLOCKS5_TEST_HOOKS
	// The even half of render()'s pair - see there.
	if(testSeed()) seedRandom(testSeed() * 2 + sceneTick * 2);
#endif

#if defined(BLOCKS5_TEST_HOOKS) && !defined(__EMSCRIPTEN__)
	// Test build only. In the browser JavaScript calls the dump itself;
	// natively there is no such channel - see testhooks.cpp.
	TestHooks::pollRequests();
#endif

	// Nothing needs a texture's decoded pixels after the tick it was loaded in:
	// the callers that do ask to keep them (the tile set, and the level for its
	// sprites and its background) ask before this runs.
	Texture::freeUnkeptPixels();

	// The atlas closes its holes here, where the renderer holds nothing, so
	// the page-to-page copies land where they should - not as each picture is
	// given back, since a skin change gives back twelve and asks for twelve.
	TextureAtlas::inst().repackIfWorthwhile();

	// The on-screen pad labels its buttons with translated key names, so it
	// has to follow the language. Asked here rather than pushed from every
	// place that assigns the language, which are several and would grow.
	publishLanguage();

	// update the virtual keys and actions
	updateVKs();

	// While a dialog is waiting for a key, this tick belongs to the key alone:
	// no actions and nothing for the GUI, where the cancelling Escape would go
	// on to close the dialog. The tick in which the key is found still counts.
	// Only what this tick played out goes. flushInput() would drop what the
	// later ticks of a slow frame have yet to play out, a quick tap among it.
	const bool grabbing = grabbingKey;
	if(grabbing)
	{
		updateKeyGrab();
		spendInput();
	}
	else
	{
		// A fresh key press is the game state's to take before anything else
		// sees it: any key after a pause only ends the pause, and Return,
		// Escape or Space with a hint note open only puts the note away
		// (GS_Game::takeKeyPress). Taken, it is spent - no action fires from
		// that key and the GUI never hears of it, so the key that resumes takes
		// no step and the Escape that puts the note away opens no menu. A
		// click is the GUI's, which knows whether it landed on the field or on
		// a widget (GameGUI::onMouseDown).
		GameState* p_gs = getGameState();
		const bool spent = p_gs && wasGameKeyPressed() && p_gs->takeKeyPress();
		updateActions(spent);
		if(spent) spendKeyPresses();
	}

	if(wasActionPressed("$A_CAPTURE_SCREENSHOT")) doScreenshot = true;

	// Ctrl+Shift+F9 writes the atlas pages out, under -perf only: a developer
	// key, so no action, which the options dialog would list as rebindable. A
	// function key because pre.js hands F1 to F24 to the game where any
	// Ctrl+Shift+letter is some browser's shortcut; F9 because the actions
	// take F1, F5, F10, F11 and F12, Alt+F4 quits, Ctrl+Shift+F2 to F4 are the
	// menu's and Ctrl+Shift+F7 unlocks a campaign. F9 is read as an edge and
	// the modifiers as a level, or a held key would write pages fifty times a
	// second.
	if(performanceShown && wasKeyPressed(SDLK_F9) &&
	   (isKeyHeld(SDLK_LCTRL) || isKeyHeld(SDLK_RCTRL)) &&
	   (isKeyHeld(SDLK_LSHIFT) || isKeyHeld(SDLK_RSHIFT)))
		writeAtlasPages();

	if(wasActionPressed("$A_TOGGLE_MUTE"))
	{
		muted = !muted;
		volumeChanged = true;
	}

	if(wasActionPressed("$A_TOGGLE_CAPTURE_VIDEO"))
	{
		if(p_videoRecorder)
		{
			// stop the recording
			delete p_videoRecorder;
			p_videoRecorder = 0;
		}
		else
		{
			char videoDateTime[256];
			const time_t t = ::time(0);
			strftime(videoDateTime, 256, "%Y-%m-%d@%H-%M-%S", localtime(&t));
			const std::string filename(FileSystem::inst().getAppHomeDirectory() + "videos/" + videoDateTime + ".mp4");

			// start the recording
			p_videoRecorder = new VideoRecorder(filename, screenSize, screenSize, 2840000, p_audioCapture ? 160000 : 0, 30);
			if(p_videoRecorder->getError())
			{
				delete p_videoRecorder;
				p_videoRecorder = 0;
			}
			else
			{
				recordingStartTime = getExactTimeMS();
				recordingStartTicks = SDL_GetTicks();
				nextRecordedFrame = 0;
			}
		}
	}

#ifdef STRESS_TEST
	static int stressTicks = 0;
	if(!(stressTicks % 40))
	{
		const char* s[] = {"GS_LevelEditor", "GS_SelectLevel", "GS_CampaignEditor"};
		pushGameState(s[randomInt() % 3]);
	}
	else if(!((stressTicks + 20) % 40)) popGameState();
	stressTicks++;
#endif

	// update the GUI
	GUI::inst().update();

	processGameStateChanges();

	// update the game
	GameState* p_gs = getGameState();
	if(p_gs) p_gs->onUpdate();

	processGameStateChanges();

#ifdef __EMSCRIPTEN__
	updateFullScreenHint();
#endif
	updateToasts();

	updateSounds();

	++timePlayed;

	// Written down every 30 seconds. In the browser it is the only chance,
	// because emscripten_set_main_loop_arg never returns and exit() never runs.
	if(!(timePlayed % 1500)) saveTimePlayed();

#ifdef PROFILE_ENGINE_UPDATE
	END_PROFILE(engineUpdate)
#endif
}

// Separate, because the browser has to write it as it goes rather than on
// quit - exit() never gets there.
void Engine::saveTimePlayed()
{
	std::ostringstream timePlayedStr;
	timePlayedStr << timePlayed;
	FileSystem::inst().writeStringToFile(timePlayedStr.str(),
										 FileSystem::inst().getAppHomeDirectory() + ".time_played");
}

void Engine::updateSounds()
{
	followOutput();

	// update the sounds
	const std::unordered_multimap<std::string, Sound*>& sounds = Manager<Sound>::inst().getItems();
	for(std::unordered_multimap<std::string, Sound*>::const_iterator i = sounds.begin(); i != sounds.end(); ++i) i->second->update();

	// update the streamed sounds
	const std::unordered_multimap<std::string, StreamedSound*>& streamedSounds = Manager<StreamedSound>::inst().getItems();
	std::list<StreamedSound*> toBeDeleted;
	for(std::unordered_multimap<std::string, StreamedSound*>::const_iterator i = streamedSounds.begin(); i != streamedSounds.end(); ++i)
	{
		if(!i->second->update())
		{
			toBeDeleted.push_back(i->second);
		}
	}

	// release the stopped sounds
	for(std::list<StreamedSound*>::const_iterator i = toBeDeleted.begin(); i != toBeDeleted.end(); ++i) (*i)->release();

	if(volumeChanged) volumeChanged = false;
}

#ifndef __EMSCRIPTEN__
// OpenAL calls back on a thread of its own and must not be called from there,
// so this only leaves word for followOutput().
static std::atomic<bool> defaultDeviceChanged(false);

static void ALC_APIENTRY onDefaultDeviceChanged(ALCenum, ALCenum deviceType, ALCdevice*, ALCsizei, const ALCchar*, void*) noexcept
{
	// Not the microphone's default, which a headset changes as well.
	if(deviceType == ALC_PLAYBACK_DEVICE_SOFT) defaultDeviceChanged = true;
}
#endif

// False where there is no output to open, which on Windows can be as little as
// a desktop with nothing plugged in. That must not keep the game from
// starting: it goes on without sound, see hasSound().
bool Engine::openSound()
{
	if(!soundWanted)
	{
		printfLog("  No output opened (-nosound)\n");
		return false;
	}

	std::string bestDevice = getBestOpenALDevice();
	if(bestDevice == "[NONE]")
	{
		printfLog("+ WARNING: OpenAL names no output.\n");
		return false;
	}

	printfLog("  ============================================================\n");
	printfLog("  Selected output:  %s\n", bestDevice.c_str());
	printfLog("  ============================================================\n");

	p_audioDevice = alcOpenDevice(bestDevice.c_str());
	if(!p_audioDevice)
	{
		printfLog("+ WARNING: Could not open audio device.\n");
		return false;
	}

	p_audioContext = alcCreateContext(p_audioDevice, 0);
	if(!p_audioContext)
	{
		printfLog("+ WARNING: Could not create audio context (Error: %d).\n", alcGetError(p_audioDevice));
		closeSound();
		return false;
	}

	if(!alcMakeContextCurrent(p_audioContext))
	{
		printfLog("+ WARNING: Could not activate audio context (Error: %d).\n", alcGetError(p_audioDevice));
		closeSound();
		return false;
	}

	alcProcessContext(p_audioContext);

#ifdef __EMSCRIPTEN__
	// Emscripten's OpenAL schedules queued buffers as Web Audio nodes from a
	// main-thread setInterval, only 0.1 s ahead, so a longer frame tears a hole
	// in the streamed music - at the frame rate, not on the quarter-second
	// buffer boundaries a starved queue would show. Half a second costs two
	// more nodes on the one streaming source and no latency, since stopping,
	// pausing and restarting go through AL.stopSourceAudio, which stops every
	// scheduled node. Past one second there is nothing left to schedule: that
	// is all four queued buffers hold. The effects are single nodes, never
	// rescheduled.
	//
	// The 0.1 s is a constant the build folds into its scheduler, which takes
	// another lookahead as an argument its own callers leave out. Every one of
	// them goes through AL, so a wrapper there puts it in. All of it is
	// Emscripten's (read out of emsdk 7.0.4) and may move, which the log says.
	const double WEB_AUDIO_LOOKAHEAD = 0.5;
	const int lookaheadRaised = EM_ASM_INT(
	{
		if(typeof AL === 'undefined' || typeof AL.scheduleSourceAudio !== 'function') return 0;
		const schedule = AL.scheduleSourceAudio;
		const seconds = $0;
		AL.scheduleSourceAudio = (source, lookahead) => schedule(source, lookahead || seconds);
		return 1;
	}, WEB_AUDIO_LOOKAHEAD);

	if(!lookaheadRaised) printfLog("+ WARNING: No AL.scheduleSourceAudio to wrap - the music will break up on a long frame.\n");
	else printfLog("  Web Audio lookahead: %.0f ms\n", WEB_AUDIO_LOOKAHEAD * 1000.0);
#endif

	// Headroom for the mix. The individual sources stay as they are - only the
	// finished mix gets quieter, before anything clamps it to [-1, 1].
	alListenerf(AL_GAIN, MASTER_HEADROOM);

#ifndef __EMSCRIPTEN__
	// OpenAL Soft before 1.24, which a Linux system may still have, cannot do
	// this. There the sound server moves the game's sound by itself.
	const LPALCEVENTCALLBACKSOFT p_setCallback =
		reinterpret_cast<LPALCEVENTCALLBACKSOFT>(alcGetProcAddress(p_audioDevice, "alcEventCallbackSOFT"));
	const LPALCEVENTCONTROLSOFT p_enable =
		reinterpret_cast<LPALCEVENTCONTROLSOFT>(alcGetProcAddress(p_audioDevice, "alcEventControlSOFT"));
	const ALCenum eventType = ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT;
	if(p_setCallback && p_enable)
	{
		p_setCallback(onDefaultDeviceChanged, 0);
		p_enable(1, &eventType, ALC_TRUE);
	}
	else printfLog("  OpenAL does not tell when the default output changes.\n");
#endif

	return true;
}

void Engine::closeSound()
{
	if(p_audioContext)
	{
		alcSuspendContext(p_audioContext);
		alcMakeContextCurrent(0);
		alcDestroyContext(p_audioContext);
		p_audioContext = 0;
	}

	if(p_audioDevice)
	{
		alcCloseDevice(p_audioDevice);
		p_audioDevice = 0;
	}
}

bool Engine::isOutputConnected() const
{
	// Stays as it is where OpenAL cannot tell, as in the browser, which finds
	// another output by itself.
	ALCint connected = ALC_TRUE;
#ifndef __EMSCRIPTEN__
	if(p_audioDevice) alcGetIntegerv(p_audioDevice, ALC_CONNECTED, 1, &connected);
#endif
	return connected != ALC_FALSE;
}

// Keeps the sound on the system's default output, which changes in two ways
// while the game runs. A headset is plugged in: the old output is still there,
// and everything plays on at the new one. Where that one does not open, the
// sound stays, and there is no second try, since each interrupts it. Or the
// headset is unplugged, or a screen with the speakers in it is switched off:
// OpenAL stops everything then and plays nothing until it is moved to another
// output. The system may take a moment to name another default, and there may
// be none for now, so this goes on trying once a second. The loops and the
// music start again by themselves (SoundInstance::update,
// StreamedSound::pumpBuffers).
void Engine::followOutput()
{
#ifndef __EMSCRIPTEN__
	const uint now = SDL_GetTicks();
	if(!hasSound() || now - outputCheckedAt < 1000) return;
	outputCheckedAt = now;

	// On Windows a video records the output that was the default when it began,
	// and would go silent if the game left that one before it is done.
	const bool lost = !isOutputConnected();
	if(!lost && (p_videoRecorder || !defaultDeviceChanged)) return;
	defaultDeviceChanged = false;

	if(lost && !outputLost) printfLog("+ WARNING: The sound output is gone.\n");
	outputLost = lost;

	// Asked for rather than linked against: a Linux system may have an OpenAL
	// from before it.
	const LPALCREOPENDEVICESOFT p_reopen =
		reinterpret_cast<LPALCREOPENDEVICESOFT>(alcGetProcAddress(p_audioDevice, "alcReopenDeviceSOFT"));
	// It says yes as well where the new output failed right after.
	if(!p_reopen || !p_reopen(p_audioDevice, 0, 0) || !isOutputConnected())
	{
		if(!lost) printfLog("+ WARNING: Could not move to the new default output.\n");
		return;
	}

	outputLost = false;
	printfLog("  Selected output:  %s\n", alcGetString(p_audioDevice, ALC_ALL_DEVICES_SPECIFIER));
#endif
}

std::string Engine::getBestOpenALDevice()
{
	// take the default device
	const char* p_device = alcGetString(0, ALC_DEFAULT_DEVICE_SPECIFIER);
	if(!p_device) return "[NONE]";
	else return p_device;
}

void Engine::createUpscalerGL()
{
	Renderer::DirectGL direct;
	// WebGL forbids vertex data out of application memory, it has to be a
	// buffer. Four vertices, refilled every frame, shared by all four
	// filters.
	glExtGenBuffers(1, &presentVertexBuffer);
	if(!presentVertexBuffer)
	{
		graphicsError("The graphics driver would not create a vertex buffer.",
					  "Der Grafiktreiber konnte keinen Vertex-Buffer erstellen.");
	}

	// Four filters, each a program: SharpFit and CRT bring a fragment shader
	// of their own, Sharp and Smooth use the base class's pass-through. The
	// CRT filter is a matter of taste and by far the longest, so where a
	// driver will not take it the game does without. The other three are a few
	// lines each, and the picture reaches the screen through one of them: a
	// driver that will not compile those is broken, and that ends the program.
	for(std::vector<Upscaler*>::iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		if((*i)->createGL()) continue;

		if(*i == p_crt)
		{
			printfLog("- WARNING: Going on without the CRT filter.\n");
			crtAvailable = false;
			if(p_wantedUpscaler == p_crt) p_wantedUpscaler = p_sharpFit;
			continue;
		}

		graphicsError(std::string("The \"") + (*i)->getName() + "\" display filter would not compile.",
					  std::string("Der Anzeigefilter \"") + (*i)->getName() + "\" konnte nicht kompiliert werden.");
	}
}

void Engine::destroyUpscalerGL()
{
	Renderer::DirectGL direct;
	for(std::vector<Upscaler*>::iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		(*i)->destroyGL();
	}
	if(presentVertexBuffer) { glExtDeleteBuffers(1, &presentVertexBuffer); presentVertexBuffer = 0; }
}

void Engine::setUpscaler(Upscaler* p_upscaler)
{
	// Never null: a name config.xml does not know leaves the one standing, and
	// so does the CRT filter where the driver would not compile it. The file
	// can still name that one when the options dialog's Cancel reads it again.
	if(p_upscaler && (p_upscaler != p_crt || crtAvailable)) p_wantedUpscaler = p_upscaler;
}

Upscaler* Engine::findUpscaler(const char* p_name) const
{
	if(!p_name) return 0;
	for(std::vector<Upscaler*>::const_iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		if(equalsNoCase(p_name, (*i)->getName())) return *i;
	}
	return 0;
}

void Engine::createFrameBuffer()
{
	frameTextureSize = screenPow2Size;
	frameTextureID = Texture::createGLTexture(frameTextureSize, 0, true, true, true);

	Renderer::DirectGL direct;
	glExtGenFramebuffers(1, &frameBufferID);
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, frameBufferID);
	glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
							  GL_TEXTURE_2D, frameTextureID, 0);

	const GLenum status = glExtCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
	if(status == GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		// A new texture holds whatever the memory held, and a game that starts
		// behind another window presents it before it has rendered anything.
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);

	if(status != GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		char detail[64];
		sprintf(detail, "status 0x%x", static_cast<unsigned>(status));
		graphicsError("The graphics driver would not give the game a render target to draw into.",
					  "Der Grafiktreiber hat dem Spiel keine Zeichenfl\xC3\xA4" "che gegeben.", detail);
	}

	printfLog("  Render target:    %dx%d in a %dx%d texture\n",
			  screenSize.x, screenSize.y, frameTextureSize.x, frameTextureSize.y);
}

void Engine::destroyFrameBuffer()
{
	Renderer& renderer = Renderer::inst();
	Renderer::DirectGL direct;
	if(frameBufferID)        { glExtDeleteFramebuffers(1, &frameBufferID);        frameBufferID = 0; }
	if(frameTextureID)       { renderer.deleteTexture(frameTextureID);            frameTextureID = 0; }
	if(renderTargetID)       { glExtDeleteFramebuffers(1, &renderTargetID);       renderTargetID = 0; }

	for(std::vector<OffscreenTexture>::const_iterator i = offscreenTextures.begin();
		i != offscreenTextures.end(); ++i)
	{
		renderer.deleteTexture(i->id);
	}
	offscreenTextures.clear();
}

uint Engine::acquireOffscreenTexture(const Vec2i& size)
{
	// One of the right size that nobody is holding?
	for(std::vector<OffscreenTexture>::iterator i = offscreenTextures.begin();
		i != offscreenTextures.end(); ++i)
	{
		if(!i->lent && i->size == size) { i->lent = true; return i->id; }
	}

	OffscreenTexture entry;
	// Clamped: WebGL 1 samples a texture whose edges are not a power of two
	// as pure black when it is repeated rather than clamped - with no error.
	// This one is a power of two, but clamped is right here anyway.
	entry.id = Texture::createGLTexture(size, 0, true, true, true);
	entry.size = size;
	entry.lent = true;
	if(!entry.id) return 0;

	offscreenTextures.push_back(entry);
	return entry.id;
}

void Engine::releaseOffscreenTexture(uint textureID)
{
	// Only put back, not deleted: the next note gets the same one. After
	// destroyFrameBuffer() the list is empty and a late hand-back does nothing
	// - exactly right, because the texture is gone by then.
	for(std::vector<OffscreenTexture>::iterator i = offscreenTextures.begin();
		i != offscreenTextures.end(); ++i)
	{
		if(i->id == textureID) { i->lent = false; return; }
	}
}

// The uv are the game's pixels, and only what was copied may be read. The id goes
// back like that of any other borrowed texture; 0 is no copy at all.
TextureRef Engine::borrowFrameCopy(const ScreenRegion::Rects& rects)
{
	const uint id = rects.empty() ? 0 : acquireOffscreenTexture(screenPow2Size);
	if(!id) return TextureRef();

	// Every pixel stays where it is in the frame.
	for(ScreenRegion::Rects::const_iterator i = rects.begin(); i != rects.end(); ++i)
	{
		const Vec2i lower(i->from.x, screenSize.y - i->to.y);
		Renderer::inst().copyRegion(id, lower, lower, i->to - i->from);
	}

	return getOffscreenRef(id);
}

TextureRef Engine::getOffscreenRef(uint textureID) const
{
	// GL counts the rows from the bottom up: hence the origin at the picture's
	// top and the negative scale.
	const Vec2f texel(1.0f / static_cast<float>(screenPow2Size.x), 1.0f / static_cast<float>(screenPow2Size.y));
	const Vec2f extent(texel.x * static_cast<float>(screenSize.x), texel.y * static_cast<float>(screenSize.y));
	return TextureRef(textureID, Vec2f(texel.x, -texel.y), Vec2f(0.0f, extent.y), Vec2f(extent.x, -extent.y), false);
}

bool Engine::beginRenderToTexture(uint textureID,
								  const Vec2i& size)
{
	if(!textureID) return false;

	// The bracket flushes, which is what makes a bake inside an open batch
	// safe: quads queued before it belong on the screen and go up before the
	// target moves, quads queued during it belong on the texture.
	Renderer::DirectGL direct;

	if(!renderTargetID)
	{
		glExtGenFramebuffers(1, &renderTargetID);
		if(!renderTargetID) return false;
	}

	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, renderTargetID);
	glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
							  GL_TEXTURE_2D, textureID, 0);
	if(glExtCheckFramebufferStatus(GL_FRAMEBUFFER_EXT) != GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		bindFrameBuffer();
		return false;
	}

	// The projection, the transform and the scissor are the renderer's:
	// no scissor of the frame's clips the target.
	glViewport(0, 0, size.x, size.y);
	Renderer::inst().beginTarget(textureID, size);
	return true;
}

void Engine::endRenderToTexture()
{
	// The bracket flushes the bake onto the texture while it is still the
	// target; then the target goes back to the frame.
	Renderer::DirectGL direct;
	Renderer::inst().endTarget();

	// Detach the texture again: it is read in a moment, and a target that
	// doubles as a source is undefined.
	glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
							  GL_TEXTURE_2D, 0, 0);
	bindFrameBuffer();
}

void Engine::bindFrameBuffer()
{
	Renderer::DirectGL direct;
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, frameBufferID);
	glViewport(0, 0, screenSize.x, screenSize.y);
}

void Engine::unbindFrameBuffer()
{
	Renderer::DirectGL direct;
	glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
	glViewport(0, 0, displaySize.x, displaySize.y);
}

#ifdef __EMSCRIPTEN__
// The browser grants fullscreen only on a real click or key press. SDL's
// events out of the animation loop do not count as one.
static EM_BOOL engineFullScreenHotkey(int, const EmscriptenKeyboardEvent* p_event, void*)
{
	if(p_event->altKey && p_event->keyCode == 13)
	{
		// Swallowed on a repeat too, but toggled only on the press: a held
		// Alt+Return would otherwise enter and leave the fullscreen by turns.
		if(!p_event->repeat) Engine::inst().toggleFullScreen();
		return EM_TRUE;
	}
	return EM_FALSE;
}

static void emscriptenSetFullScreen(bool fullScreen)
{
	// The root element, not the canvas: the browser paints only the
	// fullscreen element, and the on-screen pad is the canvas's sibling.
	EM_ASM({ Module['b5_setFullscreen']($0); }, fullScreen ? 1 : 0);
}

bool Engine::isPadShown() const
{
	return EM_ASM_INT({ return (window.b5pad && window.b5pad.isVisible()) ? 1 : 0; }) != 0;
}

// Says how to get the fullscreen back once it is gone, whoever ended it: the
// game, the browser or a file dialog. Asked once a tick, so a page left in the
// meantime says it when the player is back. Not where the on-screen pad is up,
// which has a button for it and no Alt to press.
void Engine::updateFullScreenHint()
{
	const bool left = EM_ASM_INT({ return Module['b5_leftFullscreen']() ? 1 : 0; }) != 0;
	if(left == leftFullScreen) return;
	leftFullScreen = left;

	// As long as an error: it has to be read and usually acted on, and the
	// browser's own animation on the way out takes the first moment of it.
	const char* const HINT = "$WEB_FULLSCREEN_LEFT";
	if(!left) endToast(HINT);
	else if(!isPadShown()) showToast(TOAST_OK, HINT, TOAST_SECONDS_ERROR);
}
#endif

Vec2i Engine::getDesktopSize() const
{
#ifdef __EMSCRIPTEN__
	// In the browser the "desktop" is the window the page sits in.
	return Vec2i(EM_ASM_INT({ return window.innerWidth | 0; }),
				 EM_ASM_INT({ return window.innerHeight | 0; }));
#else
	// SDL_GetVideoInfo gives the desktop resolution only before the first
	// SDL_SetVideoMode, the window's afterwards - hence directly under Win32.
#ifdef _WIN32
	const int w = GetSystemMetrics(SM_CXSCREEN);
	const int h = GetSystemMetrics(SM_CYSCREEN);
	if(w > 0 && h > 0) return Vec2i(w, h);
#endif
	const SDL_VideoInfo* p_info = SDL_GetVideoInfo();
	if(p_info && p_info->current_w > 0 && p_info->current_h > 0)
		return Vec2i(p_info->current_w, p_info->current_h);
	return screenSize;
#endif
}

Vec2i Engine::getDefaultWindowSize() const
{
	// Integer multiples, to let Sharp get by without black bars too. The
	// margin is measured for 1920x1080 to still get twice the size: 2*480 is
	// 960, and 1080-120 is 960 as well. The same value horizontally.
	const int margin = 120;
	const Vec2i desktop = getDesktopSize();
	int scale = 1;
	while((scale + 1) * screenSize.x <= desktop.x - margin &&
		  (scale + 1) * screenSize.y <= desktop.y - margin) scale++;
	return screenSize * scale;
}

void Engine::rememberWindowPlacement()
{
#ifdef _WIN32
	// The window has to be the windowed one. In fullscreen it is the
	// screen-sized popup with nothing here to read, which is why
	// setFullScreen() asks before it switches rather than after.
	if(fullScreen) return;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;

	// GetWindowPlacement rather than GetWindowRect: for a maximized window
	// GetWindowRect gives the maximized frame, whose corner sits off the
	// screen by the width of the invisible grab handles. rcNormalPosition is
	// what "restore" goes back to, and that is what gets saved.
	WINDOWPLACEMENT wp;
	wp.length = sizeof(wp);
	if(!GetWindowPlacement(info.window, &wp)) return;

	maximized = (wp.showCmd == SW_SHOWMAXIMIZED);
	windowedPosition = Vec2i(wp.rcNormalPosition.left, wp.rcNormalPosition.top);
	windowedPositionKnown = true;

	// rcNormalPosition is a window rect, windowedSize a client area.
	// AdjustWindowRectEx on an empty rectangle gives exactly the frame.
	RECT frame = { 0, 0, 0, 0 };
	const LONG style   = GetWindowLong(info.window, GWL_STYLE);
	const LONG exStyle = GetWindowLong(info.window, GWL_EXSTYLE);
	if(AdjustWindowRectEx(&frame, style & ~WS_MAXIMIZE, FALSE, exStyle))
	{
		const int w = (wp.rcNormalPosition.right  - wp.rcNormalPosition.left) - (frame.right  - frame.left);
		const int h = (wp.rcNormalPosition.bottom - wp.rcNormalPosition.top)  - (frame.bottom - frame.top);
		if(w >= screenSize.x && h >= screenSize.y) windowedSize = Vec2i(w, h);
	}

	// Both rectangles go to the log: rcNormalPosition is in workspace
	// coordinates (the work area, without the taskbar), GetWindowRect in
	// screen ones, and the two differ by the work area's offset - nothing on
	// almost every machine, the whole trap on one with the taskbar at the top
	// or left. The log is the only way to read that off a machine.
	RECT onScreen = { 0, 0, 0, 0 };
	GetWindowRect(info.window, &onScreen);
	printfLog("  Window: normal %d,%d %dx%d, on screen %d,%d, maximized %d\n",
			  static_cast<int>(wp.rcNormalPosition.left),
			  static_cast<int>(wp.rcNormalPosition.top),
			  static_cast<int>(wp.rcNormalPosition.right  - wp.rcNormalPosition.left),
			  static_cast<int>(wp.rcNormalPosition.bottom - wp.rcNormalPosition.top),
			  static_cast<int>(onScreen.left), static_cast<int>(onScreen.top),
			  maximized ? 1 : 0);
#endif
}

void Engine::restoreWindowPosition()
{
#ifdef _WIN32
	if(!windowedPositionKnown) return;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;

	// SetWindowPlacement and not SetWindowPos: rcNormalPosition is in
	// workspace coordinates and SetWindowPos takes screen ones, so with the
	// taskbar at the top or left every save and restore would shift the
	// window by its size until it walked into the corner. It also replays
	// showCmd, the whole of the maximized state, and moves a window that would
	// land on no screen back onto one.
	WINDOWPLACEMENT wp;
	wp.length = sizeof(wp);
	if(!GetWindowPlacement(info.window, &wp)) return;

	// rememberWindowPlacement()'s arithmetic backwards: the frame, from
	// AdjustWindowRectEx on an empty rectangle, goes back onto the client
	// size. Where that fails the rectangle keeps the size it had.
	LONG width  = wp.rcNormalPosition.right  - wp.rcNormalPosition.left;
	LONG height = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
	RECT frame = { 0, 0, 0, 0 };
	const LONG style   = GetWindowLong(info.window, GWL_STYLE);
	const LONG exStyle = GetWindowLong(info.window, GWL_EXSTYLE);
	if(AdjustWindowRectEx(&frame, style & ~WS_MAXIMIZE, FALSE, exStyle))
	{
		width  = windowedSize.x + (frame.right  - frame.left);
		height = windowedSize.y + (frame.bottom - frame.top);
	}

	wp.rcNormalPosition.left   = windowedPosition.x;
	wp.rcNormalPosition.top    = windowedPosition.y;
	wp.rcNormalPosition.right  = windowedPosition.x + width;
	wp.rcNormalPosition.bottom = windowedPosition.y + height;

	// Replaying the maximized state costs the caller nothing: DIB_ResizeWindow
	// does its whole body inside if(!SDL_windowid && !IsZoomed(SDL_Window)),
	// so the SDL_SetVideoMode that follows moves no maximized window, only
	// SDL's own surface and the viewport.
	wp.showCmd = maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
	SetWindowPlacement(info.window, &wp);
#endif
}

bool Engine::isWindowMaximized() const
{
#ifdef _WIN32
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(SDL_GetWMInfo(&info) && info.window) return IsZoomed(info.window) != 0;
#endif
	return false;
}

#ifdef _WIN32
// While the user holds the window border or the title bar, DefWindowProc runs
// a message loop of its own and the main loop sits in SDL_PollEvent; only the
// window procedure still runs, so one of ours goes in front of SDL's.
static WNDPROC p_sdlWindowProc = 0;
static const UINT_PTR SIZEMOVE_TIMER_ID = 0xB5;

// A finger or a pen held still is the game's as well: by default Windows makes
// a right click of it at the lift, holding the left press back until it can
// tell - a finger resting on a button would never press it, and one resting
// on a cell of the level editor would rub it out. A pen's flicks are gestures
// of Windows' own in the same way. The window property is how a window turns
// both off, and the message how Windows asks again.
static const char TABLET_PROPERTY[] = "MicrosoftTabletPenServiceProperty";
static const DWORD TABLET_GESTURES_OFF = TABLET_DISABLE_PRESSANDHOLD | TABLET_DISABLE_FLICKS;

static LRESULT CALLBACK engineWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	// Should not happen, but a null pointer in CallWindowProc would be a crash
	// on quit.
	if(!p_sdlWindowProc) return DefWindowProc(hwnd, msg, wParam, lParam);

	// The events SDL makes of an input message below take its time.
	const InputTime::MessageScope messageScope(msg);

	Engine& engine = Engine::inst();

	switch(msg)
	{
	case WM_ENTERSIZEMOVE:
		engine.setInSizeMove(true);
		// For the case where the user holds the border without moving it: no
		// more WM_SIZE arrives then. During a movement WM_TIMER is crowded
		// out - but that is exactly when WM_SIZE draws.
		SetTimer(hwnd, SIZEMOVE_TIMER_ID, 15, 0);
		break;

	case WM_EXITSIZEMOVE:
		KillTimer(hwnd, SIZEMOVE_TIMER_ID);
		engine.setInSizeMove(false);
		// Nothing is tidied up here: handleResize() pulls the SDL side along as
		// soon as the main loop runs again.
		break;

	case WM_ERASEBKGND:
		{
			// SDL shows the window before it sets OpenGL up, which takes the
			// driver a moment, and leaves the background unpainted: until the
			// first swap (showBlack) the window would show whatever the memory
			// held. Once it has a pixel format it is OpenGL's to draw on.
			const HDC dc = reinterpret_cast<HDC>(wParam);
			RECT client;
			if(!GetPixelFormat(dc) && GetClientRect(hwnd, &client))
			{
				FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
				// GDI collects its calls, and nothing pumps messages for a while.
				GdiFlush();
				return 1;
			}
		}
		break;

	case WM_TIMER:
		if(wParam == SIZEMOVE_TIMER_ID)
		{
			engine.repaintDuringSizeMove();
			return 0;
		}
		break;

	case WM_SIZE:
		// The real source during the drag: it comes at every step.
		if(wParam != SIZE_MINIMIZED) engine.repaintDuringSizeMove();
		break;

	case WM_PAINT:
		// During a file dialog WM_PAINT arrives as soon as the dialog releases
		// the window. ValidateRect is mandatory: a WM_PAINT that is not cleared
		// comes straight back and goes round in circles.
		if(engine.isInSizeMove())
		{
			engine.repaintDuringSizeMove();
			ValidateRect(hwnd, 0);
			return 0;
		}
		break;

	case WM_TABLET_QUERYSYSTEMGESTURESTATUS:
		return TABLET_GESTURES_OFF;

	case WM_GESTURENOTIFY:
		{
			// A drag with one finger is the game's - a list, a slider, an
			// editor's stroke, a character walked - and has to arrive as a
			// mouse drag. Windows takes it for its own pan gesture by default,
			// which reaches a window that handles none as scroll messages, so
			// that pan is turned off; asked before every gesture, the setting
			// holds for whatever window SDL has.
			GESTURECONFIG config = { GID_PAN, 0, GC_PAN_WITH_SINGLE_FINGER_VERTICALLY | GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY };
			SetGestureConfig(hwnd, 0, 1, &config, sizeof(config));
		}
		break;

	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
		{
			// A program that registered for nothing else gets a touch as mouse
			// messages, and Windows marks those: MI_WP_SIGNATURE under its mask
			// for pen and touch alike, and bit 7 set for a finger. A pen is as
			// precise as a mouse and stays one, but has no keyboard either.
			// Said for a mouse's press too, so that nothing a dropped press
			// left behind reaches the next.
			const DWORD extra = static_cast<DWORD>(GetMessageExtraInfo());
			const bool touchscreen = (extra & 0xFFFFFF00u) == 0xFF515700u;
			engine.noteButtonMessage(touchscreen && (extra & 0x80u) != 0, touchscreen && (extra & 0x80u) == 0);
		}
		break;

	case WM_KEYDOWN:
	case WM_KEYUP:
	case WM_SYSKEYDOWN:
	case WM_SYSKEYUP:
		// What the touch keyboard types, it can send as VK_PACKET: a character
		// rather than a key, which SDL turns into nothing, since it makes its
		// characters with ToUnicode and never asks TranslateMessage for the
		// WM_CHAR that is the character itself - and as a system key, which
		// SDL would take for the key whose scan code it reads off it. So that
		// is done here, the WM_CHAR (WM_SYSCHAR for a system key) taken
		// straight back off the queue as Unicode, and the game gets a key
		// event of no key carrying it, as a text field types - queued as SDL
		// would have queued it, with the message's time.
		if(wParam == VK_PACKET)
		{
			const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
			SDL_Event event;
			memset(&event, 0, sizeof(event));
			event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
			event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
			event.key.keysym.sym = SDLK_UNKNOWN;
			if(down)
			{
				// Characters already queued were made by a TranslateMessage of
				// SDL's own - WIN_FlushMessageQueue translates every message it
				// dispatches, as a resize sets the video mode - and the last is
				// this key's: it is not translated a second time then, and the
				// others, of keys SDL has typed already, are dropped. A
				// character is one unit, or a surrogate pair.
				const UINT charMessage = msg == WM_KEYDOWN ? WM_CHAR : WM_SYSCHAR;
				MSG character;
				if(!PeekMessageW(&character, hwnd, charMessage, charMessage, PM_NOREMOVE))
				{
					MSG packet;
					memset(&packet, 0, sizeof(packet));
					packet.hwnd = hwnd;
					packet.message = msg;
					packet.wParam = wParam;
					packet.lParam = lParam;
					packet.time = static_cast<DWORD>(GetMessageTime());
					TranslateMessage(&packet);
				}
				Uint16 units[2];
				int numUnits = 0;
				while(PeekMessageW(&character, hwnd, charMessage, charMessage, PM_REMOVE))
				{
					const Uint16 unit = static_cast<Uint16>(character.wParam);
					if(numUnits == 1 && units[0] >= 0xD800 && units[0] <= 0xDBFF && unit >= 0xDC00 && unit <= 0xDFFF)
						units[numUnits++] = unit;
					else
					{
						units[0] = unit;
						numUnits = 1;
					}
				}
				for(int i = 0; i < numUnits; i++)
				{
					event.key.keysym.unicode = units[i];
					engine.queueInput(event, InputTime::now());
				}
			}
			else engine.queueInput(event, InputTime::now());
			return 0;
		}
		break;

	case WM_ACTIVATEAPP:
		// Another program comes to the front, or the game is back. A dialog of
		// the game's own takes the focus without this message.
		engine.setCoversScreenExactly(wParam != 0);
		break;

	case WM_DISPLAYCHANGE:
		engine.noteDisplayChange();
		break;

	case WM_GETMINMAXINFO:
		{
			// handleResize() clamps up to 640x480 anyway; this tells Windows
			// as much during the drag already. Chain first, then change, so
			// the minimum stands whatever SDL's procedure does.
			const LRESULT result = CallWindowProc(p_sdlWindowProc, hwnd, msg, wParam, lParam);

			const Vec2i minimum = engine.getMinimumWindowSize();
			if(minimum.x > 0 && minimum.y > 0)
			{
				MINMAXINFO* p_info = reinterpret_cast<MINMAXINFO*>(lParam);
				p_info->ptMinTrackSize.x = minimum.x;
				p_info->ptMinTrackSize.y = minimum.y;
			}

			return result;
		}
	}

	return CallWindowProc(p_sdlWindowProc, hwnd, msg, wParam, lParam);
}

void Engine::hookWindowProc()
{
	if(p_sdlWindowProc) return;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;

	p_sdlWindowProc = reinterpret_cast<WNDPROC>(
		SetWindowLongPtr(info.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(engineWindowProc)));

	// The property's name has to be an atom; the property holds on to it.
	const ATOM atom = GlobalAddAtomA(TABLET_PROPERTY);
	SetPropA(info.window, TABLET_PROPERTY, reinterpret_cast<HANDLE>(static_cast<DWORD_PTR>(TABLET_GESTURES_OFF)));
	GlobalDeleteAtom(atom);
}

void Engine::unhookWindowProc()
{
	if(!p_sdlWindowProc) return;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(SDL_GetWMInfo(&info) && info.window)
	{
		KillTimer(info.window, SIZEMOVE_TIMER_ID);
		RemovePropA(info.window, TABLET_PROPERTY);
		SetWindowLongPtr(info.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(p_sdlWindowProc));
	}

	p_sdlWindowProc = 0;
}

Vec2i Engine::getMinimumWindowSize() const
{
	if(fullScreen) return Vec2i(0, 0);   // in fullscreen nobody drags a border

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return Vec2i(0, 0);

	// From the wanted client area to the window rect: the frame and the title
	// bar come on top, and only Windows knows how thick those are.
	RECT r = { 0, 0, screenSize.x, screenSize.y };
	const LONG style   = GetWindowLong(info.window, GWL_STYLE);
	const LONG exStyle = GetWindowLong(info.window, GWL_EXSTYLE);
	if(!AdjustWindowRectEx(&r, style, FALSE, exStyle)) return Vec2i(0, 0);

	return Vec2i(r.right - r.left, r.bottom - r.top);
}



void Engine::beginForeignMessageLoop()
{
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;

	// The same state as dragging the window border: a foreign loop pumps the
	// messages. The timer keeps the picture fresh then too.
	inSizeMove = true;
	SetTimer(info.window, SIZEMOVE_TIMER_ID, 15, 0);

	// Once immediately: the dialog takes a moment to come up, and until then
	// the window would otherwise show whatever happens to lie in it.
	repaintDuringSizeMove();
}

void Engine::endForeignMessageLoop()
{
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(SDL_GetWMInfo(&info) && info.window) KillTimer(info.window, SIZEMOVE_TIMER_ID);
	inSizeMove = false;
}

void Engine::setCoversScreenExactly(bool exactly)
{
	// A GL window that covers the screen exactly is taken for exclusive
	// fullscreen by many drivers: its frames go up past the compositor, which
	// saves a refresh of delay, but over every other window as well. So the
	// fullscreen window covers it exactly only while the game is in front, and
	// hangs one row over the bottom edge while another program is. Over and
	// not short of it, because the taskbar only gives way to a window that
	// covers the whole screen.
	if(!fullScreen || !savedWindowStyle) return;

	const int rows = exactly ? 0 : 1;
	if(rows == rowsBelowScreen) return;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;

	// Set before the window moves, so that the SDL_VIDEORESIZE it brings finds
	// nothing left to do in handleResize(): SDL_SetVideoMode ends in
	// SetForegroundWindow and would fetch the focus back from the program the
	// player has just gone to.
	displaySize.y += rows - rowsBelowScreen;
	rowsBelowScreen = rows;
	SetWindowPos(info.window, 0, 0, 0, displaySize.x, displaySize.y,
				 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Engine::repaintDuringSizeMove()
{
	// Only during the foreign message loop. Outside it the main loop draws,
	// and nothing may cut in on it.
	if(!inSizeMove || !initialized) return;

	// SwapBuffers can itself deliver messages; a second pass in the middle of
	// the first would be bad.
	static bool busy = false;
	if(busy) return;
	busy = true;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	RECT client;
	if(SDL_GetWMInfo(&info) && info.window && GetClientRect(info.window, &client))
	{
		const int w = client.right - client.left;
		const int h = client.bottom - client.top;

		// displaySize is only borrowed, not set - SDL_SetVideoMode calls
		// SetWindowPos and would fight the user's mouse. handleResize()
		// recognises a change only if what stands here is what SDL knows.
		if(w > 0 && h > 0)
		{
			const Vec2i knownToSDL = displaySize;

			displaySize = Vec2i(w, h);

			// The framebuffer object holds the last rendered frame - exactly
			// that now goes on the screen at the new size, with black bars and
			// filter.
			showLastFrame();

			displaySize = knownToSDL;

			// The main loop bound the framebuffer object before it came to a
			// stop in SDL_PollEvent, and goes on reading it afterwards - for
			// the video recording and for the crossfade. Leave it exactly as
			// found; the viewport comes back along with it.
			bindFrameBuffer();
		}
	}

	busy = false;
}
#endif

void Engine::applyWindowStyle(bool wantFullScreen, const Vec2i& size)
{
	// What handleResize() is finally told. Leaving fullscreen into a maximized
	// window is the one case where it is not what the caller asked for.
	Vec2i clientSize = size;

	// Only setCoversScreenExactly() makes it anything else.
	rowsBelowScreen = 0;

	// SDL's flags are left alone: SDL_FULLSCREEN or SDL_NOFRAME send
	// DIB_SetVideoMode down the slow path, whose WIN_GL_ShutDown takes the GL
	// context and every texture with it. The same holds under X11, where
	// X11_SetVideoMode rebuilds the window for a mode change.
#ifdef _WIN32
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(SDL_GetWMInfo(&info) && info.window)
	{
		HWND hwnd = info.window;
		if(wantFullScreen)
		{
			// Only the first time: a second pass would save the WS_POPUP and
			// leave no way out. Only the style is kept here; setFullScreen()
			// took the placement before it switched.
			if(!savedWindowStyle) savedWindowStyle = static_cast<long>(GetWindowLong(hwnd, GWL_STYLE));

			SetWindowLong(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
			// HWND_TOP, not HWND_TOPMOST: a borderless fullscreen window that
			// sticks above everything makes Alt+Tab useless.
			SetWindowPos(hwnd, HWND_TOP, 0, 0, size.x, size.y,
						 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
		}
		else if(savedWindowStyle && windowedPositionKnown)
		{
			// The style first: restoreWindowPosition() computes the frame from
			// the style set when it runs, and puts position, size and the
			// maximized state back through the API that took them.
			SetWindowLong(hwnd, GWL_STYLE, savedWindowStyle);
			restoreWindowPosition();
			savedWindowStyle = 0;

			// The size the window became, not the windowed size the caller
			// passed: a window just restored maximized is the size of the work
			// area, and passing the windowed size on would undo the maximize.
			RECT client;
			if(GetClientRect(hwnd, &client) && client.right > 0 && client.bottom > 0)
			{
				clientSize = Vec2i(static_cast<int>(client.right),
								   static_cast<int>(client.bottom));
			}
		}
		else
		{
			// No remembered position - back into a window all the same. There
			// must always be a way out of fullscreen. This rectangle is
			// computed against the desktop rather than read off a window, so it
			// is in screen coordinates and SetWindowPos is what takes those.
			long style = savedWindowStyle;
			if(!style) style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
			RECT r = { 0, 0, size.x, size.y };
			AdjustWindowRect(&r, style, FALSE);
			const int w = r.right - r.left;
			const int h = r.bottom - r.top;
			const Vec2i desktop = getDesktopSize();
			int x = (desktop.x - w) / 2;
			int y = (desktop.y - h) / 2;
			if(x < 0) x = 0;
			if(y < 0) y = 0;

			SetWindowLong(hwnd, GWL_STYLE, style);
			SetWindowPos(hwnd, HWND_NOTOPMOST, x, y, w, h,
						 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
			savedWindowStyle = 0;
		}
	}
#elif !defined(__EMSCRIPTEN__)
	// Under X11 the window manager decides size and position. Once it has
	// accepted the request, the new size arrives as SDL_VIDEORESIZE; forcing
	// one now would set SDL_SetVideoMode against the window manager.
	if(LinuxWindow::setFullScreen(wantFullScreen)) return;
#endif

	// Always through here: displaySize belongs to handleResize, and SDL has to
	// learn the new size - otherwise the mouse cursor is stuck on the old area.
	handleResize(clientSize.x, clientSize.y);
}

bool Engine::isFullScreen() const
{
#ifdef __EMSCRIPTEN__
	return EM_ASM_INT({ return (document.fullscreenElement ||
								document.webkitFullscreenElement) ? 1 : 0; }) != 0;
#else
	return fullScreen;
#endif
}

void Engine::setFullScreen(bool wantFullScreen)
{
#ifdef __EMSCRIPTEN__
	fullScreen = isFullScreen();
#endif
	if(!initialized || fullScreen == wantFullScreen) { fullScreen = wantFullScreen; return; }

	// Going fullscreen takes the windowed placement away, so it is taken now,
	// while the window is still the one config.xml is about.
	if(wantFullScreen) rememberWindowPlacement();

	fullScreen = wantFullScreen;
	printfLog("* %s\n", wantFullScreen ? "Going fullscreen" : "Leaving fullscreen");

#ifdef __EMSCRIPTEN__
	// In the browser the Fullscreen API does this, and to go fullscreen it
	// demands a transient user activation - hence only from the Alt+Return
	// callback at the DOM. Leaving needs none (takeEscapeForFullScreen).
	emscriptenSetFullScreen(wantFullScreen);
#else
	applyWindowStyle(wantFullScreen, wantFullScreen ? getDesktopSize() : windowedSize);
#endif
}

bool Engine::takeEscapeForFullScreen()
{
#ifdef __EMSCRIPTEN__
	if(!EM_ASM_INT({ return Module['b5_escapeLeavesFullscreen']() ? 1 : 0; })) return false;
	setFullScreen(false);
	return true;
#else
	return false;
#endif
}

void Engine::handleResize(int width, int height)
{
#ifndef __EMSCRIPTEN__
	// Never smaller than the internal picture: below that Sharp has no integer
	// step. In the browser the page sets the canvas size, and the picture has
	// to fit whatever that is.
	if(width  < screenSize.x) width  = screenSize.x;
	if(height < screenSize.y) height = screenSize.y;
#endif

	if(width <= 0 || height <= 0) return;
	if(width == displaySize.x && height == displaySize.y) return;

#ifndef __EMSCRIPTEN__
	// The same flags as the first time, or the fast path is lost.
	SDL_Surface* p_new = SDL_SetVideoMode(width, height, 32, SDL_OPENGL | SDL_RESIZABLE);
	if(!p_new)
	{
		printfLog("- WARNING: Could not resize to %dx%d (%s).\n", width, height, SDL_GetError());
		return;
	}
	p_display = p_new;
#endif

	displaySize = Vec2i(width, height);
	// Do not write down a maximized size: the remembered window size would
	// then be the maximized window's, and "restore" would have no target left.
	if(!fullScreen && !isWindowMaximized()) windowedSize = displaySize;
}

Vec2f Engine::warpToSource(const Vec2f& p) const
{
	return p_wantedUpscaler->warpToSource(p);
}

Vec2f Engine::warpToOutput(const Vec2f& p) const
{
	return p_wantedUpscaler->warpToOutput(p);
}

void Engine::computePresentRect(int& x, int& y, int& w, int& h) const
{
	// The largest possible 4:3 rectangle in the window, centred. What is left
	// over goes black - black bars rather than a distorted picture. Rows that
	// lie below the screen (setCoversScreenExactly) do not count, or a screen of
	// exactly 4:3 would lose a row of the picture to them.
	const int visibleHeight = displaySize.y - rowsBelowScreen;
	float scale = min(static_cast<float>(displaySize.x) / screenSize.x,
					  static_cast<float>(visibleHeight) / screenSize.y);

	// Sharp needs an integer step. At a fractional factor nearest doubles some
	// source pixels and not others - uneven stroke widths, ragged lettering.
	// Below 1:1 there is no such step.
	if(p_wantedUpscaler->wantsIntegerScale() && scale >= 1.0f) scale = floorf(scale);

	w = static_cast<int>(screenSize.x * scale);
	h = static_cast<int>(screenSize.y * scale);
	x = (displaySize.x - w) / 2;
	// y counts up from the window's bottom edge, as GL does.
	y = rowsBelowScreen + (visibleHeight - h) / 2;
}

void Engine::computeWindowPresentRect(int& x, int& y, int& w, int& h) const
{
	computePresentRect(x, y, w, h);
	y = displaySize.y - y - h;
}

void Engine::presentFrame()
{
	int x, y, w, h;
	computePresentRect(x, y, w, h);

	// Raw, inside a bracket: what the overlays queued goes up first, and the
	// renderer applies all of its state again at its next flush, so nothing
	// switched here needs putting back. The colour mask is set, not assumed: a
	// scope that closed after the frame's last draw leaves its mask in GL
	// until that flush.
	Renderer::DirectGL direct;
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	glBindTexture(GL_TEXTURE_2D, frameTextureID);

	// From here on the frame belongs to the filter. What it needs is in the
	// context; what belongs to it - its shader, its sliders - only it knows.
	PresentContext context;
	context.rectPosition = Vec2i(x, y);
	context.rectSize     = Vec2i(w, h);
	context.displaySize  = displaySize;
	context.frameSize    = screenSize;
	context.textureSize  = frameTextureSize;
	context.vertexBuffer = presentVertexBuffer;

	Upscaler* p_upscaler = p_wantedUpscaler;

	// Sharp and Smooth are nothing but this setting; SharpFit and the CRT
	// filter remap the texture coordinate for the hardware interpolation to
	// give the wanted result, and therefore need GL_LINEAR as well.
	const GLint filter = p_upscaler->getTextureFilter();
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);

	p_crt->setTurnOff(getTurnOffProgress());
	p_upscaler->prepare(context);

	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
#ifdef __EMSCRIPTEN__
	// All of it, or a phone's tiled GPU would load the canvas back into its tiles
	// before it draws over them.
	glClear(GL_COLOR_BUFFER_BIT);
#else
	// Only the bars round the picture. It covers the rest, which a slow chip
	// would have to fill twice.
	const int bars[4][4] = {{0,     0,     x,                     displaySize.y},
							{x + w, 0,     displaySize.x - x - w, displaySize.y},
							{x,     0,     w,                     y},
							{x,     y + h, w,                     displaySize.y - y - h}};
	glEnable(GL_SCISSOR_TEST);
	for(int i = 0; i < 4; i++)
	{
		if(bars[i][2] <= 0 || bars[i][3] <= 0) continue;
		glScissor(bars[i][0], bars[i][1], bars[i][2], bars[i][3]);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	glDisable(GL_SCISSOR_TEST);
#endif

	p_upscaler->present(context);

	glBindTexture(GL_TEXTURE_2D, 0);
}

bool Engine::beginTurnOff()
{
	if(turningOff || p_wantedUpscaler != p_crt) return false;

	turningOff = true;
	turnOffBegin = SDL_GetTicks();

	// The pointer is no part of the picture, and would stay behind alone over
	// the dark tube. Emscripten's SDL_ShowCursor(0) hides nothing in a window
	// and asks for a pointer lock in fullscreen, so there the page does it.
#ifdef __EMSCRIPTEN__
	EM_ASM({ document.documentElement.style.cursor = 'none'; });
#else
	SDL_ShowCursor(0);
#endif
	return true;
}

float Engine::getTurnOffProgress() const
{
	if(!turningOff) return 0.0f;

	const float elapsed = 0.001f * static_cast<float>(SDL_GetTicks() - turnOffBegin);
	return min(elapsed / U_Crt::TURN_OFF_SECONDS, 1.0f);
}

void Engine::drawOverlays()
{
	if(p_muteIconTexture && getEffectiveSoundVolume() == 0.0f && getEffectiveMusicVolume() == 0.0f &&
	   getEffectiveMenuMusicVolume() == 0.0f)
	{
		renderSprite(p_muteIconTexture, Vec2i(5, 5),
					 muteIconPositionOnTexture, muteIconSize, Vec4f(1.0f, 1.0f, 1.0f, 0.75f));
	}

	if(p_recordingIconTexture && p_videoRecorder &&
	   ((getExactTimeMS() - recordingStartTime) / 500) % 2)
	{
		renderSprite(p_recordingIconTexture, Vec2i(screenSize.x - recordingIconSize.x - 5, 5),
					 recordingIconPositionOnTexture, recordingIconSize, Vec4f(1.0f, 1.0f, 1.0f, 0.75f));
	}

	if(performanceShown) drawPerformance();
}

// What the last few hundred frames cost, along the bottom (-perf): the one way
// to read them on a phone, where the strip lands in a screenshot; a desktop
// harness reads the test hook instead. Built after render() and before the
// present, so building it counts in neither r: nor p: but in ms:; its one draw
// (5.16 against 6.16 in the menu, the strip and the text sharing an atlas
// page) counts in draws:, and is issued at the flush that opens the present,
// so in p:. At the bottom it covers the status bar; at the top it would cover
// the toasts, which pass once and report faults.
void Engine::drawPerformance()
{
	// The small font on one line: this stands over the game while the game is
	// what is being measured.
	Font* p_font = GUI::inst().getToolTipFont();
	if(!p_font) return;

	// The frame rate off the interval and the rest off the work: the two
	// differ whenever something else sets the pace, which in the browser
	// requestAnimationFrame always does.
	const float interval = frameStats.getPercentile(FrameStats::FS_INTERVAL, 50);
	// perf.md has the grammar and the thresholds. The budget is the logic
	// rate. late: counts intervals over two ticks, since the loop aims at
	// exactly one (the SDL_Delay at the foot of mainLoop) and timer
	// granularity alone trips a one-tick threshold: 277 of 512 menu frames,
	// none dropped. slow: counts work over one tick. stall: counts work over
	// 500 ms, what Emscripten's OpenAL schedules ahead (raised in init()), a
	// hole in the music in the browser only. The line fits at its widest:
	// 633 px of 640 under -flushall on a slow machine.
	const float budget = static_cast<float>(logicRate);
	char line[160];
	snprintf(line, sizeof(line),
			 "fps:%.0f 50/95/max(%u): ms:%.1f/%.1f/%.1f draws:%.0f/%.0f/%.0f"
			 " r:%.1f u:%.1f p:%.1f s:%.1f late:%u slow:%u stall:%u",
			 interval > 0.0f ? 1000.0f / interval : 0.0f,
			 frameStats.getCount(),
			 frameStats.getPercentile(FrameStats::FS_TOTAL, 50),
			 frameStats.getPercentile(FrameStats::FS_TOTAL, 95),
			 frameStats.getPercentile(FrameStats::FS_TOTAL, 100),
			 frameStats.getPercentile(FrameStats::FS_DRAWS, 50),
			 frameStats.getPercentile(FrameStats::FS_DRAWS, 95),
			 frameStats.getPercentile(FrameStats::FS_DRAWS, 100),
			 frameStats.getPercentile(FrameStats::FS_RENDER, 50),
			 frameStats.getPercentile(FrameStats::FS_UPDATE, 50),
			 frameStats.getPercentile(FrameStats::FS_PRESENT, 50),
			 frameStats.getPercentile(FrameStats::FS_SWAP, 50),
			 frameStats.getCountOver(FrameStats::FS_INTERVAL, 2.0f * budget),
			 frameStats.getCountOver(FrameStats::FS_TOTAL, budget),
			 frameStats.getCountOver(FrameStats::FS_TOTAL, 500.0f));

	// The strip is as wide as the line and no wider.
	Vec2i dimensions;
	p_font->measureText(line, &dimensions, 0);
	const int height = p_font->getLineHeight() + 4;
	const int top = screenSize.y - height;

	Renderer::inst().setBlend(BM_NORMAL);
	Renderer::inst().rect(Vec2f(0.0f, static_cast<float>(top)),
						  Vec2f(static_cast<float>(dimensions.x + 8), static_cast<float>(screenSize.y)),
						  Vec4f(0.0f, 0.0f, 0.0f, 0.7f));

	p_font->renderText(line, Vec2i(4, top + 2), Vec4f(1.0f, 1.0f, 1.0f, 1.0f));
}

bool Engine::encodeFrame(std::vector<uchar>* p_pngOut)
{
	// Always the internal 640x480 frame: the filter and the black bars are
	// display settings and do not belong in the file.
	const Vec2i shotSize(screenSize);

	// GL_RGBA, the one combination WebGL 1 also allows. Only the three colour
	// channels reach the file (img_save.h), and the encoder flips the rows.
	std::vector<uchar> pixels(static_cast<size_t>(shotSize.x) * shotSize.y * 4);
	// Bound here, not assumed: the main loop's callers have it bound already,
	// but one from anywhere else (the test hook's frozen frame) would read
	// whatever attachment stands bound. It also puts back the 640x480
	// viewport this read assumes.
	bindFrameBuffer();
	readFrame(&pixels[0]);

	if(!encodePNG(&pixels[0], shotSize, 4, 3, true, p_pngOut))
	{
		printfLog("+ ERROR: Could not encode the screenshot.\n");
		return false;
	}

	return true;
}

bool Engine::writeScreenshot(const std::string& path)
{
	// The frame oracle's half of screenshot(): a name the caller chose instead
	// of the dated one, and no sound.
	std::vector<uchar> png;
	if(!encodeFrame(&png)) return false;

	FileSystem& fs = FileSystem::inst();
	File* p_file = fs.openFile(path, FileSystem::FM_WRITE);
	if(!p_file)
	{
		printfLog("+ ERROR: Could not write \"%s\".\n", path.c_str());
		return false;
	}

	const uint numBytes = static_cast<uint>(png.size());
	const bool saved = p_file->write(&png[0], numBytes) == numBytes && p_file->finish();
	fs.closeFile(p_file);
	if(!saved) printfLog("+ ERROR: Could not write \"%s\".\n", path.c_str());
	return saved;
}

// One PNG per atlas page, beside the screenshots, for -perf's Ctrl+Shift+F9. A
// page is read through a framebuffer of its own, the one way every build has:
// GLES and WebGL have no glGetTexImage. Alpha is kept (4 channels to 4, where
// the screenshot writes 3), because what a page shows is where the gaps are,
// and an opaque black hole looks like a picture that failed to upload.
void Engine::writeAtlasPages()
{
	TextureAtlas& atlas = TextureAtlas::inst();
	const int pageCount = atlas.getPageCount();
	const int edge = atlas.getPageEdge();
	if(pageCount <= 0 || edge <= 0)
	{
		printfLog("> INFO: There is no atlas page to write.\n");
		return;
	}

	char dateTime[256];
	const time_t t = ::time(0);
	strftime(dateTime, 256, "%Y-%m-%d@%H-%M-%S", localtime(&t));

	std::vector<uchar> pixels(static_cast<size_t>(edge) * edge * 4);
	for(int page = 0; page < pageCount; page++)
	{
		const uint pageID = atlas.getPageID(page);
		if(!pageID) continue;

		GLenum status = GL_FRAMEBUFFER_COMPLETE_EXT;
		{
			Renderer::DirectGL direct;
			uint readFrameBuffer = 0;
			glExtGenFramebuffers(1, &readFrameBuffer);
			glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, readFrameBuffer);
			glExtFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
									  GL_TEXTURE_2D, pageID, 0);
			status = glExtCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
			if(status == GL_FRAMEBUFFER_COMPLETE_EXT)
				glReadPixels(0, 0, edge, edge, GL_RGBA, GL_UNSIGNED_BYTE, &pixels[0]);
			glExtBindFramebuffer(GL_FRAMEBUFFER_EXT, 0);
			glExtDeleteFramebuffers(1, &readFrameBuffer);
		}
		if(status != GL_FRAMEBUFFER_COMPLETE_EXT)
		{
			printfLog("+ ERROR: Atlas page %d could not be read (status 0x%x).\n",
					  page + 1, static_cast<unsigned>(status));
			continue;
		}

		std::vector<uchar> png;
		// Not flipped, unlike the screenshot: a frame is rasterized under
		// frameBegin's ortho(0, w, h, 0), so its first row read back is the
		// picture's last, but a page was never rasterized - uploadPadded()
		// wrote its rows top down, and they come back top row first.
		if(!encodePNG(&pixels[0], Vec2i(edge, edge), 4, 4, false, &png))
		{
			printfLog("+ ERROR: Could not encode atlas page %d.\n", page + 1);
			continue;
		}

		char name[512] = "";
		sprintf(name, "%s_atlas_%d.png", dateTime, page + 1);

#ifdef __EMSCRIPTEN__
		// Where the screenshot goes, and for its reason: there is no directory
		// in the browser this would belong in.
		char downloadName[512] = "";
		sprintf(downloadName, "blocks5_%s", name);
		WebTransfer::downloadBytes(&png[0], static_cast<uint>(png.size()), downloadName);
		printfLog("> INFO: Atlas page %d of %d offered as \"%s\".\n", page + 1, pageCount, downloadName);
#else
		FileSystem& fs = FileSystem::inst();
		const std::string path = fs.getAppHomeDirectory() + "screenshots/" + name;
		File* p_file = fs.openFile(path, FileSystem::FM_WRITE);
		if(!p_file)
		{
			printfLog("+ ERROR: Could not write \"%s\".\n", path.c_str());
			continue;
		}
		const uint numBytes = static_cast<uint>(png.size());
		const bool saved = p_file->write(&png[0], numBytes) == numBytes && p_file->finish();
		fs.closeFile(p_file);
		if(saved) printfLog("> INFO: Atlas page %d of %d written to \"%s\".\n", page + 1, pageCount, path.c_str());
		else printfLog("+ ERROR: Could not write \"%s\".\n", path.c_str());
#endif
	}

	// The game's own target back: the read bound a framebuffer over it, and the
	// rest of this frame expects the one the frame is being drawn into.
	bindFrameBuffer();
}

bool Engine::screenshot()
{
	std::vector<uchar> png;
	if(!encodeFrame(&png)) return false;

	char screenshotDateTime[256];
	const time_t t = ::time(0);
	strftime(screenshotDateTime, 256, "%Y-%m-%d@%H-%M-%S", localtime(&t));

#ifdef __EMSCRIPTEN__
	// In the browser the picture goes straight to the downloads: IndexedDB
	// holds the saves, and a picture there would fill the player's quota with
	// something they never see again.
	char downloadName[512] = "";
	sprintf(downloadName, "blocks5_%s.png", screenshotDateTime);
	WebTransfer::downloadBytes(&png[0], static_cast<uint>(png.size()), downloadName);
	return true;
#else
	FileSystem& fs = FileSystem::inst();
	std::string filename;
	for(uint no = 1; true; no++)
	{
		char temp[512] = "";
		if(no == 1) sprintf(temp, "%s.png", screenshotDateTime);
		else sprintf(temp, "%s_%02d.png", screenshotDateTime, no);
		filename = fs.getAppHomeDirectory() + "screenshots/" + temp;
		if(!fs.fileExists(filename)) break;
	}

	File* p_file = fs.openFile(filename, FileSystem::FM_WRITE);
	if(!p_file)
	{
		printfLog("+ ERROR: Could not write \"%s\".\n", filename.c_str());
		return false;
	}

	const uint numBytes = static_cast<uint>(png.size());
	const bool saved = p_file->write(&png[0], numBytes) == numBytes && p_file->finish();
	fs.closeFile(p_file);
	if(!saved) printfLog("+ ERROR: Could not write \"%s\".\n", filename.c_str());
	return saved;
#endif
}

void Engine::renderSprite(const Vec2f& position,
						  const Vec2i& positionOnTexture,
						  const Vec2i& size,
						  const Vec4f& color,
						  bool mirrorX,
						  float rotation,
						  float scaling)
{
	// The quad runs from -halfSize to otherHalf, which differ for an odd size:
	// halving both would draw an odd sprite a pixel short while its uv still
	// spanned every texel, resampling a row away (at 39x39, texel 19). The
	// centre stays truncated, which keeps the corners on whole pixels; an odd
	// sprite then rotates about a point half a pixel off its middle.
	const Vec2i halfSize(size / 2);
	const Vec2i otherHalf(size - halfSize);

	// Mirroring swaps the u coordinates rather than scaling x by -1, which
	// would also reflect an odd quad's footprint and move it a pixel left.
	const int u0 = positionOnTexture.x + (mirrorX ? size.x : 0);
	const int u1 = positionOnTexture.x + (mirrorX ? 0 : size.x);
	const int v0 = positionOnTexture.y;
	const int v1 = positionOnTexture.y + size.y;

	Renderer::inst().sprite(position, halfSize, otherHalf, u0, u1, v0, v1, color, rotation, scaling);
}

void Engine::enableFlushAll()
{
	Renderer::inst().setFlushAll(true);
}

void Engine::renderSprite(Texture* p_sprite,
						  const Vec2f& position,
						  const Vec2i& positionOnTexture,
						  const Vec2i& size,
						  const Vec4f& color,
						  bool mirrorX,
						  float rotation,
						  float scaling)
{
	Renderer::inst().setTexture(p_sprite->ref());
	renderSprite(position, positionOnTexture, size, color, mirrorX, rotation, scaling);
}

void Engine::renderSprites(const Sprites& sprites,
						   const Vec4f& color)
{
	if(sprites.getTeleporting() != 0.0f)
	{
		TeleportSpiral(sprites.getTeleporting()).renderSprites(sprites, color);
		return;
	}

	const int numSprites = sprites.getCount();
	for(int i = 0; i < numSprites; i++)
	{
		const Sprite& sprite = sprites[i];
		renderSprite(sprite.offset,
					 sprite.positionOnTexture,
					 sprite.size,
					 color * sprite.color,
					 sprite.mirrorX,
					 sprite.rotation);
	}
}

SoundInstance* Engine::playSound(const std::string& filename,
								 bool loop,
								 float pitchSpectrum,
								 int priority,
								 bool forceCreation,
								 float pitch)
{
	if(!filename.length()) return 0;

	Sound* p_sound = Manager<Sound>::inst().request(filename);
	if(p_sound)
	{
		// The spread is drawn whether or not an instance comes:
		// Sound::createInstance drops a one-shot within 10 ms of wall time of
		// the same sound, and a draw behind that would make the level's random
		// sequence depend on how the machine bunched its ticks.
		const float spread = pitchSpectrum != 0.0f ? 1.0f + random(-pitchSpectrum, pitchSpectrum) : 1.0f;

		SoundInstance* p_inst = p_sound->createInstance(forceCreation);
		p_sound->release();

		if(p_inst)
		{
			// set the pitch, before play() so no part of it plays at another
			if(pitch * spread != 1.0f) p_inst->setPitch(pitch * spread);

			// set the priority
			p_inst->setPriority(priority);

			// play
			p_inst->play(loop);
		}

		return p_inst;
	}

	return 0;
}

void Engine::registerGameState(GameState* p_gs)
{
	gameStates[p_gs->getName()] = p_gs;
}

GameState* Engine::findGameState(const std::string& gs)
{
	std::unordered_map<std::string, GameState*>::const_iterator i = gameStates.find(gs);
	if(i == gameStates.end()) return 0;
	else return i->second;
}

void Engine::setGameState(const std::string& gs,
						  const ParameterBlock& context)
{
	this->context = context;
	GameState* p_newGS = findGameState(gs);

	// the current state loses the focus
	p_stateToLoseFocus = getGameState();

	// leave all states
	while(!currentGameStates.empty())
	{
		GameState* p_gs = currentGameStates.top();
		statesToBeLeft.push_back(p_gs);
		currentGameStates.pop();
	}

	if(p_newGS)
	{
		// enter the new state
		currentGameStates.push(p_newGS);
		p_stateToBeEntered = p_newGS;
		p_stateToGetFocus = p_newGS;
	}
}

void Engine::pushGameState(const std::string& gs,
						   const ParameterBlock& context)
{
	this->context = context;
	GameState* p_newGS = findGameState(gs);

	// the current state loses the focus
	GameState* p_currentGS = getGameState();
	if(p_currentGS) p_stateToLoseFocus = p_currentGS;

	// enter the new state
	currentGameStates.push(p_newGS);
	p_stateToBeEntered = p_newGS;
	p_stateToGetFocus = p_newGS;
}

GameState* Engine::popGameState(const ParameterBlock& context)
{
	GameState* p_currentGS = getGameState();
	if(p_currentGS)
	{
		// leave the current state
		currentGameStates.pop();
		GameState* p_newGS = getGameState();
		p_stateToLoseFocus = p_currentGS;
		statesToBeLeft.push_back(p_currentGS);

		// the new state gets the focus
		if(p_newGS) p_stateToGetFocus = p_newGS;
	}

	return p_currentGS;
}

GameState* Engine::getGameState()
{
	if(currentGameStates.empty()) return 0;
	else return currentGameStates.top();
}

void Engine::processGameStateChanges()
{
	const bool changing = p_stateToLoseFocus || p_stateToBeEntered ||
						  p_stateToGetFocus || !statesToBeLeft.empty();

	// carry out the state change
	if(p_stateToLoseFocus) p_stateToLoseFocus->onLoseFocus();
	while(!statesToBeLeft.empty())
	{
		statesToBeLeft.front()->onLeave(context);
		statesToBeLeft.erase(statesToBeLeft.begin());
	}

	if(p_stateToBeEntered) p_stateToBeEntered->onEnter(context);
	if(p_stateToGetFocus) p_stateToGetFocus->onGetFocus();

	p_stateToBeEntered = p_stateToGetFocus = p_stateToLoseFocus = 0;

	// An edge belongs to the state that ran when it was measured, not to one
	// entered in this tick after updateActions() ran. Otherwise one press does
	// two things: F5 plays in the editor, which pushes GS_Game, whose first
	// onUpdate() in the same tick would restart the level at once. Return,
	// which starts in the level selection and saves at the hotel, likewise.
	if(changing) clearActionEdges();
}

void Engine::playMusic(const std::string& filename,
					   float loopBegin,
					   bool menuMusic)
{
	// Does the music have to change?
	if(currentMusicFilename != filename)
	{
		stopMusic();

		currentMusicFilename = filename;

		if(!filename.empty() && hasSound())
		{
			// load the new music
			p_currentMusic = Manager<StreamedSound>::inst().request(filename);
			if(p_currentMusic)
			{
				p_currentMusic->setMenuMusic(menuMusic);
				if(menuMusic)
				{
					// resume where music was last stopped
					std::unordered_map<std::string, uint>::const_iterator it = musicStoppedAt.find(filename);
					if(it != musicStoppedAt.end()) p_currentMusic->seekStream(it->second);
				}

				// The loop begin before play(), which starts the decoder
				// thread that reads it.
				p_currentMusic->setLoopBegin(loopBegin);
				p_currentMusic->setVolume(0.0f);
				p_currentMusic->play(loopBegin != -1.0f);
				p_currentMusic->slideVolume(1.0f, 0.02f);
			}
			else
			{
				// Names the bare filename: for a campaign the full path leads
				// through the archive and its password.
				const std::string::size_type slash = filename.find_last_of('/');
				showToast(TOAST_ERROR, localizeString("$ERROR_MUSIC_MISSING") + " \"" +
									   (slash == std::string::npos ? filename : filename.substr(slash + 1)) + "\"");
			}
		}
	}
	// The same file asked for as the other kind plays on at that one's volume.
	else if(p_currentMusic) p_currentMusic->setMenuMusic(menuMusic);
}

void Engine::stopMusic()
{
	if(p_currentMusic)
	{
		// remember where the music was stopped (more or less, this just asks
		// the audio stream's read cursor)
		musicStoppedAt[currentMusicFilename] = p_currentMusic->tellStream();

		p_currentMusic->slideVolume(-1.0f, 0.02f);
		p_currentMusic = 0;
	}

	currentMusicFilename = "";
}

const StreamedSound* Engine::getCurrentMusic() const
{
	return p_currentMusic;
}

bool Engine::isKeyDown(SDLKey key) const
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return false;
	return keyData[key] & 1 ? true : false;
}

bool Engine::wasKeyPressed(SDLKey key) const
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return false;
	return keyData[key] & 2 ? true : false;
}

void Engine::consumeKeyPress(SDLKey key)
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return;
	keyData[key] &= ~2;
}

bool Engine::wasKeyReleased(SDLKey key) const
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return false;
	return keyData[key] & 4 ? true : false;
}

namespace
{
	// The engine's own actions, which work in every state and over whatever
	// a state is showing: a press of theirs is never the game state's to take
	// (Engine::update), so F11 photographs the pause and F1 mutes it without
	// ending it. main.cpp registers them.
	const char* const ENGINE_ACTIONS[] =
	{
		"$A_TOGGLE_MUTE", "$A_CAPTURE_SCREENSHOT", "$A_TOGGLE_CAPTURE_VIDEO"
	};

	bool isEngineAction(const std::string& name)
	{
		for(size_t i = 0; i < sizeof(ENGINE_ACTIONS) / sizeof(ENGINE_ACTIONS[0]); i++)
		{
			if(name == ENGINE_ACTIONS[i]) return true;
		}
		return false;
	}

	// A table and not a switch: Emscripten's headers define SDLK_LSUPER as
	// SDLK_LMETA, and two equal case labels do not compile.
	const int MODIFIER_KEYS[] =
	{
		SDLK_LSHIFT, SDLK_RSHIFT, SDLK_LCTRL, SDLK_RCTRL, SDLK_LALT, SDLK_RALT,
		SDLK_LMETA, SDLK_RMETA, SDLK_LSUPER, SDLK_RSUPER, SDLK_MODE
	};

	bool isModifierKey(int key)
	{
		for(size_t i = 0; i < sizeof(MODIFIER_KEYS) / sizeof(MODIFIER_KEYS[0]); i++)
		{
			if(key == MODIFIER_KEYS[i]) return true;
		}
		return false;
	}
}

bool Engine::wasGameKeyPressed() const
{
	for(int key = 0; key < NUM_KEY_SLOTS; key++)
	{
		if(!(keyData[key] & 2)) continue;

		// A keyboard key's virtual key is its own key code.
		bool bound = false;
		bool engineKey = false;
		for(size_t i = 0; i < actionsVector.size(); i++)
		{
			const Action& action = *actionsVector[i];
			if(action.primary != key && action.secondary != key) continue;
			bound = true;
			if(isEngineAction(action.name)) engineKey = true;
		}

		// A modifier counts only where the player made it a command. Shift and
		// Ctrl are bound to the bombs; Alt and the Windows key are bound to
		// nothing and belong to the system's chords - Alt+Return, Alt+Tab -
		// so that toggling the fullscreen does not end the pause.
		if(engineKey || (!bound && isModifierKey(key))) continue;
		return true;
	}

	return false;
}

bool Engine::wasAnyButtonPressed() const
{
	for(int i = 0; i < NUM_KEY_SLOTS; i++) if(buttonData[i] & 2) return true;
	return false;
}

void Engine::setKeyDown(SDLKey key,
						bool status)
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return;
	if(status) keyData[key] |= 1;
	else keyData[key] &= ~1;
}

void Engine::setKeyPressed(SDLKey key,
						   bool status)
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return;
	if(status) keyData[key] |= 2;
	else keyData[key] &= ~2;
}

void Engine::setKeyReleased(SDLKey key,
							bool status)
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return;
	if(status) keyData[key] |= 4;
	else keyData[key] &= ~4;
}

void Engine::setKeyData(SDLKey key,
						int data)
{
	if(key < 0 || key >= NUM_KEY_SLOTS) return;
	keyData[key] = data;
}

bool Engine::isButtonDown(uint button) const
{
	if(button >= NUM_KEY_SLOTS) return false;
	return buttonData[button] & 1 ? true : false;
}

bool Engine::wasButtonPressed(uint button) const
{
	if(button >= NUM_KEY_SLOTS) return false;
	return buttonData[button] & 2 ? true : false;
}

bool Engine::wasButtonReleased(uint button) const
{
	if(button >= NUM_KEY_SLOTS) return false;
	return buttonData[button] & 4 ? true : false;
}

bool Engine::wasFingerPress() const
{
	return fingerPress;
}

bool Engine::wasPenPress() const
{
	return penPress;
}

void Engine::noteButtonMessage(bool finger,
							   bool pen)
{
	if(finger) logFingerPress();
	fingerPending = finger;
	penPending = pen;
}

void Engine::logFingerPress()
{
	// Once, so that a log says whether this machine marks a finger's press
	// at all - under Windows the one sign of that apart from how taps land.
	static bool logged = false;
	if(!logged)
	{
		printfLog("A finger's press: touches get a reach from here on.\n");
		logged = true;
	}
}

void Engine::queueInput(const SDL_Event& event,
						Uint32 time)
{
	// Never later than now, nor earlier than what is queued already: the
	// queue is played out in its order, and a time out of it would hold back
	// what stands behind it or let it through ahead of its moment.
	const Uint32 now = SDL_GetTicks();
	if(static_cast<Sint32>(time - now) > 0) time = now;
	if(!inputQueue.empty() && static_cast<Sint32>(time - inputQueue.back().time) < 0)
		time = inputQueue.back().time;

	TimedInput input;
	input.event = event;
	input.time = time;
	input.finger = false;
	input.pen = false;
	input.cancelled = false;
	if(event.type == SDL_MOUSEBUTTONDOWN &&
	   (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT))
	{
		input.finger = fingerPending;
		input.pen = penPending;
		fingerPending = false;
		penPending = false;
	}
	inputQueue.push_back(input);
}

Uint32 Engine::getInputTime() const
{
	return inputTime;
}

bool Engine::isKeyHeld(SDLKey key) const
{
	return key >= 0 && key < NUM_KEY_SLOTS && keyHeld[key];
}

void Engine::replayInput(Uint32 until)
{
	// What changed so far, a button as NUM_KEY_SLOTS on top of its number.
	std::vector<int> changed;
	bool buttonChanged = false;
	while(!inputQueue.empty())
	{
		const TimedInput& next = inputQueue.front();
		if(static_cast<Sint32>(next.time - until) > 0) break;

		// One change of a key or a button a tick, or a press and its release
		// would land in one and the tick would see neither held - the very
		// thing this is for. A repeat changes nothing, nor does a key that is
		// no key (a character the touch keyboard sends), and the wheel's notch
		// is a press and a release at once. A motion after a button changed
		// waits as well: the tick reads the cursor once, and that has to be
		// where the press or the release was.
		int changes = -1;
		const SDL_Event& event = next.event;
		if(event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
		{
			const int key = event.key.keysym.sym;
			if(key > SDLK_UNKNOWN && key < NUM_KEY_SLOTS && (event.type == SDL_KEYUP || !keyHeld[key]))
				changes = key;
		}
		else if(event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP)
		{
			if(event.button.button != SDL_BUTTON_WHEELUP && event.button.button != SDL_BUTTON_WHEELDOWN)
				changes = NUM_KEY_SLOTS + event.button.button;
		}
		else if(event.type == SDL_MOUSEMOTION && buttonChanged) break;
		if(changes >= 0)
		{
			if(std::find(changed.begin(), changed.end(), changes) != changed.end()) break;
			changed.push_back(changes);
			if(changes >= NUM_KEY_SLOTS) buttonChanged = true;
		}

		// Off the queue first: what it sets off can queue more.
		const TimedInput input = next;
		inputQueue.pop_front();
		applyInput(input);
	}
}

void Engine::drainInput()
{
	while(!inputQueue.empty())
	{
		const TimedInput input = inputQueue.front();
		inputQueue.pop_front();
		applyInput(input);
	}
}

#ifdef __EMSCRIPTEN__
Engine::TimedInput* Engine::lastQueuedLeftButton(Uint32 type)
{
	if(inputQueue.empty()) return 0;
	TimedInput& last = inputQueue.back();
	return last.event.type == type && last.event.button.button == SDL_BUTTON_LEFT ? &last : 0;
}
#endif

void Engine::applyInput(const TimedInput& input)
{
	const SDL_Event& event = input.event;
	switch(event.type)
	{
	// Braced, so the locals do not cross the next case label.
	case SDL_KEYDOWN:
		{
		// A repeat (SDL's, 140/60 ms, or the browser's own) is a key-down for
		// a key nobody released, not a new press. Decided before the two
		// combinations below, which are commands too: a held Alt+Return would
		// otherwise toggle the fullscreen every 60 ms. keyHeld is set here,
		// keyData further down, so a swallowed combination never reaches
		// wasKeyPressed().
		const int keySlot = event.key.keysym.sym;
		const bool inRange = keySlot >= 0 && keySlot < NUM_KEY_SLOTS;
		const bool repeat = inRange && keyHeld[keySlot];
		if(inRange) keyHeld[keySlot] = true;
		if(inRange && !repeat) keyPressNumber[keySlot] = ++numPresses;

		// Alt as the event says, or as what was played out before it left it:
		// the browser's SDL does not always say.
		const bool alt = (event.key.keysym.mod & KMOD_ALT) || isKeyHeld(SDLK_LALT) || isKeyHeld(SDLK_RALT);

#ifndef __EMSCRIPTEN__
		// Alt+F4 has to quit the game. SDL's windib window procedure treats
		// WM_SYSKEYDOWN as an ordinary key press and returns 0; DefWindowProc
		// never sees it.
		if(event.key.keysym.sym == SDLK_F4 && alt)
		{
			if(!repeat)
			{
				SDL_Event quitEvent;
				quitEvent.type = SDL_QUIT;
				SDL_PushEvent(&quitEvent);
			}
			break;
		}
#endif
		// Alt+Return toggles the fullscreen and is swallowed, so the game
		// never sees a bare Return. Either Enter key counts. Not while the
		// tube goes dark, when the game takes no more commands but a quit.
		if(isReturnKey(event.key.keysym.sym) && alt)
		{
			swallowedReturn = true;
#ifndef __EMSCRIPTEN__
			if(!repeat && !turningOff) toggleFullScreen();
#endif
			break;
		}

		if(inRange)
		{
			// The press bit only on a fresh press: a repeat in a later tick
			// would read as a new one, and an Escape held a fifth of a second
			// would close the options dialog and then quit - consumeKeyPress()
			// covers only the same tick.
			if(!repeat) keyData[keySlot] |= 2;
			keyData[keySlot] |= 1;
		}
		// Repeats are queued all the same, flagged: a text field wants them,
		// a command skips them.
		{
			QueuedKeyEvent queued = { event.key, repeat };
			keyEventQueue.push(queued);
		}
		}
		break;
	case SDL_KEYUP:
		// Before every special case: keyHeld describes the keyboard, and the
		// swallowed Alt+Return leaves early.
		if(event.key.keysym.sym >= 0 && event.key.keysym.sym < NUM_KEY_SLOTS)
			keyHeld[event.key.keysym.sym] = false;

		// Do not hang it off the modifier: releasing Alt before Return would
		// otherwise leave a release without a press.
		if(isReturnKey(event.key.keysym.sym) && swallowedReturn)
		{
			swallowedReturn = false;
			break;
		}
		if(event.key.keysym.sym >= 0 && event.key.keysym.sym < NUM_KEY_SLOTS)
		{
			keyData[event.key.keysym.sym] &= ~1;
			keyData[event.key.keysym.sym] |= 4;
		}
		{
			QueuedKeyEvent queued = { event.key, false };
			keyEventQueue.push(queued);
		}
		break;
	case SDL_MOUSEBUTTONDOWN:
		// The position here too: a finger lands with no motion event before
		// it, only the SDL_MOUSEBUTTONDOWN Emscripten's SDL makes of
		// touchstart.
		cursorPosition = Vec2i(event.button.x, event.button.y);
		if(event.button.button < NUM_KEY_SLOTS)
			buttonData[event.button.button] |= (1 | 2);
		if(event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT)
		{
			if(input.finger) fingerPress = true;
			if(input.pen) penPress = true;
#ifdef BLOCKS5_TEST_HOOKS
			// The harness has no finger: B5_FINGER makes every press one.
			if(TestHooks::fingerScale() > 0.0f) fingerPress = true;
#endif
		}
		break;
	case SDL_MOUSEBUTTONUP:
		cursorPosition = Vec2i(event.button.x, event.button.y);
		if(event.button.button < NUM_KEY_SLOTS)
		{
			buttonData[event.button.button] &= ~1;
			// A touch the browser cancelled lifts with no release
			// (mainLoopIteration).
			if(!input.cancelled) buttonData[event.button.button] |= 4;
		}
		break;
	case SDL_MOUSEMOTION:
		cursorPosition = Vec2i(event.motion.x, event.motion.y);
		break;
	}
}

float Engine::getReferencePixelScale() const
{
#ifdef BLOCKS5_TEST_HOOKS
	if(TestHooks::fingerScale() > 0.0f) return TestHooks::fingerScale();
#endif

	int x, y, w, h;
	computePresentRect(x, y, w, h);
	if(w <= 0) return 1.0f;

	// Window pixels per reference pixel, asked rather than assumed. Under
	// Windows the window's DPI over 96: 96 for a program that declares no DPI
	// awareness, which this one does not, so one - and the display's own
	// scale where a compatibility setting overrides that and hands the window
	// real pixels. GetDpiForWindow is Windows 10's; before it the screen's
	// DPI, which is 96 as well to a window Windows scales and the real one to
	// a window it does not. In the browser the drawing buffer's pixels per
	// CSS pixel, which b5_fitCanvas (pre.js) keeps at one, so that a buffer
	// sized in device pixels changes nothing here either.
	float windowPixels = 1.0f;
#ifdef _WIN32
	typedef UINT (WINAPI* GetDpiForWindowFunction)(HWND);
	static const GetDpiForWindowFunction p_getDpiForWindow = reinterpret_cast<GetDpiForWindowFunction>(
		reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow")));
	if(p_getDpiForWindow)
	{
		SDL_SysWMinfo info;
		SDL_VERSION(&info.version);
		if(SDL_GetWMInfo(&info) && info.window)
		{
			const UINT dpi = p_getDpiForWindow(info.window);
			if(dpi > 0) windowPixels = static_cast<float>(dpi) / 96.0f;
		}
	}
	else if(HDC screen = GetDC(0))
	{
		const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
		ReleaseDC(0, screen);
		if(dpi > 0) windowPixels = static_cast<float>(dpi) / 96.0f;
	}
#endif
#ifdef __EMSCRIPTEN__
	windowPixels = static_cast<float>(EM_ASM_DOUBLE({
		var c = Module['canvas'];
		if (!c) return 1;
		var r = c.getBoundingClientRect();
		return r.width > 0 ? c.width / r.width : 1;
	}));
#endif

	return windowPixels * static_cast<float>(screenSize.x) / static_cast<float>(w);
}

bool Engine::getKeyEvent(SDL_KeyboardEvent* p_out, bool* p_repeat)
{
	if(keyEventQueue.empty()) return false;
	else
	{
		*p_out = keyEventQueue.front().event;
		if(p_repeat) *p_repeat = keyEventQueue.front().repeat;
		keyEventQueue.pop();
		return true;
	}
}

bool Engine::isGUIFocused()
{
	return GUI::inst().getFocusElement() != GUI::inst().getRoot();
}

void Engine::unfocusGUI()
{
	GUI::inst().setFocusElement(0);
}

const std::unordered_map<std::string, Action*>& Engine::getActions() const
{
	return actions;
}

const std::vector<Action*>& Engine::getActionsVector() const
{
	return actionsVector;
}

int Engine::getKeyboardVK(SDLKey key) const
{
	return key;
}

const std::string& Engine::getVKId(int vk) const
{
	static const std::string empty;
	if(vk < 0 || vk >= static_cast<int>(virtualKeys.size())) return empty;
	return virtualKeys[vk].id;
}

int Engine::getVKFromId(const std::string& id) const
{
	if(id.empty()) return -1;

	for(uint i = 0; i < virtualKeys.size(); i++)
	{
		if(virtualKeys[i].id == id) return static_cast<int>(i);
	}

	// Unknown - a joystick that is not connected right now, say. Leaving it
	// unbound is better than a number picked on the off chance.
	return -1;
}

Action* Engine::registerAction(const std::string& name,
							   int primary,
							   int secondary)
{
	Action* p_action = new Action;
	p_action->name = name;
	p_action->primary = primary;
	p_action->secondary = secondary;
	p_action->tertiary = -1;
	p_action->repeats = true;
	p_action->delay = 240;
	p_action->interval = 80;
	p_action->data = 0;
	p_action->countDown = 0;
	p_action->resetNumber = 0;
	p_action->pressNumber = 0;
	p_action->waiting = false;
	p_action->defaultPrimary = primary;
	p_action->defaultSecondary = secondary;

	actionsVector.push_back(p_action);
	actions[name] = p_action;

	return p_action;
}

void Engine::changeAction(const std::string& name,
						  int primary,
						  int secondary)
{
	Action* p_action = getAction(name);
	if(!getAction(name)) return;

	p_action->primary = primary;
	p_action->secondary = secondary;

	// The new key is usually still down, having just been pressed to bind it;
	// without this the next updateActions() would see an edge and fire.
	syncActionDown(*p_action);
}

Action* Engine::getAction(const std::string& name) const
{
	std::unordered_map<std::string, Action*>::const_iterator it = actions.find(name);
	return it == actions.end() ? 0 : it->second;
}

bool Engine::isActionDown(const std::string& name) const
{
	const Action* p_action = getAction(name);
	if(!p_action) return false;
	if(p_action->data & 8) return false;
	return (p_action->data & 1) ? true : false;
}

bool Engine::wasActionPressed(const std::string& name) const
{
	const Action* p_action = getAction(name);
	if(!p_action) return false;
	if(p_action->data & 8) return false;
	return (p_action->data & 2) ? true : false;
}

bool Engine::wasActionReleased(const std::string& name) const
{
	const Action* p_action = getAction(name);
	return p_action ? ((p_action->data & 4) ? true : false) : false;
}

bool Engine::getEarlyTurn(EarlyTurn* p_turnOut) const
{
	Action* p_newer = 0;
	for(size_t i = 0; i < actionsVector.size(); i++)
	{
		Action* p_action = actionsVector[i];
		if(p_action->resetsActions.empty() || !(p_action->data & 1)) continue;
		if(!p_newer || p_action->pressNumber > p_newer->pressNumber) p_newer = p_action;
	}
	if(!p_newer || !p_newer->waiting) return false;

	Action* p_older = 0;
	for(size_t i = 0; i < p_newer->resetsActions.size(); i++)
	{
		Action* p_action = getAction(p_newer->resetsActions[i]);
		if(!p_action || !(p_action->data & 1)) continue;
		if(!p_older || p_action->pressNumber > p_older->pressNumber) p_older = p_action;
	}
	if(!p_older) return false;

	// The older one is held back, but its repeat counts on and is the beat he
	// walks to.
	p_turnOut->p_newer = p_newer;
	p_turnOut->p_older = p_older;
	p_turnOut->pressed = (p_newer->data & 16) != 0;
	p_turnOut->newerFires = (p_newer->data & 2) != 0;
	p_turnOut->olderFires = (p_older->data & 2) != 0;
	return true;
}

void Engine::endEarlyTurn(Action& newer)
{
	newer.waiting = false;
	// The press this step answers may still be in the buffer, and then it has
	// not reset the others yet.
	if(!newer.buffered.empty()) newer.buffered.erase(newer.buffered.begin());
	resetOpposingActions(newer);
	// updateActions() has taken this tick off already.
	newer.countDown = max(newer.countDown, newer.interval - static_cast<int>(logicRate));
}

void Engine::clearEarlyTurns()
{
	for(size_t i = 0; i < actionsVector.size(); i++) actionsVector[i]->waiting = false;
}

// One cell along `axis` (0 for x, 1 for y) toward the cursor, and nothing
// where that axis has already arrived.
static Vec2i dragStep(int axis,
					  const Vec2i& away)
{
	Vec2i step(0, 0);
	if(axis == 0)
	{
		if(away.x) step.x = (away.x < 0) ? -1 : 1;
	}
	else if(away.y) step.y = (away.y < 0) ? -1 : 1;
	return step;
}

// The drag names a cell, not a direction, and holds the four direction keys
// as a finger holds an arrow key, so the action layer applies unchanged
// (input.md). The keys are held, never pulsed: a press during an action's
// repeat countdown is buffered and played out later, so pulsing would walk on
// after the button came up. One axis moves at a time, committed until it runs
// out: a staircase is no faster than two legs, but nobody walks it on the
// keyboard. The game state says whom to steer and whether a leg's way is open
// (getMouseDragCells, canMouseDragStep).
void Engine::updateMouseDrag()
{
	const bool leftButton = isButtonDown(SDL_BUTTON_LEFT);
	const bool rightButton = isButtonDown(SDL_BUTTON_RIGHT);
	const int buttons = (leftButton ? 1 : 0) | (rightButton ? 2 : 0);

	if(!buttons)
	{
		// Every button up ends the drag and clears a block, so that the next
		// press is free to start a new one.
		dragButtons = 0;
		dragAxis = -1;
		dragBlocked = false;
	}

	Vec2i actor, target;
	GameState* p_gs = getGameState();
	const bool steering = buttons && !dragBlocked
						  && p_gs && p_gs->getMouseDragCells(&actor, &target);

	Vec2i step(0, 0);
	if(!steering) dragAxis = -1;
	else
	{
		const Vec2i away = target - actor;
		if(away.isZero()) dragAxis = -1;
		else
		{
			// Latched only once the character has somewhere to go: a hand
			// reaching for both buttons presses one a moment first.
			if(!dragButtons) dragButtons = buttons;

			// A leg begins where there is no axis yet or the one being walked
			// has run out, and it takes whichever is further off.
			int axis = dragAxis;
			if(axis == -1
			   || (axis == 0 && away.x == 0)
			   || (axis == 1 && away.y == 0))
			{
				axis = (abs(away.x) >= abs(away.y)) ? 0 : 1;
			}

			step = dragStep(axis, away);
			if(!p_gs->canMouseDragStep(step))
			{
				// A leg that walks into something is over, and the other axis
				// takes the character round the obstacle. Where that is
				// blocked or arrived too, the drag commands nothing rather
				// than lean on the wall.
				axis = 1 - axis;
				step = dragStep(axis, away);
				if(!p_gs->canMouseDragStep(step)) step = Vec2i(0, 0);
			}

			dragAxis = step.isZero() ? -1 : axis;
		}
	}

	virtualKeys[getMouseDragVK(MOUSE_DRAG_LEFT)].down = step.x < 0;
	virtualKeys[getMouseDragVK(MOUSE_DRAG_RIGHT)].down = step.x > 0;
	virtualKeys[getMouseDragVK(MOUSE_DRAG_UP)].down = step.y < 0;
	virtualKeys[getMouseDragVK(MOUSE_DRAG_DOWN)].down = step.y > 0;

	// What the drag carries was latched when it set off: read live, the tick
	// with only the right button down on the way into a two-button grip would
	// light a bomb the player meant to put down safely.
	const bool carrying = !step.isZero();
	virtualKeys[getMouseDragVK(MOUSE_DRAG_PLANT)].down = carrying && (dragButtons == 2);
	virtualKeys[getMouseDragVK(MOUSE_DRAG_PUT_DOWN)].down = carrying && (dragButtons == 3);
}

int Engine::getMouseDragVK(int which) const
{
	if(which < 0 || which >= NUM_MOUSE_DRAG_VKS) return -1;
	// Not read off virtualKeys: main.cpp asks before init() builds it. The six
	// sit directly behind the keyboard block.
	return static_cast<int>(SDLK_LAST) + which;
}

void Engine::cancelMouseDrag()
{
	dragButtons = 0;
	dragAxis = -1;
	// Blocked, not merely ended: the buttons are still held, and without this
	// the next movement would begin a fresh drag under the open menu.
	dragBlocked = true;
	for(int i = 0; i < NUM_MOUSE_DRAG_VKS; i++)
	{
		virtualKeys[getMouseDragVK(i)].down = false;
	}
}

void Engine::updateVKs()
{
	updateMouseDrag();

	// The keyboard is what the input played out for this tick left held, and
	// not SDL's, which is the keyboard now: a key pressed and let go of in a
	// slow frame is held for the ticks between. The joysticks are polled.
	SDL_JoystickUpdate();

	for(std::vector<VirtualKey>::iterator it = virtualKeys.begin();
		it != virtualKeys.end();
		++it)
	{
		VirtualKey& vk = *it;
		if(vk.device == VK_DEVICE_MOUSE)
		{
			// set by updateMouseDrag() above, not polled
		}
		else if(vk.device == -1)
		{
			// key
			vk.down = vk.key >= 0 && vk.key < NUM_KEY_SLOTS && keyHeld[vk.key];
		}
		else
		{
			// joystick
			SDL_Joystick* p_joystick = joysticks[vk.device];
			if(vk.key != -1)
			{
				// button
				vk.down = SDL_JoystickGetButton(p_joystick, vk.key) ? true : false;
			}
			else if(vk.axis != -1)
			{
				// axis
				int value = SDL_JoystickGetAxis(p_joystick, vk.axis);
				if(vk.positive)
				{
					if(vk.down) vk.down = value >= 7500;
					else vk.down = value >= 10000;
				}
				else
				{
					if(vk.down) vk.down = value <= -7500;
					else vk.down = value <= -10000;
				}
			}
			else if(vk.hat != -1)
			{
				// hat
				vk.down = SDL_JoystickGetHat(p_joystick, vk.hat) == vk.hatDir;
			}
		}
	}
}

void Engine::clearActionEdges()
{
	for(std::unordered_map<std::string, Action*>::const_iterator it = actions.begin();
		it != actions.end();
		++it)
	{
		it->second->data &= ~(2 | 4 | 16);
	}
}

uint Engine::getPressNumber(const Action& action)
{
	// A keyboard key's virtual key is its own key code.
	uint number = 0;
	const int keys[] = {action.primary, action.secondary};
	for(int i = 0; i < 2; i++)
	{
		if(keys[i] >= 0 && keys[i] < NUM_KEY_SLOTS && (keyData[keys[i]] & 2)) number = max(number, keyPressNumber[keys[i]]);
	}

	// A joystick is polled and makes no events. Pushed into a corner within one
	// tick it goes by the order of the actions, up or down over left or right.
	return number ? number : ++numPresses;
}

void Engine::resetOpposingActions(Action& action)
{
	action.resetNumber = ++numResets;
	action.data &= ~8;
	for(std::vector<std::string>::const_iterator it = action.resetsActions.begin();
		it != action.resetsActions.end();
		++it)
	{
		Action* p_reset = getAction(*it);
		if(p_reset && p_reset->data & 1) p_reset->data |= 8;
	}
}

void Engine::reenableOpposingAction(const Action& released)
{
	// Of those still held only the one pressed last: with a third key let go,
	// the other two would both fire.
	Action* p_latest = 0;
	for(std::vector<std::string>::const_iterator it = released.resetsActions.begin();
		it != released.resetsActions.end();
		++it)
	{
		Action* p_reset = getAction(*it);
		if(!p_reset || !(p_reset->data & 1)) continue;
		if(!p_latest || p_reset->resetNumber > p_latest->resetNumber) p_latest = p_reset;
	}
	if(p_latest) p_latest->data &= ~8;
}

void Engine::updateActions(bool keysSpent)
{
	// The actions that reset others and start in this tick, each behind the
	// number of its press.
	std::vector<std::pair<uint, Action*> > started;

	// In the order they were registered in: the map's is each standard
	// library's own.
	for(std::vector<Action*>::const_iterator it = actionsVector.begin();
		it != actionsVector.end();
		++it)
	{
		Action& a = **it;

		// A key the game state took (Engine::update) fires nothing from that
		// press and is not buffered, but it is held like any other: the
		// opposing actions are reset and the countdown starts, so a key held on
		// goes into its repeat after the delay, as after any first press. Only
		// what that key is bound to: a drag going on, whose keys are no key,
		// walks on. The engine's own actions were never offered. A keyboard
		// key's virtual key is its own key code.
		const bool keyTaken = keysSpent &&
							  ((a.primary >= 0 && a.primary < NUM_KEY_SLOTS && (keyData[a.primary] & 2)) ||
							   (a.secondary >= 0 && a.secondary < NUM_KEY_SLOTS && (keyData[a.secondary] & 2)));
		const bool fires = !keyTaken || isEngineAction(a.name);

		int oldData = a.data;
		bool oldDown = oldData & 1;

		bool down = false;
		if(a.primary != -1) down |= virtualKeys[a.primary].down;
		if(a.secondary != -1) down |= virtualKeys[a.secondary].down;
		if(a.tertiary != -1) down |= virtualKeys[a.tertiary].down;

		if(down) a.data |= 1;
		else a.data &= ~1;

		if(down && !oldDown)
		{
			// pressed
			const uint press = getPressNumber(a);
			a.pressNumber = press;
			a.waiting = fires;
			if(!a.countDown)
			{
				if(fires) a.data |= 2 | 16;
				// No repeat, no lockout: the buffer below is only for the
				// repeat, so a second press within the delay would be lost.
				a.countDown = a.repeats ? a.delay : 0;

				if(!a.resetsActions.empty()) started.push_back(std::make_pair(press, &a));
			}
			else if(fires && a.repeats && a.buffered.size() < 5)
			{
				// buffer it
				a.buffered.push_back(press);
				if(a.countDown > a.interval) a.countDown = a.interval;
			}
		}
		else if(!down && oldDown)
		{
			// released
			a.data |= 4;
			a.data &= ~8;

			reenableOpposingAction(a);
		}
		else if(down && oldDown)
		{
			// down, and down in the previous tick too
			if(a.repeats && !a.countDown)
			{
				a.data |= 2;
				a.countDown += a.interval;
			}
		}

		if(a.countDown)
		{
			a.countDown -= logicRate;
			if(a.countDown <= 0)
			{
				a.countDown = 0;

				// Is anything still buffered?
				if(!a.buffered.empty())
				{
					if(!a.resetsActions.empty()) started.push_back(std::make_pair(a.buffered.front(), &a));
					a.buffered.erase(a.buffered.begin());

					a.data = 1 | 2 | 4 | 16;
					a.waiting = true;
					a.countDown = a.interval;
				}
			}
		}
	}

	// In the order of the presses, so that the last one resets the others and
	// gets the step.
	std::sort(started.begin(), started.end());
	for(size_t i = 0; i < started.size(); i++) resetOpposingActions(*started[i].second);
}

void Engine::spendKeyPresses()
{
	// What is held stays held, and the mouse is not touched: a drag going on
	// when Space puts a note away goes on.
	for(int i = 0; i < NUM_KEY_SLOTS; i++) keyData[i] &= ~2;
	while(!keyEventQueue.empty()) keyEventQueue.pop();
}

void Engine::spendInput()
{
	for(int i = 0; i < NUM_KEY_SLOTS; i++)
	{
		keyData[i] = 0;
		buttonData[i] = 0;
	}
	fingerPress = false;
	penPress = false;
	while(!keyEventQueue.empty()) keyEventQueue.pop();
}

void Engine::flushInput()
{
	// Drop the queued key and mouse events and nothing else, SDL_VIDEORESIZE
	// above all: the engine's own queue, which natively the pump fills, and
	// what SDL holds besides. SDL 1.2's SDL_PeepEvents takes a mask,
	// Emscripten's the SDL 2 range and asserts it is asked for one event at a
	// time.
	SDL_Event events[32];
	SDL_PumpEvents();
	InputTime::pumped();
	inputQueue.clear();
#ifdef __EMSCRIPTEN__
	while(SDL_PeepEvents(events, 1, SDL_GETEVENT, SDL_KEYDOWN, SDL_KEYUP) > 0) {}
	while(SDL_PeepEvents(events, 1, SDL_GETEVENT, SDL_MOUSEMOTION, SDL_MOUSEBUTTONUP) > 0) {}
	// The finger events SDL queues with a touch's press and lift: left behind,
	// one would mark a later tick's press as a finger's, or take away the
	// release of one.
	while(SDL_PeepEvents(events, 1, SDL_GETEVENT, SDL_FINGERDOWN, SDL_FINGERMOTION) > 0) {}
#else
	while(SDL_PeepEvents(events, 32, SDL_GETEVENT,
						 SDL_EVENTMASK(SDL_KEYDOWN) |
						 SDL_EVENTMASK(SDL_KEYUP) |
						 SDL_EVENTMASK(SDL_MOUSEBUTTONDOWN) |
						 SDL_EVENTMASK(SDL_MOUSEBUTTONUP) |
						 SDL_EVENTMASK(SDL_MOUSEMOTION)) > 0) {}
#endif

	// ... then our own state and its flags. If a mouse button stayed down, the
	// GUI would read the next release as a click; and what the window
	// procedure said about a press just thrown away would go to the next.
	spendInput();
	fingerPending = false;
	penPending = false;

	// keyHeld is refreshed from the keyboard rather than kept or cleared: a
	// discarded release would leave a key held for ever, and clearing turns a
	// held key into a fresh press at its next repeat. The length is SDL's own,
	// which need not be NUM_KEY_SLOTS: Emscripten's SDL reports 0x10000.
	int numKeys = 0;
#ifdef __EMSCRIPTEN__
	Uint8* p_keys = SDL_GetKeyboardState(&numKeys);
#else
	Uint8* p_keys = SDL_GetKeyState(&numKeys);
#endif
	if(numKeys > NUM_KEY_SLOTS) numKeys = NUM_KEY_SLOTS;
	for(int i = 0; i < numKeys; i++) keyHeld[i] = p_keys[i] != 0;
	for(int i = numKeys; i < NUM_KEY_SLOTS; i++) keyHeld[i] = false;
}

// The transition's old picture, taken the first time anything asks after the
// transition began, before anything draws over that last frame.
void Engine::captureOldImage()
{
	if(crossfadeTime != -0.51f) return;

	// The framebuffer has to be bound explicitly: in the browser the screen
	// may still be bound from the last present, and WebGL clears it before
	// every frame.
	bindFrameBuffer();
	captureFrame(oldImageID);
	crossfadeTime = -0.5f;
}

namespace
{
	// A frame every this many refreshes for a screen of the given rate: the
	// rate in hundreds, at least 1. Two short of a hundred counts as it, since
	// a 200 Hz screen can be given as 199 and measured as 199.8; and current,
	// where there is one, is left only six short of its own, so that a measured
	// rate that wobbles does not flip the divider to and fro.
	uint chooseRefreshDivider(float hz, uint current)
	{
		uint k = current ? current : 1;
		while(hz >= 100.0f * static_cast<float>(k + 1) - 2.0f) k++;
		while(k > 1 && hz < 100.0f * static_cast<float>(k) - 6.0f) k--;
		return k;
	}

	void logFrameCap(float hz, uint divider)
	{
		if(divider == 1) printfLog("  Frame cap:        %.0f Hz screen, a frame every refresh\n", hz);
		else printfLog("  Frame cap:        %.0f Hz screen, a frame every %u refreshes (%.0f a second)\n",
					   hz, divider, hz / static_cast<float>(divider));
	}

#ifdef __EMSCRIPTEN__
	// When the animation frame being handled is from, in ms: the time
	// requestAnimationFrame hands its callbacks, which Emscripten's loop drops.
	// Not the clock's, which says when the callback got its turn: one held up
	// by more than half a refresh would throw frameCapSkips() off its beat.
	double getAnimationFrameTime()
	{
		return EM_ASM_DOUBLE({
			const timeline = document.timeline;
			const now = timeline ? timeline.currentTime : null;
			return now === null ? performance.now() : now;
		});
	}
#endif
}

// The game draws 640x480, and a frame much more often than every 10 ms shows
// nothing a player could tell apart while the machine works for it all the
// same. So a screen of 200 Hz or more gets a frame every k-th refresh, k its
// rate in hundreds: 240 Hz and 360 Hz get 120 a second, 300 Hz gets 100. Whole
// refreshes, because a frame that stood for one refresh one time and two the
// next is the judder that a frame each refresh is there to avoid. Windows says
// what the screen runs at and the swap interval skips the refreshes. The
// browser says nothing, so the gaps between its animation frames are measured
// and frameCapSkips() passes over the ones that come too soon. SDL 1.2 cannot
// say it under Linux, which keeps a frame every refresh.
void Engine::updateFrameCap()
{
#ifdef _WIN32
	// Every second, whether the window has gone to another monitor. The rate
	// itself is asked for only then and after a WM_DISPLAYCHANGE, which is
	// what Windows sends when it changes: asking the driver can take long
	// enough to cost a frame, MonitorFromWindow cannot.
	const Uint32 now = SDL_GetTicks();
	if(refreshDivider && now - frameCapCheckedAt < 1000) return;
	frameCapCheckedAt = now;
	// The cap is a swap interval, so without vsync there is none.
	if(!p_setSwapInterval || !frameCapped || !vsync)
	{
		if(!refreshDivider) printfLog("  Frame cap:        %s\n", !vsync       ? "off (-novsync)" :
																  !frameCapped ? "off (-uncapped)" :
																				 "no swap interval, a frame every refresh");
		refreshDivider = 1;
		return;
	}

	// The cap must never cost frames. Where the frames come markedly slower
	// than the divider and the rate promise while making them took less than
	// that, the screen is not running at the rate Windows gave: a laptop's
	// dynamic refresh rate holding the panel low, say, or a driver counting
	// refreshes its own way. Then it is a frame every refresh until the window
	// goes to another monitor or the display changes. Frames slow for the
	// processor's own work say nothing. Where the graphics card is the slow
	// one this ends the cap too, which costs nothing: a frame every refresh
	// is all it would manage either way. Few frames are enough and they gather
	// for as long as that takes: the slower the screen really is, the fewer
	// come, 12 a second where a fifth of 60 Hz is left.
	if(refreshDivider > 1 && frameGapCount >= 10)
	{
		std::nth_element(frameGaps, frameGaps + frameGapCount / 2, frameGaps + frameGapCount);
		std::nth_element(frameWorks, frameWorks + frameGapCount / 2, frameWorks + frameGapCount);
		const float interval = frameGaps[frameGapCount / 2];
		const float work = frameWorks[frameGapCount / 2];
		const float promised = 1000.0f * static_cast<float>(refreshDivider) / frameCapHz;
		if(interval > 1.4f * promised && work < promised)
		{
			p_setSwapInterval(1);
			refreshDivider = 1;
			printfLog("  Frame cap:        a frame every %.1f ms rather than %.1f, so a frame every refresh on this screen\n",
					  interval, promised);
		}
		frameGapCount = 0;
	}

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if(!SDL_GetWMInfo(&info) || !info.window) return;
	const HMONITOR monitor = MonitorFromWindow(info.window, MONITOR_DEFAULTTONEAREST);
	if(refreshDivider && monitor == p_frameCapMonitor && !displayChanged) return;
	p_frameCapMonitor = monitor;
	displayChanged = false;
	frameGapCount = 0;

	uint hz = 0;
	MONITORINFOEXA monitorInfo;
	monitorInfo.cbSize = sizeof(monitorInfo);
	DEVMODEA mode;
	ZeroMemory(&mode, sizeof(mode));
	mode.dmSize = sizeof(mode);
	// 0 and 1 stand for the hardware's default, which names no rate.
	if(monitor && GetMonitorInfoA(monitor, &monitorInfo) &&
	   EnumDisplaySettingsA(monitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
	   mode.dmDisplayFrequency > 1)
		hz = mode.dmDisplayFrequency;

	// The context lives as long as the window, through every resize and
	// fullscreen switch, so an interval once set stays.
	const uint divider = hz ? chooseRefreshDivider(static_cast<float>(hz), 0) : 1;
	frameCapHz = static_cast<float>(hz);
	if(divider != refreshDivider)
	{
		p_setSwapInterval(static_cast<int>(divider));
		if(hz) logFrameCap(static_cast<float>(hz), divider);
		else printfLog("  Frame cap:        the screen's rate is unknown, a frame every refresh\n");
		refreshDivider = divider;
	}
#endif
}

void Engine::noteFrameForCap(float intervalMs, float workMs)
{
#ifdef _WIN32
	// The interval is 0 for the first frame, which has none.
	if(refreshDivider > 1 && intervalMs > 0.0f && frameGapCount < NUM_FRAME_GAPS)
	{
		frameGaps[frameGapCount] = intervalMs;
		frameWorks[frameGapCount] = workMs;
		frameGapCount++;
	}
#endif
}

bool Engine::frameCapSkips()
{
#ifdef __EMSCRIPTEN__
	if(!frameCapped)
	{
		if(!refreshDivider) printfLog("  Frame cap:        off (-uncapped)\n");
		refreshDivider = 1;
		return false;
	}

	const double now = getAnimationFrameTime();

	// Every animation frame's gap to the one before, a skipped one's too, so
	// that the gaps are the screen's whatever the divider. Where the passes
	// take longer than a refresh the gaps are theirs instead, which reads as
	// a slower screen and so asks for no skipping where none would help.
	if(lastCallbackAt > 0.0)
	{
		const float gap = static_cast<float>(now - lastCallbackAt);
		frameGaps[frameGapCount++] = gap;
		frameGapSum += gap;
	}
	lastCallbackAt = now;

	// Once a second, the mean of the gaps around the median: a hidden tab's
	// pause or a slow pass now and then stays out of it. Not the median alone,
	// since Firefox and Safari give their times in whole milliseconds, where a
	// 390 Hz screen's 2.6 come as twos and threes.
	if(frameGapCount == NUM_FRAME_GAPS || (frameGapSum >= 1000.0f && frameGapCount >= 30))
	{
		std::nth_element(frameGaps, frameGaps + frameGapCount / 2, frameGaps + frameGapCount);
		const float median = frameGaps[frameGapCount / 2];
		float sum = 0.0f;
		uint count = 0;
		for(uint i = 0; i < frameGapCount; i++)
		{
			if(frameGaps[i] < 0.5f * median || frameGaps[i] > 1.5f * median) continue;
			sum += frameGaps[i];
			count++;
		}
		frameGapCount = 0;
		frameGapSum = 0.0f;
		if(sum > 0.0f)
		{
			refreshPeriod = sum / static_cast<float>(count);
			const float hz = 1000.0f / refreshPeriod;
			const uint divider = chooseRefreshDivider(hz, refreshDivider);
			if(divider != refreshDivider) logFrameCap(hz, divider);
			refreshDivider = divider;
		}
	}

	// A pass where the divider's number of refreshes has gone by since the
	// last one began, the way a swap interval counts: a frame that took
	// longer than a refresh is followed by the next pass at once. Half a
	// refresh short, for times that are not exact. Never more animation frames
	// in a row than the divider leaves out, so that a time that stood still
	// could not stop the game.
	if(framesSkipped + 1 < refreshDivider && lastPassAt > 0.0 &&
	   now - lastPassAt < (static_cast<double>(refreshDivider) - 0.5) * static_cast<double>(refreshPeriod))
	{
		// A canvas of a new size is an empty one until something is drawn.
		int width = 0, height = 0;
		emscripten_get_canvas_element_size("#canvas", &width, &height);
		if(width == displaySize.x && height == displaySize.y)
		{
			framesSkipped++;
			return true;
		}
	}
	lastPassAt = now;
	framesSkipped = 0;
#endif
	return false;
}

// The frame at the given share of a tick past the last one, into the
// framebuffer object, with the running transition over it. The loop draws
// whenever the screen can show a picture, not once a tick, so whatever moves
// on its own between ticks (a drawn position, a particle, a scrolling clock, a
// transition) is drawn that much further along. Only a prediction: the next
// tick has not run, so what it would change is not in it. tickFraction is 0
// again afterwards, so a tick reads exactly what it always read. tickSteps
// says the frames come one a tick (a harness in lockstep).
void Engine::renderFrame(float fraction, bool tickSteps)
{
	captureOldImage();
	bindFrameBuffer();

	// How far this frame stands past the one before, in ticks: one a frame
	// where the frames come a tick apart, and never backwards.
	if(tickSteps) renderStep = 1.0f;
	else
	{
		const float since = static_cast<float>(static_cast<int>(time - lastRenderTime)) +
							(fraction - lastRenderFraction) * static_cast<float>(logicRate);
		renderStep = since > 0.0f ? since / static_cast<float>(logicRate) : 0.0f;
	}
	lastRenderTime = time;
	lastRenderFraction = fraction;

	tickFraction = fraction;
	betweenTicks = !tickSteps;
	render();

	if(p_crossfade && crossfadeTime >= -0.5f)
	{
		// fetch the current image and draw the crossfade over it, as far
		// along as the picture under it
		float t = crossfadeTime;
		if(t >= 0.0f)
		{
			t += 0.001f * getTickFractionMs();
			if(t > crossfadeDuration) t = crossfadeDuration;
		}
		captureFrame(newImageID);
		p_crossfade->render(max(0.0f, t / crossfadeDuration), oldImageID, newImageID);
	}

	tickFraction = 0.0f;
	betweenTicks = false;
}

// The video frames whose moments fall before the tick about to run, each drawn
// at its own moment and handed to the recorder. The recording keeps its own
// clock: frame n is due n / fps seconds after recordingStartTicks on
// SDL_GetTicks(), and logicMinusTicks, worked out at the top of every pass,
// says where that lies on the logic clock.
void Engine::recordFramesBefore(uint nextTick)
{
	if(!p_videoRecorder) return;

	const uint fps = p_videoRecorder->getFPS();

	// The frame's moment on the wall clock, which the recorded sound keeps
	// to, and on the logic clock, which the picture is drawn by.
	uint frame = nextRecordedFrame;
	int moment = static_cast<int>(recordingStartTicks + static_cast<uint>(static_cast<uint64>(frame) * 1000 / fps)) + logicMinusTicks;
	if(moment - static_cast<int>(nextTick) >= 0) return;

	// Only the last frame due: several are due together only after a stall,
	// and the encoder holds the one before for the time between.
	for(;;)
	{
		const int next = static_cast<int>(recordingStartTicks + static_cast<uint>(static_cast<uint64>(frame + 1) * 1000 / fps)) + logicMinusTicks;
		if(next - static_cast<int>(nextTick) >= 0) break;
		frame++;
		moment = next;
	}
	nextRecordedFrame = frame + 1;

	// A frame the encoder is still busy with the one before is left out; the
	// one before then simply lasts longer.
	if(!p_videoRecorder->isReadyForNextFrame()) return;

	// From the picture the last tick left: up to a tick on, it is the same
	// prediction the screen gets; before it, only after a stall, the tick's
	// own picture.
	float fraction = static_cast<float>(moment - (static_cast<int>(nextTick) - static_cast<int>(logicRate))) / static_cast<float>(logicRate);
	if(fraction < 0.0f) fraction = 0.0f;
	renderFrame(fraction, false);

	void* p_inputFrameBuffer = p_videoRecorder->getInputFrameBuffer();

#ifdef PROFILE_VIDEO_CAPTURE
	BEGIN_PROFILE(videoCapture)
#endif

	// Fetch the frame. Always 640x480 out of the framebuffer, whatever
	// the window size - the video encoder is set up for that once.
	readFrame(static_cast<uchar*>(p_inputFrameBuffer));

	if(SDL_ShowCursor(-1))
	{
		// The cursor is drawn in by hand at its design size: the
		// recording is the 640x480 frame, in which it is 16x16,
		// whatever the system draws on screen.
		const Vec2i cursorPosition(getCursorPosition());
		for(int dy = 0; dy < 16 && cursorPosition.y + dy < screenSize.y; ++dy)
		{
			for(int dx = 0; dx < 16 && cursorPosition.x + dx < screenSize.x; ++dx)
			{
				const int color = cursorImage[dy][dx];
				if(color != -1)
				{
					const Vec2i pixelPosition(cursorPosition + Vec2i(dx, dy));
					reinterpret_cast<uint32_t*>(p_inputFrameBuffer)[(screenSize.y - 1 - pixelPosition.y) * screenSize.x + pixelPosition.x] = color ? 0xFFFFFFFF : 0x00000000;
				}
			}
		}
	}

#ifdef PROFILE_VIDEO_CAPTURE
	END_PROFILE(videoCapture)
#endif

	p_videoRecorder->encodeNextFrame(frame);
}

void Engine::showBlack()
{
	// A window OpenGL has drawn nothing in shows whatever the memory held.
	// Not in the browser, where the boot screen lies over the canvas.
#ifndef __EMSCRIPTEN__
	{
		Renderer::DirectGL direct;
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	SDL_GL_SwapBuffers();
#endif
}

void Engine::showLastFrame()
{
	unbindFrameBuffer();
	presentFrame();
	SDL_GL_SwapBuffers();
}

void Engine::beginKeyGrab(int timeOutMS)
{
	// What is already down now does not count: the key wanted is the one that
	// goes down anew while waiting.
	updateVKs();

	grabOldState.clear();
	grabOldState.reserve(virtualKeys.size());
	for(size_t i = 0; i < virtualKeys.size(); i++) grabOldState.push_back(virtualKeys[i].down);

	grabHasDeadline = timeOutMS > 0;
	grabDeadline = getInputTime() + static_cast<uint>(timeOutMS > 0 ? timeOutMS : 0);
	grabResult = GRAB_WAITING;
	grabbingKey = true;
}

int Engine::pollKeyGrab()
{
	if(grabbingKey) return GRAB_WAITING;

	const int result = grabResult;
	grabResult = GRAB_WAITING;
	return result;
}

void Engine::updateKeyGrab()
{
	if(!grabbingKey) return;

	// Escape is not offered as a binding. It means "no key" and clears the
	// binding away - the only way to leave an action unbound.
	if(virtualKeys[getKeyboardVK(SDLK_ESCAPE)].down)
	{
		grabResult = GRAB_NO_KEY;
		grabbingKey = false;
		return;
	}

	const size_t n = min(grabOldState.size(), virtualKeys.size());
	for(size_t i = 0; i < n; i++)
	{
		if(virtualKeys[i].down && !grabOldState[i])
		{
			grabResult = static_cast<int>(i);
			grabbingKey = false;
			return;
		}
	}

	// Time is up and nothing was pressed, so nothing was asked for: the old
	// binding stays. Waiting is what somebody does who opened this by accident
	// or thought better of it, and it must not cost them the key they had. Up
	// by the tick's own moment, so that a key pressed in time still counts
	// where a slow frame plays it out late.
	if(grabHasDeadline && static_cast<Sint32>(getInputTime() - grabDeadline) >= 0)
	{
		grabResult = GRAB_TIMED_OUT;
		grabbingKey = false;
	}
}

void Engine::resetActions()
{
	for(size_t i = 0; i < actionsVector.size(); i++)
	{
		resetAction(actionsVector[i]->name);
	}
}

void Engine::resetAction(const std::string& name)
{
	Action* p_action = getAction(name);
	if(!p_action) return;

	p_action->primary = p_action->defaultPrimary;
	p_action->secondary = p_action->defaultSecondary;
	syncActionDown(*p_action);
}

// Picks up whether the bound keys are currently down, without producing an
// edge. updateVKs() must have run in this tick.
void Engine::syncActionDown(Action& action)
{
	const int count = static_cast<int>(virtualKeys.size());
	bool down = false;
	if(action.primary   >= 0 && action.primary   < count) down = down || virtualKeys[action.primary].down;
	if(action.secondary >= 0 && action.secondary < count) down = down || virtualKeys[action.secondary].down;

	if(down) action.data |= 1;
	else     action.data &= ~1;
}

// Turn the ids remembered while loading into indices. Must run once
// virtualKeys stands. An id that does not resolve - a joystick that is not
// connected - stays unbound.
void Engine::resolveActionKeys()
{
	for(size_t i = 0; i < actionsVector.size(); i++)
	{
		Action& a = *actionsVector[i];

		if(!a.pendingPrimaryId.empty())
		{
			a.primary = getVKFromId(a.pendingPrimaryId);
			a.pendingPrimaryId.clear();
		}

		if(!a.pendingSecondaryId.empty())
		{
			a.secondary = getVKFromId(a.pendingSecondaryId);
			a.pendingSecondaryId.clear();
		}
	}
}

// If truly *not one* action is bound, that cannot be deliberate: then the
// defaults apply again. A game with no binding at all cannot be operated, and
// the way out - Options, Reset - is not apparent to anybody.
void Engine::repairLostBindings()
{
	if(actionsVector.empty()) return;

	for(size_t i = 0; i < actionsVector.size(); i++)
	{
		if(actionsVector[i]->primary != -1 || actionsVector[i]->secondary != -1) return;
	}

	printfLog("+ WARNING: No action had a key assigned; restoring the defaults.\n");
	resetActions();
}

void Engine::limitActionKeys()
{
	// Limit the actions' indices at both ends: config.xml can say anything,
	// and -1, unbound, is the only negative one that means something.
	const int numKeys = static_cast<int>(virtualKeys.size());
	for(std::unordered_map<std::string, Action*>::const_iterator it = actions.begin();
		it != actions.end();
		++it)
	{
		Action& a = *(it->second);
		if(a.primary < -1 || a.primary >= numKeys) a.primary = -1;
		if(a.secondary < -1 || a.secondary >= numKeys) a.secondary = -1;
	}
}

Vec2i Engine::getCursorPosition() const
{
	return windowToGame(cursorPosition);
}

Vec2i Engine::windowToGame(const Vec2i& window) const
{
	const Vec2i position = windowToPicture(window);
	return Vec2i(clamp(position.x, 0, screenSize.x - 1),
				 clamp(position.y, 0, screenSize.y - 1));
}

bool Engine::isOnPicture(const Vec2i& window) const
{
	const Vec2i position = windowToPicture(window);
	return position.x >= 0 && position.y >= 0 && position.x < screenSize.x && position.y < screenSize.y;
}

bool Engine::isCursorOnPicture() const
{
	return isOnPicture(cursorPosition);
}

Vec2i Engine::windowToPicture(const Vec2i& window) const
{
	Vec2i position = window;

	// Exactly the inverse of what presentFrame() draws, in SDL's window
	// coordinates. Computed with pixel centres; only that makes the round
	// trip exact.
	int x, y, w, h;
	computeWindowPresentRect(x, y, w, h);
	if(w > 0 && h > 0)
	{
		Vec2f n((position.x + 0.5f - x) / w, (position.y + 0.5f - y) / h);

		// The same curvature as in the shader: the cursor sits on the glass.
		// Without curvature warpToSource returns the coordinate unchanged.
		const Vec2f warped = warpToSource(n * 2.0f - Vec2f(1.0f, 1.0f));
		n = (warped + Vec2f(1.0f, 1.0f)) * 0.5f;

		position.x = static_cast<int>(floorf(n.x * screenSize.x));
		position.y = static_cast<int>(floorf(n.y * screenSize.y));
	}

	return position;
}

const Vec2i& Engine::getRawCursorPosition() const
{
	return cursorPosition;
}

void Engine::setCursorPosition(const Vec2i& cursorPosition)
{
	// Clamp into the valid range of the internal picture first, then convert
	// outward.
	Vec2i temp = Vec2i(clamp(cursorPosition.x, 0, screenSize.x - 1),
					   clamp(cursorPosition.y, 0, screenSize.y - 1));

	int x, y, w, h;
	computeWindowPresentRect(x, y, w, h);
	if(w > 0 && h > 0)
	{
		Vec2f n((temp.x + 0.5f) / screenSize.x, (temp.y + 0.5f) / screenSize.y);

		// The way back through the curvature. With the CRT filter off this
		// is the identity.
		const Vec2f out = warpToOutput(n * 2.0f - Vec2f(1.0f, 1.0f));
		n = (out + Vec2f(1.0f, 1.0f)) * 0.5f;

		temp.x = x + static_cast<int>(floorf(n.x * w));
		temp.y = y + static_cast<int>(floorf(n.y * h));
	}

	// A motion still queued was made before the jump and would put the
	// cursor back where it came from.
	for(std::deque<TimedInput>::iterator it = inputQueue.begin(); it != inputQueue.end(); )
	{
		if(it->event.type == SDL_MOUSEMOTION) it = inputQueue.erase(it);
		else ++it;
	}

	SDL_WarpMouse(temp.x, temp.y);
	this->cursorPosition = temp;
}

uint Engine::getLogicRate() const
{
	return logicRate;
}

void Engine::setLogicRate(uint logicRate)
{
	this->logicRate = logicRate;
}

uint Engine::getTime() const
{
	return time;
}

const Vec2i& Engine::getScreenSize() const
{
	return screenSize;
}

uint Engine::createFrameCopyTexture(bool smooth)
{
	// Repeating, not clamped: getFrameCopyRef's scale reaches the band
	// through the wrap.
	return Texture::createGLTexture(screenPow2Size, 0, false, smooth, false);
}

void Engine::captureFrame(uint textureID)
{
	Renderer::inst().copyFrame(textureID, Vec2i(0, screenPow2Size.y - screenSize.y), screenSize);
}

TextureRef Engine::getFrameCopyRef(uint textureID) const
{
	// Samples a screen-sized copy of the frame in the game's own pixels. The
	// y scale is negative because the game's y runs down where the texture's
	// runs up, and the copy sits in the top band of the pow2 texture, which a
	// negative coordinate reaches through GL_REPEAT - hence the ref says it
	// tiles, for the renderer's check.
	return TextureRef(textureID,
					  Vec2f(1.0f / static_cast<float>(screenPow2Size.x), -1.0f / static_cast<float>(screenPow2Size.y)),
					  Vec2f(0.0f, 0.0f), true);
}

void Engine::readFrame(uchar* p_rgba)
{
	// The framebuffer object is bound, and its read buffer is its one colour
	// attachment from the moment it exists; WebGL has no glReadBuffer to say
	// so with.
	Renderer::DirectGL direct;
	glReadPixels(0, 0, screenSize.x, screenSize.y, GL_RGBA, GL_UNSIGNED_BYTE, p_rgba);
}

const Vec2i& Engine::getDisplaySize() const
{
	return displaySize;
}

// Milliseconds into a running transition, negative through its lead-in and -1
// where there is none - the number checkFreeze() is handed. Only the test hook
// asks, so that a harness can measure a transition's length.
int Engine::getCrossfadeProgressMs() const
{
	return p_crossfade ? static_cast<int>(crossfadeTime * 1000.0f) : -1;
}

void Engine::crossfade(Crossfade* p_crossfade,
					   float duration,
					   bool immediately)
{
	if(!p_crossfade || duration <= 0.0f)
	{
		// cancel the crossfade
		delete this->p_crossfade;
		this->p_crossfade = 0;
		crossfadeTime = -1.0f;
		crossfadeDuration = 0.0f;
	}
	else
	{
		// start the crossfade - and let go of one still running, which would
		// otherwise be leaked with whatever textures it holds
		delete this->p_crossfade;
		this->p_crossfade = p_crossfade;
		crossfadeTime = -0.51f;
		crossfadeDuration = duration;
	}

	if(immediately)
	{
		// save the old image - as above out of the framebuffer object, not out
		// of whatever is bound right now.
		bindFrameBuffer();
		captureFrame(oldImageID);
		crossfadeTime = -0.5f;
	}
}

// Tells the page's on-screen pad which language to label its buttons in. The
// memory is a static, one singleton talking to one page, and keeps the string
// from crossing into JavaScript every tick. Only the browser has a pad.
void Engine::publishLanguage()
{
#ifdef __EMSCRIPTEN__
	static std::string published;
	if(language == published) return;
	published = language;

	EM_ASM({
		if(typeof window.b5_setPadLanguage === 'function')
		{
			window.b5_setPadLanguage(UTF8ToString($0));
		}
	}, language.c_str());
#endif
}

std::string Engine::detectSystemLanguage()
{
	// Only "de" or "en": every string in data/languages.txt has those two
	// bodies and no other, so detecting "fr" here would give an English game
	// with a French label.
#if defined(__EMSCRIPTEN__)
	const int german = EM_ASM_INT({
		var list = navigator.languages || [navigator.language || ""];
		for(var i = 0; i < list.length; i++)
		{
			var tag = String(list[i] || "").toLowerCase();
			if(tag.indexOf("de") === 0) return 1;
			if(tag.indexOf("en") === 0) return 0;
		}
		return 0;
	});
	return german ? "de" : "en";
#elif defined(_WIN32)
	// The UI language, not the locale: somebody who uses their Windows in
	// German wants the game in German. GetLocaleInfoA, not ...W - the project
	// is MultiByte.
	const LANGID langId = GetUserDefaultUILanguage();
	char iso[16] = "";
	if(GetLocaleInfoA(MAKELCID(langId, SORT_DEFAULT), LOCALE_SISO639LANGNAME, iso, sizeof(iso)) > 0)
	{
		if(iso[0] == 'd' && iso[1] == 'e') return "de";
		return "en";
	}
	return PRIMARYLANGID(langId) == LANG_GERMAN ? "de" : "en";
#else
	const char* p_env = getenv("LC_ALL");
	if(!p_env || !*p_env) p_env = getenv("LC_MESSAGES");
	if(!p_env || !*p_env) p_env = getenv("LANG");
	return (p_env && p_env[0] == 'd' && p_env[1] == 'e') ? "de" : "en";
#endif
}

void Engine::loadConfig()
{
	// Every setting the file can hold starts from its default, so that what
	// the file leaves out - all of it, before the first OK writes one - is the
	// default and not whatever stood before: the options dialog's Cancel
	// reloads this to take back what the dialog changed. The volumes through
	// their setters, so that a sound already playing hears of them. With no
	// <Language> the system decides.
	//
	// The update check is off until the player ticks the box in the options.
	// Nothing else may switch it on, an installer's answer least of all: it
	// would decide for everybody who plays on that computer.
	language = detectSystemLanguage();
	setSoundVolume(1.0f);
	setMusicVolume(1.0f);
	setMenuMusicVolume(1.0f);
	setDetails(2);
	checkForUpdates = false;
	p_wantedUpscaler = p_sharpFit;
	resetActions();

	// A file that is missing or will not parse reads as an empty one.
	TiXmlDocument doc;
	doc.LoadFile(FileSystem::inst().getAppHomeDirectory() + "config.xml");
	TiXmlElement* p_config = doc.ErrorId() ? 0 : doc.FirstChildElement("Config");

	// Each filter starts from its own defaults too and reads its own element,
	// whether it is the chosen one or not.
	for(std::vector<Upscaler*>::iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		(*i)->loadConfig(p_config);
	}

	if(p_config)
	{
		// read the language
		TiXmlElement* p_language = p_config->FirstChildElement("Language");
		if(p_language)
		{
			const char* p_text = p_language->GetText();
			if(p_text) setLanguage(p_text);
		}
		else printfLog("  No <Language> in config.xml; using the system language: %s\n", language.c_str());

		// Read the upscaling filter.
		TiXmlElement* p_upscaler = p_config->FirstChildElement("Upscaler");
		if(p_upscaler)
		{
			Upscaler* p_found = findUpscaler(p_upscaler->GetText());
			// Not an error but an older config.xml: the names were different up
			// to 1.2.0. It is reported all the same - otherwise the filter would
			// one day simply be another one, with nothing anywhere saying so.
			if(p_found) setUpscaler(p_found);
			else printfLog("  Unknown <Upscaler> \"%s\" in config.xml; using %s.\n",
						   p_upscaler->GetText() ? p_upscaler->GetText() : "",
						   p_wantedUpscaler->getName());
		}

		// The window's position, size, maximized and fullscreen state, read
		// only before the window exists: the options dialog's Cancel reloads
		// this file while the game runs, and would overwrite what
		// handleResize() and applyWindowStyle() know about the real window.
		TiXmlElement* p_window = p_config->FirstChildElement("Window");
		if(p_window && !initialized)
		{
			// Negative values are allowed: a second screen to the left of the
			// first has them, and so does a window on a monitor above the
			// primary one. A spot that no longer exists at all is Windows'
			// problem - SetWindowPlacement puts such a window back on a screen.
			int x = 0, y = 0;
			const bool haveX = p_window->QueryIntAttribute("positionX", &x) == TIXML_SUCCESS;
			const bool haveY = p_window->QueryIntAttribute("positionY", &y) == TIXML_SUCCESS;
			if(haveX && haveY && abs(x) <= 32768 && abs(y) <= 32768)
			{
				windowedPosition = Vec2i(x, y);
				windowedPositionKnown = true;
			}

			int w = 0, h = 0;
			p_window->QueryIntAttribute("sizeX", &w);
			p_window->QueryIntAttribute("sizeY", &h);
			// Smaller than the internal picture makes no sense, and neither
			// does an absurdly large number out of a mangled file.
			if(w >= screenSize.x && h >= screenSize.y && w <= 16384 && h <= 16384)
				windowedSize = Vec2i(w, h);

			int value = 0;
			p_window->QueryIntAttribute("maximized", &value);
			maximized = (value != 0);

			// In the browser there is no window to put back up at the next
			// start: the page decides, and the fullscreen needs a real gesture
			// anyway. It is written all the same, so that the same file is the
			// same on both sides.
#ifndef __EMSCRIPTEN__
			value = 0;
			if(p_window->QueryIntAttribute("fullscreen", &value) == TIXML_SUCCESS)
				fullScreen = (value != 0);
#endif
		}

		// read the sound volume
		TiXmlElement* p_soundVolume = p_config->FirstChildElement("SoundVolume");
		if(p_soundVolume)
		{
			const char* p_text = p_soundVolume->GetText();
			if(p_text) setSoundVolume(static_cast<float>(atof(p_text)));
		}

		// read the music volume
		TiXmlElement* p_musicVolume = p_config->FirstChildElement("MusicVolume");
		if(p_musicVolume)
		{
			const char* p_text = p_musicVolume->GetText();
			if(p_text) setMusicVolume(static_cast<float>(atof(p_text)));
		}

		// The menu music's. A config.xml from before it had a volume of its
		// own has the one music volume for both, which the menu keeps rather
		// than coming back at full volume.
		TiXmlElement* p_menuMusicVolume = p_config->FirstChildElement("MenuMusicVolume");
		const char* p_menuMusicText = p_menuMusicVolume ? p_menuMusicVolume->GetText() : 0;
		if(p_menuMusicText) setMenuMusicVolume(static_cast<float>(atof(p_menuMusicText)));
		else setMenuMusicVolume(getMusicVolume());

		// read the details
		TiXmlElement* p_details = p_config->FirstChildElement("Details");
		if(p_details)
		{
			const char* p_text = p_details->GetText();
			if(p_text) setDetails(atoi(p_text));
		}

		// Read the update check. Anything but 1 is off.
		TiXmlElement* p_checkForUpdates = p_config->FirstChildElement("CheckForUpdates");
		if(p_checkForUpdates)
		{
			const char* p_text = p_checkForUpdates->GetText();
			checkForUpdates = p_text && atoi(p_text) == 1;
		}

		// read the controls
		TiXmlElement* p_controls = p_config->FirstChildElement("Controls");
		if(p_controls)
		{
			TiXmlElement* p_action = p_controls->FirstChildElement("Action");
			while(p_action)
			{
				const char* p_name = p_action->Attribute("name");
				if(p_name)
				{
					if(getAction(p_name))
					{
						// Try the number first: if it works,
						// this is a file from before 1.2.0. A
						// name is only remembered here, because
						// virtualKeys does not stand yet -
						// resolveActionKeys() fills it in.
						int primary = -1, secondary = -1;
						const char* p_primaryId = p_action->Attribute("primary");
						const char* p_secondaryId = p_action->Attribute("secondary");

						Action* p_theAction = getAction(p_name);
						if(p_action->QueryIntAttribute("primary", &primary) != TIXML_SUCCESS)
							p_theAction->pendingPrimaryId = p_primaryId ? p_primaryId : "";
						if(p_action->QueryIntAttribute("secondary", &secondary) != TIXML_SUCCESS)
							p_theAction->pendingSecondaryId = p_secondaryId ? p_secondaryId : "";

						changeAction(p_name, primary, secondary);
					}
				}

				p_action = p_action->NextSiblingElement("Action");
			}
		}
	}

	// Called again by the options dialog's Cancel, when the table already
	// stands: the follow-up is due at once.
	if(!virtualKeys.empty())
	{
		resolveActionKeys();
		limitActionKeys();
		repairLostBindings();
	}
}

bool Engine::saveConfig()
{
	TiXmlDocument doc;

	TiXmlDeclaration* p_decl = new TiXmlDeclaration("1.0", "", "");
	doc.LinkEndChild(p_decl);

	TiXmlElement* p_config = new TiXmlElement("Config");

	// write the language
	TiXmlElement* p_language = new TiXmlElement("Language");
	p_language->LinkEndChild(new TiXmlText(language));
	p_config->LinkEndChild(p_language);

	// write the upscaling filter
	TiXmlElement* p_upscaler = new TiXmlElement("Upscaler");
	p_upscaler->LinkEndChild(new TiXmlText(p_wantedUpscaler->getName()));
	p_config->LinkEndChild(p_upscaler);

	// And straight after it whatever the filters themselves have to set. Each
	// creates its own element; all that stands here is the order.
	for(std::vector<Upscaler*>::iterator i = upscalers.begin(); i != upscalers.end(); ++i)
	{
		(*i)->saveConfig(p_config);
	}

	// Write the window, so that the game comes back the way it left. The
	// position is only there when one is known - on a first start there is
	// none, and a 0,0 would be a claim.
	TiXmlElement* p_window = new TiXmlElement("Window");
	if(windowedPositionKnown)
	{
		p_window->SetAttribute("positionX", windowedPosition.x);
		p_window->SetAttribute("positionY", windowedPosition.y);
	}
	p_window->SetAttribute("sizeX", windowedSize.x);
	p_window->SetAttribute("sizeY", windowedSize.y);
	p_window->SetAttribute("maximized", maximized ? 1 : 0);
	p_window->SetAttribute("fullscreen", fullScreen ? 1 : 0);
	p_config->LinkEndChild(p_window);

	// write the sound volume
	TiXmlElement* p_soundVolume = new TiXmlElement("SoundVolume");
	char temp[256] = "";
	sprintf(temp, "%f", getSoundVolume());
	p_soundVolume->LinkEndChild(new TiXmlText(temp));
	p_config->LinkEndChild(p_soundVolume);

	// write the music volume
	TiXmlElement* p_musicVolume = new TiXmlElement("MusicVolume");
	sprintf(temp, "%f", getMusicVolume());
	p_musicVolume->LinkEndChild(new TiXmlText(temp));
	p_config->LinkEndChild(p_musicVolume);

	// write the menu music volume
	TiXmlElement* p_menuMusicVolume = new TiXmlElement("MenuMusicVolume");
	sprintf(temp, "%f", getMenuMusicVolume());
	p_menuMusicVolume->LinkEndChild(new TiXmlText(temp));
	p_config->LinkEndChild(p_menuMusicVolume);

	// write the details
	TiXmlElement* p_details = new TiXmlElement("Details");
	sprintf(temp, "%d", getDetails());
	p_details->LinkEndChild(new TiXmlText(temp));
	p_config->LinkEndChild(p_details);

	// Write the update check. Also in the browser, which never checks: the
	// file stays the same on every platform.
	TiXmlElement* p_checkForUpdates = new TiXmlElement("CheckForUpdates");
	p_checkForUpdates->LinkEndChild(new TiXmlText(checkForUpdates ? "1" : "0"));
	p_config->LinkEndChild(p_checkForUpdates);

	// write the controls
	TiXmlElement* p_controls = new TiXmlElement("Controls");
	for(size_t i = 0; i < actionsVector.size(); i++)
	{
		TiXmlElement* p_action = new TiXmlElement("Action");
		p_action->SetAttribute("name", actionsVector[i]->name.c_str());
		p_action->SetAttribute("primary", getVKId(actionsVector[i]->primary).c_str());
		p_action->SetAttribute("secondary", getVKId(actionsVector[i]->secondary).c_str());
		p_controls->LinkEndChild(p_action);
	}
	p_config->LinkEndChild(p_controls);

	doc.LinkEndChild(p_config);

	return doc.SaveFile(FileSystem::inst().getAppHomeDirectory() + "config.xml");
}

const std::string& Engine::getLanguage() const
{
	return language;
}

void Engine::setLanguage(const std::string& language)
{
	if(language != "de" && language != "en") return;
	this->language = language;
}

float Engine::getSoundVolume() const
{
	return soundVolume;
}

void Engine::setSoundVolume(float soundVolume)
{
	// config.xml can say "nan", which clamp() lets through and OpenAL refuses
	// as a gain, leaving every source at full volume and every fade undone.
	if(!isFiniteFloat(soundVolume)) soundVolume = 1.0f;
	soundVolume = clamp(soundVolume, 0.0f, 1.0f);

	this->soundVolume = soundVolume;
	volumeChanged = true;
}

float Engine::getMusicVolume() const
{
	return musicVolume;
}

void Engine::setMusicVolume(float musicVolume)
{
	// As for the sounds.
	if(!isFiniteFloat(musicVolume)) musicVolume = 1.0f;
	musicVolume = clamp(musicVolume, 0.0f, 1.0f);

	this->musicVolume = musicVolume;
	volumeChanged = true;
}

float Engine::getMenuMusicVolume() const
{
	return menuMusicVolume;
}

void Engine::setMenuMusicVolume(float menuMusicVolume)
{
	// As for the sounds.
	if(!isFiniteFloat(menuMusicVolume)) menuMusicVolume = 1.0f;
	menuMusicVolume = clamp(menuMusicVolume, 0.0f, 1.0f);

	this->menuMusicVolume = menuMusicVolume;
	volumeChanged = true;
}

float Engine::getEffectiveSoundVolume() const
{
	// The mute key and a lost focus silence the output here rather than by
	// writing 0 into the setting: the options dialog and config.xml keep
	// seeing the volume the user chose, and neither can overwrite the
	// other's idea of it.
	return muted || !appActive ? 0.0f : soundVolume;
}

float Engine::getEffectiveMusicVolume() const
{
	return muted || !appActive ? 0.0f : musicVolume;
}

float Engine::getEffectiveMenuMusicVolume() const
{
	return muted || !appActive ? 0.0f : menuMusicVolume;
}

bool Engine::wasVolumeChanged() const
{
	return volumeChanged;
}

bool Engine::isAppActive() const
{
	return appActive;
}

int Engine::getDetails() const
{
	return details;
}

bool Engine::getCheckForUpdates() const
{
	return checkForUpdates;
}

void Engine::setCheckForUpdates(bool checkForUpdates)
{
	this->checkForUpdates = checkForUpdates;
}

void Engine::setDetails(int details)
{
	// 0 to 2 as the options dialog offers them: config.xml can say anything,
	// and Lightning::generate takes the value as a loop bound.
	if(details < 0) details = 0;
	if(details > 2) details = 2;
	this->details = details;

	if(details == 0) setParticleDensity(0.333f);
	else if(details == 1) setParticleDensity(0.666f);
	else setParticleDensity(1.0f);
}

float Engine::getParticleDensity() const
{
	return particleDensity;
}

void Engine::setParticleDensity(float particleDensity)
{
	particleDensity = clamp(particleDensity, 0.0f, 1.0f);

	this->particleDensity = particleDensity;
}

void Engine::setMuteIcon(Texture* p_texture,
						 const Vec2i& positionOnTexture,
						 const Vec2i& size)
{
	p_muteIconTexture = p_texture;
	muteIconPositionOnTexture = positionOnTexture;
	muteIconSize = size;
}

void Engine::setRecordingIcon(Texture* p_texture,
							  const Vec2i& positionOnTexture,
							  const Vec2i& size)
{
	p_recordingIconTexture = p_texture;
	recordingIconPositionOnTexture = positionOnTexture;
	recordingIconSize = size;
}

void Engine::loadSoundVolumes(const std::string& filename)
{
	soundVolumes.clear();

	// Through the virtual filesystem and not with TiXmlDocument::LoadFile: the
	// file sits in the encrypted data.zip, and LoadFile only knows stdio.
	const std::string text = FileSystem::inst().readStringFromFile(filename);
	TiXmlDocument doc;
	doc.Parse(text.c_str());

	TiXmlElement* p_root = doc.RootElement();
	if(!p_root)
	{
		// No reason to give up: without the table every sound plays at 1.0, and
		// that is right for all but a handful anyway.
		printfLog("+ ERROR: Could not read \"%s\".\n", filename.c_str());
		return;
	}

	for(TiXmlElement* p_elem = p_root->FirstChildElement("Sound"); p_elem;
		p_elem = p_elem->NextSiblingElement("Sound"))
	{
		const char* p_file = p_elem->Attribute("file");
		float volume = 1.0f;
		if(p_file && p_elem->QueryFloatAttribute("volume", &volume) == TIXML_SUCCESS) soundVolumes[p_file] = volume;
	}

	printfLog("* %u sound volume(s) read from \"%s\".\n",
			  static_cast<uint>(soundVolumes.size()), filename.c_str());
}

float Engine::getSoundVolumeFactor(const std::string& filename) const
{
	const std::unordered_map<std::string, float>::const_iterator i =
		soundVolumes.find(filename);
	return (i == soundVolumes.end()) ? 1.0f : i->second;
}

void Engine::loadStringDB(const std::string& filename)
{
	std::string file = FileSystem::inst().readStringFromFile(filename);

	std::string line;
	std::string id;
	std::string texts;
	int numEmptyLines = 0;
	bool dontCollapse = false;

	for(uint i = 0; i < file.length(); i++)
	{
		const char c = file[i];
		if(c == '\r' || c == '\n')
		{
			// The line is finished!

			if(line.empty())
			{
				// An empty line is stored unless it stands at the beginning.
				if(!texts.empty()) numEmptyLines++;
			}
			else if(line.compare(0, 2, "//") == 0)
			{
				// It is only a comment.
			}
			else
			{
				if(line[0] == '$')
				{
					// This is the string ID!

					// store the old string first
					stringDB[id] = texts;

					// start over
					id = line;

					dontCollapse = false;
					if(id[id.length() - 1] == '#')
					{
						dontCollapse = true;
						id.resize(id.length() - 1);
					}

					texts = "";
					numEmptyLines = 0;
				}
				else
				{
					// This is a text line!
					if(texts.empty()) texts = line;
					else
					{
						if(line[0] == '\xA7')
						{
							texts += std::string(dontCollapse ? "\n" : "") + line;
							numEmptyLines = 0;
						}
						else
						{
							if(numEmptyLines)
							{
								texts.append(numEmptyLines, '\n');
								numEmptyLines = 0;
							}

							texts += std::string("\n") + line;
						}
					}
				}
			}

			line = "";

			// skip the \n after a \r
			if(c == '\r') i++;
		}
		else
		{
			line.append(1, c);
		}
	}
}

std::string Engine::localizeString(const std::string& text)
{
	return expandBindings(localizeStringRaw(text));
}

std::string Engine::localizeString(const std::string& text,
								   const std::string& inLanguage)
{
	// The language is swapped for the duration, the way localizeStringRaw()
	// falls back to English inside: so the lookup, the section picked and
	// the key names the bindings expand to all follow the one asked for.
	const std::string active = language;
	language = inLanguage;
	const std::string result = localizeString(text);
	language = active;
	return result;
}

std::string Engine::localizeStringRaw(const std::string& text)
{
	if(!text.empty())
	{
		if(text[0] == '$')
		{
			// Is this string in the database?
			std::unordered_map<std::string, std::string>::const_iterator i = stringDB.find(text);
			if(i != stringDB.end())
			{
				// Yes! Localize it!
				return localizeStringRaw(i->second);
			}
		}
	}

	// generate the search pattern
	const std::string patternStart = std::string("\xA7") + language + std::string(":");

	std::string::size_type indexStart = text.find(patternStart);
	if(std::string::npos == indexStart)
	{
		// No localization for this language!
		if(language == "en")
		{
			// return the string unchanged
			return text;
		}
		else
		{
			// try again in English ...
			std::string oldLanguage = language;
			language = "en";
			std::string result = localizeStringRaw(text);
			language = oldLanguage;
			return result;
		}
	}

	std::string::size_type textStart = indexStart + language.length() + 2;

	std::string::size_type textEnd = text.find("\xA7", textStart);
	if(std::string::npos == textEnd)
	{
		// This is the last localization.
		return text.substr(textStart);
	}

	return text.substr(textStart, textEnd - textStart);
}

std::string Engine::getVKDisplayName(int vk)
{
	if(vk < 0 || vk >= static_cast<int>(virtualKeys.size()))
		return localizeStringRaw("$O_NOT_ASSIGNED");

	const VirtualKey& key = virtualKeys[vk];

	// A joystick keeps its device word, because "B3" beside a keyboard key
	// would say nothing about where it is. The word is localized and the
	// number is not, so the two are put together here rather than in the table.
	if(key.device >= 0)
		return localizeStringRaw("$VK_JOYSTICK") + " " + key.niceName;

	return localizeStringRaw(key.niceName);
}

std::string Engine::getBindingMarkup(const std::string& actionName)
{
	const Action* p_action = getAction(actionName);

	std::string out;
	if(p_action)
	{
		// Either may be unbound on its own, so this is not "both or neither".
		if(p_action->primary >= 0) out = "<k>" + getVKDisplayName(p_action->primary) + "</k>";
		if(p_action->secondary >= 0)
		{
			// Half spaces around the slash: each keycap already stands off its
			// own frame, so a full space either side leaves the slash adrift
			// between the two keys instead of between two words.
			if(!out.empty()) { out += HALF_SPACE; out += '/'; out += HALF_SPACE; }
			out += "<k>" + getVKDisplayName(p_action->secondary) + "</k>";
		}
	}

	if(out.empty()) out = "<k>" + localizeStringRaw("$O_NOT_ASSIGNED") + "</k>";
	return out;
}

std::string Engine::expandBindings(const std::string& text)
{
	// Almost every string in the game has none of this, and localizeString()
	// runs on every caption of every frame.
	if(text.find('%') == std::string::npos) return text;

	// The longer name has to be tested first: it begins with the shorter one.
	static const char* const p_optional = "%BINDING_OPTIONAL_RIGHT{";
	static const char* const p_plain = "%BINDING{";

	std::string out;
	size_t i = 0;
	while(i < text.length())
	{
		bool optional = text.compare(i, strlen(p_optional), p_optional) == 0;
		bool plain = !optional && text.compare(i, strlen(p_plain), p_plain) == 0;
		if(!optional && !plain)
		{
			out += text[i++];
			continue;
		}

		const size_t open = i + strlen(optional ? p_optional : p_plain);
		const size_t close = text.find('}', open);
		if(close == std::string::npos)
		{
			// Unterminated, so it is not markup after all - it stays as it is
			// rather than swallowing the rest of the sentence.
			out += text[i++];
			continue;
		}

		const std::string action = text.substr(open, close - open);
		const Action* p_action = getAction(action);
		const bool bound = p_action && (p_action->primary >= 0 || p_action->secondary >= 0);

		// The optional form is for a caption that names its own shortcut: with
		// nothing bound there is no shortcut to name, and the space in front of
		// it would otherwise be left hanging at the end of the word.
		if(optional) { if(bound) out += " " + getBindingMarkup(action); }
		else out += getBindingMarkup(action);

		i = close + 1;
	}

	return out;
}

std::string Engine::loadString(const std::string& id) const
{
	std::unordered_map<std::string, std::string>::const_iterator i = stringDB.find(id);
	if(i == stringDB.end()) return id;
	else return i->second;
}

AudioCapture* Engine::getAudioCapture()
{
	return p_audioCapture;
}

void Engine::setupCursor()
{
	// The arrow, at the size it is designed for. What the system draws is built
	// from it: once as it stands and once doubled pixel by pixel.
	const char* p_arrow[] = {
		"X               ",
		"XX              ",
		"X.X             ",
		"X..X            ",
		"X...X           ",
		"X....X          ",
		"X.....X         ",
		"X......X        ",
		"X.......X       ",
		"X.....XXX       ",
		"X..X..X         ",
		"X.X X..X        ",
		"XX  X..X        ",
		"     X..X       ",
		"     X..X       ",
		"      XX        "
	};

	for(int row = 0; row < 16; ++row)
	{
		for(int col = 0; col < 16; ++col)
		{
			switch(p_arrow[row][col])
			{
			case 'X': cursorImage[row][col] =  0; break;
			case '.': cursorImage[row][col] =  1; break;
			default:  cursorImage[row][col] = -1; break;
			}
		}
	}

	p_cursor1x = createCursor(1);
	p_cursor2x = createCursor(2);
	cursorScale = 0;
	updateCursorSize();
}

SDL_Cursor* Engine::createCursor(int factor) const
{
	// SDL wants two bitmasks, one bit per pixel and the most significant first:
	// data says black or white, mask says visible or transparent.
	const int size = 16 * factor;
	Uint8 data[4 * 32];
	Uint8 mask[4 * 32];

	int i = -1;
	for(int row = 0; row < size; ++row)
	{
		for(int col = 0; col < size; ++col)
		{
			if(col % 8)
			{
				data[i] <<= 1;
				mask[i] <<= 1;
			}
			else
			{
				++i;
				data[i] = mask[i] = 0;
			}

			const int color = cursorImage[row / factor][col / factor];
			if(color == 0) { data[i] |= 0x01; mask[i] |= 0x01; }
			else if(color == 1) { mask[i] |= 0x01; }
		}
	}

	// The tip is in the corner, at every size.
	return SDL_CreateCursor(data, mask, size, size, 0, 0);
}

void Engine::updateCursorSize()
{
	// The system draws the cursor in window pixels, so its size follows the
	// rectangle presentFrame() fills, not the window: Sharp snaps to whole
	// steps. Of 16 and 32 - none larger: createCursor()'s masks hold 32x32,
	// and SDL 1.2 under Windows refuses a cursor past SM_CXCURSOR - the one
	// nearer 16*s: 32 from s = 1.5. At exactly 1 and 2, where almost everyone
	// sits, it matches the picture pixel for pixel.
	int x, y, w, h;
	computePresentRect(x, y, w, h);
	const float scale = screenSize.x ? static_cast<float>(w) / screenSize.x : 1.0f;

	const int wanted = scale >= 1.5f ? 2 : 1;
	if(wanted == cursorScale) return;

	SDL_Cursor* p_cursor = wanted == 2 ? p_cursor2x : p_cursor1x;
	if(!p_cursor) return;

	cursorScale = wanted;
	SDL_SetCursor(p_cursor);
}
