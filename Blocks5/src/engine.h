#ifndef _ENGINE_H
#define _ENGINE_H

/*** The Engine class ***/

#include "parameterblock.h"
#include "framestats.h"
#include "renderer.h"

class GameState;
class SoundInstance;
class StreamedSound;
class Texture;
class Crossfade;
class VideoRecorder;
class AudioCapture;
class Sprites;

struct Action
{
	std::string name;
	int primary;
	int secondary;
	// A third source, bound in main.cpp alone; see there.
	int tertiary;
	// Does the action keep firing while the key is held? For walking yes -
	// delay until the first repeat, then every interval. Not for a toggle like
	// F12: that one must fire exactly once per press.
	bool repeats;
	int delay;
	int interval;
	int defaultPrimary;
	int defaultSecondary;
	std::vector<std::string> resetsActions;

	// Ids read from the config that could not be resolved yet.
	// resolveActionKeys() fills them in and clears these members again.
	std::string pendingPrimaryId;
	std::string pendingSecondaryId;

	int data;
	int countDown;
	// The presses still to be played out, by their numbers
	// (Engine::keyPressNumber).
	std::vector<uint> buffered;
	// When it last reset the others, counted over all actions: of two that are
	// held, the one with the larger number was pressed later.
	uint resetNumber;
	// The number of its last press, one still in the buffer included.
	uint pressNumber;
	// Pressed, and nothing has come of it yet. See Engine::getEarlyTurn.
	bool waiting;
};

// -1 is the keyboard and 0 and up a joystick; this one is set rather than
// polled, so updateVKs() leaves it to updateMouseDrag().
const int VK_DEVICE_MOUSE = -2;

struct VirtualKey
{
	// name is SDL's; id is what config.xml holds, the same everywhere and so
	// never translated; niceName is what a player reads - a $ID where the key
	// has a localized name, else plain text, and for a joystick the part after
	// the device word. An id, not finished text: the language can change.
	std::string name;
	std::string id;
	std::string niceName;
	int device;
	int key;
	int axis;
	bool positive;
	int hat;
	int hatDir;

	bool down;

	VirtualKey()
		: device(-1)
		, key(-1)
		, axis(-1)
		, positive(false)
		, hat(-1)
		, hatDir(0)
		, down(false)
	{
	}
};

class Upscaler;
class U_Sharp;
class U_Smooth;
class U_SharpFit;
class U_Crt;

class Engine : public Singleton<Engine>
{
	friend class Singleton<Engine>;

public:
	bool init(const std::string& windowCaption, const std::string& windowIconFilename, uint width, uint height, bool defaultFullScreen);
	void exit();
	void mainLoop();
#ifdef __EMSCRIPTEN__
	void mainLoopIteration();   // one frame, driven by the browser
#endif
	void render();
	void update();
	void updateSounds();

	// False where the machine has no sound output, and under -nosound. OpenAL
	// then has no context and nothing calls it: a Sound loads no file and
	// gives no instance, playSound() returns 0 and playMusic() starts nothing.
	bool hasSound() const { return p_audioContext != 0; }
	// False from the moment an output is lost while the game runs until
	// followOutput() has found another. Asked by the music's thread as well.
	bool isOutputConnected() const;
	std::string getBestOpenALDevice();
	void drawOverlays();
	void drawPerformance();
	// false where no image could be produced. In the browser it goes to the
	// player as a download instead of as a file in the user directory.
	bool screenshot();
	// The frame as PNG bytes, and the same under a name the caller chose.
	bool encodeFrame(std::vector<uchar>* p_pngOut);
	bool writeScreenshot(const std::string& path);
	// Every atlas page beside the screenshots, one PNG each (-perf, Ctrl+Shift+F9).
	void writeAtlasPages();
	// The frame's pixels, 640x480 RGBA and bottom-up, out of the bound
	// framebuffer: the screenshot and the video recorder.
	void readFrame(uchar* p_rgba);
	// Every draw call render() made over renderedFrames frames, counted by the
	// link-time wrappers in testhooks.cpp, in a native test-hooks build only.
	// Unconditional, or BLOCKS5_TEST_HOOKS would give the class two sizes.
	uint renderDraws;
	uint renderedFrames;
	uint sceneTick;

	// The framebuffer the game renders into: always 640x480, whatever the
	// window size. Every calculation in screen coordinates stays valid.
	void createFrameBuffer();
	void destroyFrameBuffer();
	void bindFrameBuffer();      // target = framebuffer, viewport 640x480
	void unbindFrameBuffer();    // target = window
	void presentFrame();         // framebuffer -> window, with black bars

	// A second target: draw into a texture instead of into the framebuffer.
	// In between, (0,0) is the top left corner of the texture; afterwards
	// everything is back the way the rest of the frame expects it. false: not
	// possible.
	bool beginRenderToTexture(uint textureID, const Vec2i& size);
	void endRenderToTexture();

	// Borrow a texture to draw into and hand it back, from a pool the Engine
	// deletes with the framebuffer: for a hint note, the GUI and a level's
	// tiles. acquire gives 0 where it does not work.
	uint acquireOffscreenTexture(const Vec2i& size);
	void releaseOffscreenTexture(uint textureID);
	// Such a texture of 1024x512 as a picture in the frame's own pixels
	TextureRef getOffscreenRef(uint textureID) const;
	TextureRef borrowFrameCopy(const ScreenRegion::Rects& rects);
	// Where in the window the 640x480 picture goes: centred, aspect kept, y its
	// bottom edge counted up as GL counts, or for the window its top edge counted
	// down as SDL and the mouse do. With an odd row to spare the two differ.
	void computePresentRect(int& x, int& y, int& w, int& h) const;
	void computeWindowPresentRect(int& x, int& y, int& w, int& h) const;

	// -windowed/-fullscreen. Fullscreen is a size and a window style set
	// behind SDL's back; SDL's flags never change, or the GL context dies.
	void overrideFullScreen(bool wantFullScreen) { fullScreenOverride = wantFullScreen ? 1 : 0; }

	// -nosplash. To be called before init(), like overrideFullScreen().
	void skipSplash() { splashSkipped = true; }
	bool isSplashSkipped() const { return splashSkipped; }

	// -flushall: the renderer puts every quad up on its own, the A/B arm for
	// the batching and the bisecting tool for an ordering bug.
	void enableFlushAll();

	// -perf: show what the last few hundred frames cost. They are recorded
	// either way (nine clock reads a frame); a phone has no other view of them.
	void showPerformance() { performanceShown = true; }
	// -framedelay <ms>: every rendered frame that much slower.
	void setFrameDelay(uint ms) { frameDelay = ms; }
	// -simulatecrash: a real one, five seconds after the main loop begins.
	void simulateCrash() { ticksToCrash = 250; }
	// -uncapped, see updateFrameCap().
	void uncapFrameRate() { frameCapped = false; }
	// -novsync, before init(). Nothing in the browser can do it.
	void disableVsync() { vsync = false; }
	// -nosound, before init(): the game as it is on a machine with no output.
	void disableSound() { soundWanted = false; }
	void handleResize(int width, int height);   // on SDL_VIDEORESIZE
	// Forget everything that has piled up in keys and mouse buttons: after
	// anything that stopped the main loop, the input state is useless.
	void flushInput();
	// This tick's key presses reach nobody else: a game state took them.
	void spendKeyPresses();

#ifdef _WIN32
	// While the user drags the window border the main loop does not run -
	// Windows holds it in a message loop of its own. This draws the last
	// rendered frame once more at the new size, with no game logic.
	void repaintDuringSizeMove();
	void setInSizeMove(bool value) { inSizeMove = value; }
	// WM_DISPLAYCHANGE: a resolution or refresh rate changed, for the frame cap.
	void noteDisplayChange() { displayChanged = true; }
	bool isInSizeMove() const { return inSizeMove; }
	// For WM_ACTIVATEAPP: in fullscreen, lets other windows come to the front.
	void setCoversScreenExactly(bool exactly);

	// The same for the file dialog: it too brings a foreign message loop with
	// it, and the game window would otherwise stay black.
	void beginForeignMessageLoop();
	void endForeignMessageLoop();

	// Smallest window size handleResize() allows, as a window rect including
	// the frame - for WM_GETMINMAXINFO.
	Vec2i getMinimumWindowSize() const;
#endif
	void setFullScreen(bool wantFullScreen);
	void toggleFullScreen() { setFullScreen(!isFullScreen()); }
	// In the browser the document's state and not the member: the page takes
	// the fullscreen on its own first gesture and loses it to a swipe or a
	// long Escape, and neither tells the engine.
	bool isFullScreen() const;
	// Leaves the browser's fullscreen on an Escape pressed in it, and says
	// whether that is what the key was for (window.md). To be asked wherever
	// Escape leaves a screen or does nothing. Always false outside the browser.
	bool takeEscapeForFullScreen();
#ifdef __EMSCRIPTEN__
	// Whether the page shows the on-screen pad, which it decides from behaviour
	// (a touch shows it, a real key hides it): the one sign of no keyboard.
	bool isPadShown() const;
#endif
	Vec2i getDesktopSize() const;
	// The window size a freshly installed game gets: the largest integer
	// multiple of 640x480 that still fits comfortably on the screen.
	Vec2i getDefaultWindowSize() const;

	// The filters' GL state: the shared vertex buffer and, where one is
	// needed, the compiled program. Ends the program where a driver cannot
	// supply either (see fatalerror.h), except for the CRT filter's: the game
	// then goes on without that one.
	void createUpscalerGL();
	void destroyUpscalerGL();

	// The filter in use, out of config.xml. Three of the four work on every
	// machine the game starts on at all. The CRT filter may be missing, and
	// asking for it then leaves the one standing.
	void setUpscaler(Upscaler* p_upscaler);
	Upscaler* getUpscaler() const { return p_wantedUpscaler; }
	// All four, in the order they appear in the options dialog.
	const std::vector<Upscaler*>& getUpscalers() const { return upscalers; }
	// The filter for its name out of config.xml; 0 if none is called that.
	Upscaler* findUpscaler(const char* p_name) const;
	// The CRT filter by name, for the three places that want it and not just
	// any: the options dialog's sliders, the main menu's one-time offer,
	// and the rewind transition a restart gets under it (gs_game.cpp).
	U_Crt& getCrt() const { return *p_crt; }
	// Did the driver compile the CRT filter's shader?
	bool isCrtAvailable() const { return crtAvailable; }
	// A Vec2f position, so that a sprite off the grid needs no translate of its
	// own - see Level::renderShine.
	void renderSprite(const Vec2f& position, const Vec2i& positionOnTexture, const Vec2i& size, const Vec4f& color, bool mirrorX = false, float rotation = 0.0f, float scaling = 1.0f);
	void renderSprite(Texture* p_sprite, const Vec2f& position, const Vec2i& positionOnTexture, const Vec2i& size, const Vec4f& color, bool mirrorX = false, float rotation = 0.0f, float scaling = 1.0f);

	// Draw all sprites of an object. color is the colour of the render pass;
	// each sprite's own tint comes on top of it.
	void renderSprites(const Sprites& sprites, const Vec4f& color);

	// pitch is the speed it plays at, 1 as recorded; pitchSpectrum varies that
	// at random by up to its own share either way.
	SoundInstance* playSound(const std::string& filename, bool loop = false, float pitchSpectrum = 0.0f, int priority = 0, bool forceCreation = false, float pitch = 1.0f);

	void registerGameState(GameState* p_gs);
	GameState* findGameState(const std::string& gs);
	void setGameState(const std::string& gs, const ParameterBlock& context = ParameterBlock());
	void pushGameState(const std::string& gs, const ParameterBlock& context = ParameterBlock());
	GameState* popGameState(const ParameterBlock& context = ParameterBlock());
	GameState* getGameState();
	void processGameStateChanges();

	// The menu's music - the level selection and both editors play it too -
	// picks up where it was last stopped and follows a volume of its own.
	void playMusic(const std::string& filename, float loopBegin = 0.0f, bool menuMusic = false);
	void stopMusic();
	// The track playing, for the test hook; 0 while none is.
	const StreamedSound* getCurrentMusic() const;

	// A key or mouse event and when it happened on SDL_GetTicks' clock
	// (InputTime), queued for the tick that stands for that moment.
	void queueInput(const SDL_Event& event, Uint32 time);
	// The moment the running tick stands for, which a gesture timed by the
	// clock wants rather than SDL_GetTicks (replayInput).
	Uint32 getInputTime() const;
	// Whether a key is held as of this tick, which keyData does not say
	// where the menu's demo overwrites it.
	bool isKeyHeld(SDLKey key) const;
	bool isKeyDown(SDLKey key) const;
	bool wasKeyPressed(SDLKey key) const;
	// Takes the "pressed in this tick" flag off a key, because GUI::update()
	// runs before the game states and both would see it.
	void consumeKeyPress(SDLKey key);
	bool wasKeyReleased(SDLKey key) const;
	// Any mouse button - for a caller that only wants to know that somebody
	// clicked at all.
	bool wasAnyButtonPressed() const;
	// What a game state is offered to take (GameState::takeKeyPress).
	bool wasGameKeyPressed() const;
	void setKeyDown(SDLKey key, bool status);
	void setKeyPressed(SDLKey key, bool status);
	void setKeyReleased(SDLKey key, bool status);
	void setKeyData(SDLKey key, int data);

	Vec2i getCursorPosition() const;
	// A point in the window's pixels as a point of the 640x480 picture -
	// through the present rectangle and the CRT filter's curvature, clamped
	// to the picture - as getCursorPosition() takes the cursor. The browser's
	// text sheet maps a touch with it (web_textsheet.cpp).
	Vec2i windowToGame(const Vec2i& window) const;
	// Whether a window point is on the picture, not in a black bar beside it,
	// where windowToGame() puts it on the edge (GUI::update).
	bool isOnPicture(const Vec2i& window) const;
	bool isCursorOnPicture() const;
	// Where the window reports the cursor: without the mapping onto the
	// 640x480 picture and without the CRT filter's barrel distortion. That is
	// how to tell whether the mouse moved or only the mapping changed -
	// GUI::update() depends on it.
	const Vec2i& getRawCursorPosition() const;
	void setCursorPosition(const Vec2i& cursorPosition);

	// Focus gained or lost, from whichever event and from the test hooks.
	void handleAppFocus(bool gained);
	bool isButtonDown(uint button) const;
	bool wasButtonPressed(uint button) const;
	bool wasButtonReleased(uint button) const;
	// Whether the press this tick came from a finger rather than a mouse or a
	// pen, which GUI::update() gives a reach. Known in the browser, from the
	// SDL_FINGERDOWN Emscripten's SDL queues with the press it makes of a
	// touch - where a stylus the page is handed as touches counts as one -
	// and under Windows, from the signature on the mouse message it makes of
	// one (engineWindowProc); under X11 a finger is a mouse.
	bool wasFingerPress() const;
	// Whether it came from a pen, which is as precise as a mouse but has no
	// keyboard either: known under Windows only, the same way.
	bool wasPenPress() const;
	// Under Windows, whether the left or right press SDL is about to make is
	// a finger's or a pen's: engineWindowProc says so for every one it sees,
	// and queueInput hands the answer to the press it gets next.
	void noteButtonMessage(bool finger, bool pen);
	// Game pixels per reference pixel - the CSS pixel in the browser, the
	// 96-DPI pixel under Windows - so that a finger's reach, a physical
	// length, can be given in reference pixels.
	float getReferencePixelScale() const;
	// The next key event. p_repeat says whether it is a key repeat (SDL's, or
	// the browser's own) rather than a fresh press: a command (Escape, Return,
	// the editors' shortcuts) must skip a repeat, or a held key fires it again
	// at the repeat rate; an edit box and a list want it.
	bool getKeyEvent(SDL_KeyboardEvent* p_out, bool* p_repeat = 0);
	bool isGUIFocused();
	void unfocusGUI();

	const std::unordered_map<std::string, Action*>& getActions() const;
	const std::vector<Action*>& getActionsVector() const;
	int getKeyboardVK(SDLKey key) const;

	// The keys updateMouseDrag() sets; PLANT carries the right button and
	// PUT_DOWN both.
	enum
	{
		MOUSE_DRAG_LEFT,
		MOUSE_DRAG_RIGHT,
		MOUSE_DRAG_UP,
		MOUSE_DRAG_DOWN,
		MOUSE_DRAG_PLANT,
		MOUSE_DRAG_PUT_DOWN,
		NUM_MOUSE_DRAG_VKS
	};
	int getMouseDragVK(int which) const;

	// Drop whatever the mouse was dragging; see engine.cpp.
	void cancelMouseDrag();

	// The id a key is stored under in config.xml. The VK number is no good for
	// that: it is an index into virtualKeys and hangs off SDLK_LAST and off
	// which joysticks were plugged in at startup.
	const std::string& getVKId(int vk) const;
	int getVKFromId(const std::string& id) const;

	// What to show the player for a virtual key, localized and ready to draw.
	// An unknown one reads as unassigned rather than as nothing.
	std::string getVKDisplayName(int vk);

	// The keycaps an action is bound to, as <k>...</k> - both separated by a
	// slash, one on its own, and an unbound action as the word for it.
	std::string getBindingMarkup(const std::string& actionName);
	void resolveActionKeys();
	void repairLostBindings();
	Action* registerAction(const std::string& name, int primary, int secondary = -1);
	void changeAction(const std::string& name, int primary, int secondary = -1);
	Action* getAction(const std::string& name) const;
	bool isActionDown(const std::string& name) const;
	bool wasActionPressed(const std::string& name) const;
	bool wasActionReleased(const std::string& name) const;
	// A key for the next turn, pressed before the way is free: of the actions
	// that hold each other back, the one pressed last if it is still waiting,
	// and the one held before it.
	struct EarlyTurn
	{
		Action* p_newer;
		Action* p_older;
		// just pressed, and not a repeat
		bool pressed;
		bool newerFires;
		bool olderFires;
	};
	bool getEarlyTurn(EarlyTurn* p_turnOut) const;
	// It has led somewhere. The next step that way is an interval off at least.
	void endEarlyTurn(Action& newer);
	// Whatever is held now is no early turn.
	void clearEarlyTurns();
	void updateVKs();
	void updateMouseDrag();
	void updateActions(bool keysSpent);
	uint getPressNumber(const Action& action);
	void resetOpposingActions(Action& action);
	void reenableOpposingAction(const Action& released);
	// Wait for a key press, to bind an action. A state and not a loop of its
	// own: in the browser only the return to the page fills the event queue.
	// While it runs, the keyboard belongs to it alone.
	enum
	{
		GRAB_WAITING   = -3,   // still running, nothing decided
		GRAB_TIMED_OUT = -2,   // nothing pressed: the binding stays as it was
		GRAB_NO_KEY    = -1    // Escape: means "no key" and clears the binding
	};

	// timeOutMS <= 0 waits without a deadline.
	void beginKeyGrab(int timeOutMS = 3000);

	// Returns GRAB_WAITING while nothing is decided; otherwise the result
	// once, and that ends the key grab.
	int pollKeyGrab();
	void resetActions();

	// Reset only this one action to its default.
	void resetAction(const std::string& name);
	void limitActionKeys();

	uint getLogicRate() const;
	void setLogicRate(uint logicRate);
	uint getTime() const;

	// How far past the last tick the frame being drawn stands, in ticks
	// (0 up to below 1) or in ms. 0 outside a render - see renderFrame().
	float getTickFraction() const { return tickFraction; }
	float getTickFractionMs() const { return tickFraction * static_cast<float>(logicRate); }
	// Whether the frame being drawn can stand between two ticks: not outside
	// a render, and not in a harness's one frame a tick.
	bool drawsBetweenTicks() const { return betweenTicks; }
	// Ticks since the frame drawn before, for what fades by the time.
	float getRenderStep() const { return renderStep; }

	// Pins the generator for a level about to load; empty in a normal build.
	void seedForLoad();

	FrameStats& getFrameStats() { return frameStats; }

	const Vec2i& getScreenSize() const;
	// A texture the frame can be copied into and drawn back from: empty,
	// the frame's power-of-two size. captureFrame copies the bound frame
	// into its top band, which getFrameCopyRef addresses in pixels.
	uint createFrameCopyTexture(bool smooth);
	void captureFrame(uint textureID);
	TextureRef getFrameCopyRef(uint textureID) const;
	const Vec2i& getDisplaySize() const;

	void crossfade(Crossfade* p_crossfade, float duration, bool immediately = false);

	int getCrossfadeProgressMs() const;

	void loadConfig();
	// Whether config.xml could be written.
	bool saveConfig();
	const std::string& getLanguage() const;
	void setLanguage(const std::string& language);
	// What the system speaks, boiled down to "de" or "en". Used only where
	// config.xml names no language at all - see loadConfig().
	static std::string detectSystemLanguage();
	void publishLanguage();
	float getSoundVolume() const;
	void setSoundVolume(float soundVolume);
	float getMusicVolume() const;
	void setMusicVolume(float musicVolume);
	float getMenuMusicVolume() const;
	void setMenuMusicVolume(float menuMusicVolume);
	float getEffectiveSoundVolume() const;
	float getEffectiveMusicVolume() const;
	float getEffectiveMenuMusicVolume() const;
	bool wasVolumeChanged() const;
	bool isAppActive() const;
	int getDetails() const;
	void setDetails(int details);
	// Whether the game asks the website for a newer version at every start.
	// Where config.xml does not say, the installation's default decides
	// (loadConfig); main.cpp takes in an older version's own switch.
	bool getCheckForUpdates() const;
	void setCheckForUpdates(bool checkForUpdates);
	float getParticleDensity() const;
	void setParticleDensity(float particleDensity);

	void setMuteIcon(Texture* p_texture, const Vec2i& positionOnTexture, const Vec2i& size);
	void setRecordingIcon(Texture* p_texture, const Vec2i& positionOnTexture, const Vec2i& size);

	void loadStringDB(const std::string& filename);
	// Looks the text up, picks the language, and then expands whatever key
	// bindings it names - see expandBindings().
	std::string localizeString(const std::string& text);

	// The same in a named language; the editor's preview asks for the one under its caret.
	std::string localizeString(const std::string& text, const std::string& inLanguage);

	// Sounds that are to play quieter than their file. The factor belongs in
	// the mix, not in the ogg: the .wav stays the unaltered source. Anything
	// not listed in data/sounds.xml gets 1.0.
	void loadSoundVolumes(const std::string& filename);
	float getSoundVolumeFactor(const std::string& filename) const;
	std::string loadString(const std::string& id) const;

	AudioCapture* getAudioCapture();

	uint getTimePlayed() const { return timePlayed; }
	void saveTimePlayed();

	// A short message that slides in at the top of the picture. duration is
	// the hold time in seconds without the slides; 0 takes the type's own. An
	// error plays teleport_failed.ogg unless suppressSound. The same message
	// again extends the standing one's hold time instead of stacking.
	enum ToastType
	{
		TOAST_OK = 0,
		TOAST_ERROR
	};

	void showToast(ToastType type, const std::string& text, float duration = 0.0f, bool suppressSound = false);
	// Takes a message back before its time, once it no longer holds.
	void endToast(const std::string& text);
	std::vector<std::string> getToastTexts() const;   // the standing ones, newest first

private:
	Engine();
	~Engine();

	// The lookup and the language choice, without the binding expansion: it
	// recurses ($ID to body, German to the English fallback), and expanding on
	// the way out of each would repeat the work.
	std::string localizeStringRaw(const std::string& text);

	// Replaces %BINDING{$A_...} and %BINDING_OPTIONAL_RIGHT{$A_...} with the
	// keys the player has actually bound, so that no string in the game claims
	// a key that is no longer the one.
	std::string expandBindings(const std::string& text);

	// One toast in the stack. There are three sections: sliding in, standing,
	// sliding out. phaseTime restarts with each section.
	struct Toast
	{
		ToastType type;
		std::string text;
		int phase;          // 0 = in, 1 = standing, 2 = out
		uint phaseTime;     // ms in this section
		uint duration;      // ms for section 1
		float y;            // where the toast currently sits
		float targetY;      // where it wants to go
	};

	// OpenAL's output and its context, both or neither.
	bool openSound();
	void closeSound();
	void followOutput();

	void setupCursor();
	SDL_Cursor* createCursor(int factor) const;
	void updateCursorSize();
	void updateToasts();
	void renderToasts();

	// Hands out the places again: the newest at the very top, the older ones
	// below it. One that is already sliding out no longer counts.
	void reflowToasts();

#ifdef __EMSCRIPTEN__
	void updateFullScreenHint();
#endif

	void updateKeyGrab();
	void syncActionDown(Action& action);

	// Clear the "just pressed" and "just released" edges of every action. The
	// held state stays.
	void clearActionEdges();

	// Put the last rendered frame on the screen once more: out of the
	// framebuffer, with bars and filter. No logic tick and nothing redrawn.
	void showLastFrame();
	void showBlack();   // the whole window, while the game starts
	// With the CRT filter on, quitting switches the tube off first. False
	// where the quit is now: another filter, or asked a second time.
	bool beginTurnOff();
	float getTurnOffProgress() const;

	void renderFrame(float fraction, bool tickSteps);
	void captureOldImage();
	void recordFramesBefore(uint nextTick);

	// The frame cap: Windows' half, then the browser's, which says whether
	// this animation frame is passed over.
	void updateFrameCap();
	void noteFrameForCap(float intervalMs, float workMs);
	bool frameCapSkips();

	// Sets window style and size without touching SDL's flags: Win32 directly,
	// X11 through the window manager; the size always ends in handleResize().
	void applyWindowStyle(bool wantFullScreen, const Vec2i& size);

	// The window's placement for config.xml, through GetWindowPlacement and
	// SetWindowPlacement so that its workspace coordinates round-trip. Both
	// want the windowed window: remember() before a switch into fullscreen,
	// restore() at startup and once the style is back.
	void rememberWindowPlacement();
	void restoreWindowPosition();
	bool isWindowMaximized() const;   // maximized? then track nothing
#ifdef _WIN32
	void hookWindowProc();            // put our own window procedure in front
	void unhookWindowProc();          // and take it out again
#endif

	// The filter's mapping both ways, in coordinates from -1 to 1 about the
	// picture's centre. Only the CRT filter warps; the rest return their input.
	Vec2f warpToSource(const Vec2f& p) const;
	Vec2f warpToOutput(const Vec2f& p) const;
	Vec2i windowToPicture(const Vec2i& window) const;   // windowToGame() unclamped

	// Oldest first, and that is the order they are drawn in: a dying toast
	// slides behind its younger neighbour and not over it.
	std::list<Toast> toasts;

	// The waiting state for a key press. grabOldState records which keys were
	// already down when it started - the wanted one is the key that goes down
	// *anew*.
	bool grabbingKey;
	int grabResult;
	uint grabDeadline;
	bool grabHasDeadline;
	std::vector<bool> grabOldState;

	bool initialized;
	bool fullScreen;
	int fullScreenOverride;    // -1 = nothing given on the command line
	bool leftFullScreen;       // the browser's, as updateFullScreenHint() last saw it
	bool splashSkipped;        // -nosplash
	uint frameDelay;           // -framedelay, in ms
	uint ticksToCrash;         // -simulatecrash, 0 for never
	bool frameCapped;          // false under -uncapped
	bool vsync;                // false under -novsync
	bool soundWanted;          // false under -nosound
	uint refreshDivider;       // a frame every this many refreshes, 0 = not decided yet
	uint frameCapCheckedAt;    // SDL_GetTicks() of the last look at the screen
	void* p_frameCapMonitor;   // Win32: the HMONITOR whose rate the cap went by
	bool displayChanged;       // Win32: a WM_DISPLAYCHANGE since then
	float frameCapHz;          // Win32: the rate Windows gave for it
	// The last second's frames, in ms: see updateFrameCap() and frameCapSkips().
	static const uint NUM_FRAME_GAPS = 256;
	float frameGaps[NUM_FRAME_GAPS];
	float frameWorks[NUM_FRAME_GAPS];
	uint frameGapCount;
	float frameGapSum;
	float refreshPeriod;       // what the gaps say, 0 = not measured yet
	double lastCallbackAt;     // the last animation frame's time
	double lastPassAt;         // and that of the last one that ran a pass
	uint framesSkipped;        // animation frames passed over since
	bool swallowedReturn;      // Alt+Return swallowed: the release too
	Vec2i windowedSize;        // size that leaving fullscreen falls back to
	Vec2i windowedPosition;    // ditto for the position
	bool  windowedPositionKnown;
	bool  maximized;           // was the window maximized on exit?
#ifdef _WIN32
	bool inSizeMove;           // a border drag or a file dialog holds the loop
#endif
	long savedWindowStyle;     // Win32: the style before fullscreen
	int rowsBelowScreen;       // Win32: how far the fullscreen window hangs over
	SDL_Surface* p_display;
	ALCdevice* p_audioDevice;
	AudioCapture* p_audioCapture;
	ALCcontext* p_audioContext;
	bool outputLost;           // followOutput() is looking for another
	uint outputCheckedAt;      // SDL_GetTicks() of its last look
	uint logicRate;
	// Indexed by the SDL keysym, whose range depends on the SDL header: hence
	// SDLK_LAST as the size, and every index checked.
	static const int NUM_KEY_SLOTS = SDLK_LAST;   // 323 under SDL 1.2, 1536 with Emscripten's headers
	int keyData[NUM_KEY_SLOTS];
	// Held as of this tick, as replayInput() played the input out, not as SDL's
	// keyboard has it now. Not a bit in keyData either, which flushInput()
	// clears and GS_Menu::onUpdate overwrites with the demo every tick.
	bool keyHeld[NUM_KEY_SLOTS];
	// The how-manieth press of any key a key's last one was.
	uint keyPressNumber[NUM_KEY_SLOTS];
	uint numPresses;
	int buttonData[NUM_KEY_SLOTS];
	// Press edges like buttonData's, cleared with them each tick.
	bool fingerPress;
	bool penPress;
	// What engineWindowProc said of the press SDL is about to make.
	bool fingerPending;
	bool penPending;
	void logFingerPress();

	// The key and mouse events still to be played out, oldest first, with
	// what the platform said of a press and whether a release is none.
	struct TimedInput
	{
		SDL_Event event;
		Uint32 time;
		bool finger;
		bool pen;
		bool cancelled;
	};
	std::deque<TimedInput> inputQueue;
	Uint32 inputTime;
	// Plays out what happened up to until, a key or a button changing once a
	// tick at most. drainInput plays out everything, where no tick runs.
	void replayInput(Uint32 until);
	void drainInput();
	void applyInput(const TimedInput& input);
	// What this tick played out reaches nobody else. The queue stays.
	void spendInput();
#ifdef __EMSCRIPTEN__
	// The last event queued if it is the left button going that way, else 0.
	TimedInput* lastQueuedLeftButton(Uint32 type);
#endif
	std::vector<SDL_Joystick*> joysticks;
	std::vector<VirtualKey> virtualKeys;
	// The recogniser's state; updateMouseDrag() has the rules.
	int dragButtons;
	// 0 for a leg along x, 1 for one along y, -1 for none.
	int dragAxis;
	bool dragBlocked;
	std::unordered_map<std::string, Action*> actions;
	std::vector<Action*> actionsVector;
	uint numResets;
	// The key event and whether it is the repeat of a held key. An edit box
	// wants the repeat, a command does not - see Engine::getKeyEvent().
	struct QueuedKeyEvent
	{
		SDL_KeyboardEvent event;
		bool repeat;
	};
	std::queue<QueuedKeyEvent> keyEventQueue;
	std::unordered_map<std::string, GameState*> gameStates;
	std::stack<GameState*> currentGameStates;
	FrameStats frameStats;
	bool performanceShown;
	// The start of the previous turn of the main loop, for the interval. A
	// member, because in the browser a turn is one call and nothing may live
	// on the stack between them.
	uint64 lastFrameBegin;
	uint time;
	float tickFraction;
	bool betweenTicks;
	float renderStep;
	uint lastRenderTime;
	float lastRenderFraction;
	Vec2i screenSize;
	Vec2i screenPow2Size;
	Vec2i displaySize;
	Vec2i cursorPosition;
	// The mouse cursor at its design size: 0 black, 1 white, -1 transparent.
	// A video recording draws it from this into the 640x480 frame, where it is
	// exactly this size; the system's two cursors are built from it.
	int cursorImage[16][16];
	SDL_Cursor* p_cursor1x;
	SDL_Cursor* p_cursor2x;
	int cursorScale;   // 1 or 2; 0 while none has been set yet
	uint oldImageID;
	uint newImageID;
	Crossfade* p_crossfade;
	float crossfadeTime;
	float crossfadeDuration;
	StreamedSound* p_currentMusic;
	std::string currentMusicFilename;
	std::unordered_map<std::string, uint> musicStoppedAt;
	// Framebuffer. frameTextureSize is a power of two, because WebGL 1 allows
	// NPOT textures only with restrictions; the bottom left corner is used.
	uint frameBufferID;
	uint frameTextureID;
	Vec2i frameTextureSize;
	uint renderTargetID;       // the FBO to draw into, with no fixed texture
	// The pool of textures to draw into, see acquireOffscreenTexture().
	struct OffscreenTexture
	{
		uint id;
		Vec2i size;
		bool lent;
	};
	std::vector<OffscreenTexture> offscreenTextures;
	// The four filters; upscalers owns them, in the options dialog's order.
	// SharpFit is named beside it as the default, the CRT filter for the
	// places that want it by name (getCrt).
	std::vector<Upscaler*> upscalers;
	U_SharpFit* p_sharpFit;
	U_Crt* p_crt;
	bool crtAvailable;
	Upscaler* p_wantedUpscaler;
	bool turningOff;
	Uint32 turnOffBegin;
	uint presentVertexBuffer;
	VideoRecorder* p_videoRecorder;
	uint recordingStartTime;
	// The recording's own clock - see recordFramesBefore().
	uint recordingStartTicks;
	uint nextRecordedFrame;
	int logicMinusTicks;

	GameState* p_stateToBeEntered;
	GameState* p_stateToGetFocus;
	GameState* p_stateToLoseFocus;
	std::list<GameState*> statesToBeLeft;
	ParameterBlock context;

	std::string language;
	float soundVolume;
	float musicVolume;
	float menuMusicVolume;
	bool volumeChanged;

	// Does the window have the focus? A member and not a loop variable,
	// because emscripten_set_main_loop_arg calls once per frame and nothing
	// may live on the stack between them - and because the test hook reports
	// it.
	bool appActive;

	bool muted;
	int details;
	bool checkForUpdates;
	float particleDensity;
	Texture* p_muteIconTexture;
	Vec2i muteIconPositionOnTexture;
	Vec2i muteIconSize;
	Texture* p_recordingIconTexture;
	Vec2i recordingIconPositionOnTexture;
	Vec2i recordingIconSize;

	std::unordered_map<std::string, std::string> stringDB;
	std::unordered_map<std::string, float> soundVolumes;
	uint timePlayed;
	bool doScreenshot;
};

#endif