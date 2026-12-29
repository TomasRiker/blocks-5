#ifndef _LEVEL_H
#define _LEVEL_H

#include "lightning.h"
// For QuadVertex, which the per-layer arrays below are made of. The forward
// declaration of TileSet a few lines down is enough for the rest.
#include "renderer.h"
#include "renderlayer.h"

/*** Class for a level ***/

class Object;
class Player;
class Texture;
class Font;
class TileSet;
class Presets;
class Exit;
class ParticleSystem;
class Elevator;
class Rail;
class SoundInstance;
class Electronics;

// What a traced beam point's two coordinates were taken from: the emitter,
// whatever the beam last struck along that axis, or a tile (uid 0), with
// that object's shown position in pixels as the trace read it. The point
// keeps its place relative to that object and is drawn where it is drawn
// (Level::getDrawnBeam).
struct BeamAnchor
{
	uint uidX;
	uint uidY;
	Vec2i shownAt;
};

class Level
{
	friend class Object;
	friend class Player;
	friend class Exit;

public:
	// Fixed for every level: the editor allows nothing else, and every level
	// file in the tree has these values. A file still records them, for older
	// versions of the game; load() checks them rather than adopting them.
	//
	// Separate ints rather than a Vec2i: an integral static const member
	// initialised in the class is a constant expression in every translation
	// unit, where a Vec2i would need a definition in a .cpp.
	static const int WIDTH = 40;
	static const int HEIGHT = 25;
	static const int NUM_LAYERS = 2;
	enum TileLayer { TL_FLOOR, TL_WALLS };

	Level();
	~Level();

	void clear();
	bool load(const std::string& filename, bool dontReallyLoad = false);
	bool load(TiXmlDocument* p_doc, bool dontReallyLoad = false);
	bool save(const std::string& filename);
	TiXmlDocument* save();

	void render();
	void update();
	void renderObjects(RenderLayer layer, const Vec2i& offset, const Vec4f& color, bool shadow);
	void sortObjects();
	void renderLava();
	// The offset is not a position: it places the glow relative to the cell
	// the object is drawn in, inside the caller's matrix, so that the many
	// glows along a beam (renderBeamShines) need no matrix bracket each.
	void renderShine(float intensity, float size, const Vec2f& offset = Vec2f(0.0f));
	// Dims every shine until it is set back to 1. Object::render() puts it
	// round onRender(), so that no class has to know that its light fades.
	void setShineScale(float shineScale);
	// The light a laser or a light barrier lays along its beam. Drawn inside
	// the object's own matrix, so the points are taken relative to origin.
	// Each shine's size varies by up to jitter, differently along the beam and
	// steady for as long as seed is - pass the object's per-tick glowJitter.
	// beam decides where the corners are and drawnBeam where each glow
	// goes; the two are the same length.
	void renderBeamShines(const std::list<Vec2f>& beam, const std::list<Vec2f>& drawnBeam,
						  const Vec2i& origin, float intensity, float size, float jitter, float seed);
	// A beam traced from shown positions, moved to the drawn ones.
	Vec2f getDrawnBeamPoint(const Vec2f& point, const BeamAnchor& anchor) const;
	void getDrawnBeam(const std::list<Vec2f>& beam, const std::vector<BeamAnchor>& anchors,
					  std::list<Vec2f>* p_drawnOut) const;
	bool isFreeAt(const Vec2i& position, int* p_tileTypeOut = 0);
	bool isFreeAt2(const Vec2i& positionInPixels, Object* p_except, Object** pp_objectOut, Vec2i* p_tileOut, float radiusSq = 74.0f);
	Object* getFrontObjectAt(const Vec2i& position);
	Object* getBackObjectAt(const Vec2i& position);
	Elevator* getElevatorAt(const Vec2i& position);
	Rail* getRailAt(const Vec2i& position);
	Player* getPlayerAt(const Vec2i& position);
	std::vector<Object*> getObjectsAt(const Vec2i& position);
	std::vector<Object*> getObjectsAt2(const Vec2i& position, float radiusSq = 74.0f);
	const std::vector<Object*>& getAllObjectsAt(const Vec2i& position);
	void addObject(Object* p_object);
	void removeObject(Object* p_object);
	void addNewObjects();
	void removeOldObjects();
	void clean();
	void hashObject(Object* p_obj);
	void unhashObject(Object* p_obj);

	void setAIFlag(const Vec2i& where, uint flag);
	void unsetAIFlag(const Vec2i& where, uint flag);
	void clearAIFlags(const Vec2i& where);
	uint getAIFlags(const Vec2i& where) const;
	uint getAITrace(const Vec2i& where) const;
	void setAITrace(const Vec2i& where, uint value);

	bool isValidPosition(const Vec2i& position) const;
	bool isValidLayer(int layer) const;

	uint getTileAt(int layer, const Vec2i& position) const;
	void setTileAt(int layer, const Vec2i& position, uint tile);
	uint getTileDestroyTimeAt(int layer, const Vec2i& position) const;
	void setTileDestroyTimeAt(int layer, const Vec2i& position, uint destroyTime);
	bool clearPosition(const Vec2i& position, const std::string& except = "");

	void turnArrows();
	bool changeBarrages(uint color);
	bool changeBarrages2(uint color, bool up);
	int fireCannons(uint color);
	int rotateCannons(uint color);

	const std::string& getTitle() const;
	void setTitle(const std::string& title);
	std::string getSkin(uint index) const;
	bool setSkin(uint index, const std::string& skin);
	bool isInEditor() const;
	void setInEditor(bool inEditor);
	bool isInCat() const;
	void setInCat(bool inCat);
	// The rows render() draws of the level with the editor's palettes, which
	// lie below each other in it. Any other level draws all of them.
	void setShownRows(int first, int num);
	bool isInPreview() const;
	void setInPreview(bool inPreview);
	bool isInMenu() const;
	void setInMenu(bool inMenu);
	TileSet* getTileSet();
	void setTileSet(TileSet* p_tileSet);
	ParticleSystem* getParticleSystem();
	ParticleSystem* getFireParticleSystem();
	ParticleSystem* getGlowParticleSystem();
	ParticleSystem* getBackParticleSystem();
	ParticleSystem* getGasParticleSystem();
	ParticleSystem* getBackGasParticleSystem();

	Texture* getSpritesTexture();
	Texture* getParticlesTexture();
	// How many cells of lava there are, by which each keeps its eruptions rare.
	// Each one counts itself in and out.
	uint getNumLavas() const;
	void countLava(int change);
	bool showsLava(const Vec2i& where) const;
	Texture* getBackground();
	// How far down the screen there is any use in drawing the level. The panel,
	// which GS_Game draws over it, hides the rest.
	int getVisibleHeight() const;
	Texture* getHint();
	Font* getHintFont();

	// Should the hint note roll up? That is decided by the artwork and not by
	// the level: a sheet of paper rolls up, a tablet does not. See loadSkin().
	bool isHintScroll() const;
	Presets* getPresets();
	const std::vector<Object*>& getObjects() const;

	// The object with this UID, or 0 where it has been deleted. No UID is
	// reused while the level stands (addNewObjects() counts up, only clear()
	// starts over), so this is the way to hold on to an object across ticks
	// without a pointer that its removal would leave dangling.
	Object* getObjectByUID(uint uid) const;
	Player* getActivePlayer();

	// Close whatever the player is currently being shown on their own field -
	// today that is the hint note. Returns false when nothing needed closing;
	// then the press belongs to its real recipient.
	bool dismissDisplay();
	// Whether there is anything there for dismissDisplay() to close.
	bool isDisplayShown();

	void switchToNextPlayer();
	Exit* getExit();
	uint getNumDiamondsNeeded() const;
	void setNumDiamondsNeeded(uint numDiamondsNeeded);
	void setNumDiamondsCollected(uint numDiamondsCollected);

	// The two icons at the bottom left light up when the player collects
	// something - the same gesture with which a switch answers a press. The
	// index is the inventory's: 0 the bomb, 1 the diamond.
	void flashHudIcon(uint index);
	float getHudIconFlash(uint index) const;
	uint getNumDiamondsCollected() const;
	bool isElectricityOn() const;
	void setElectricityOn(bool electricityOn);
	bool isNightVision() const;
	// At once: loading a level and the editor.
	void setNightVision(bool nightVision);
	// As a light panel or switch turns the light off or on. nightVision itself
	// changes at once, so the logic and the switch's own sprite answer to it
	// straight away; the picture keeps the old light while a cover closes over
	// it, black for the light going off and white for it coming on, changes
	// under the whole cover and is uncovered again. The cover lies over
	// everything the level draws and runs on the ticks, so the player is
	// seen walking on throughout. The light itself changes in the first tick
	// after a frame has shown the whole cover, which no count of ticks could
	// promise (lightCoverDrawn).
	void changeNightVision(bool nightVision);
	bool isRaining() const;
	void setRaining(bool raining);
	bool isCloudy() const;
	void setCloudy(bool cloudy);
	bool isSnowing() const;
	void setSnowing(bool snowing);
	bool isThunderstorm() const;
	void setThunderstorm(bool thunderstorm);
	const Vec3i& getLightColor() const;
	void setLightColor(const Vec3i& lightColor);
	const std::string& getMusicFilename() const;
	void setMusicFilename(const std::string& musicFilename);
	void addCameraShake(float value);
	void addFlash(float value);
	void addToxic(float value);
	// A shock wave that bends the picture around a point of the field, given
	// in the level's pixels. Drawing only: nothing in the game reads it.
	void addShockWave(const Vec2i& center);

	std::string getSkinFilename(uint index);
	// The shipped default skin's own file, for what is drawn without a level.
	static std::string getDefaultSkinFilename(uint index);
	static std::string getAlternative(const std::string& filename, const std::string& dir1, const std::string& dir2);
	static SoundInstance* createPausedLoop(const std::string& filename);
	void allocateTiles();
	bool loadErrorLevel();
	void loadSkin(bool forceReload = false);
	template<typename T> T* requestSkinFile(uint index, std::set<std::string>& badSkins, int options = 0);

	// How far past this level's last tick the frame being drawn stands, as
	// a share of a tick (Engine::getTickFraction). Where the level did not
	// run in the engine's last tick - paused, or a menu over it - it stays
	// at the share its last frame was drawn at. It is 0 in an editor, before
	// the first tick, in a harness's one frame a tick and outside a render.
	float getTickFraction() const;
	// The same in milliseconds of time.
	float getTickFractionMs() const;

	int counter;
	// Milliseconds since the level was loaded, 20 to a tick. Signed, so it is
	// undefined after 24.9 days in one level, where GS_Menu's and Engine's
	// uint counters merely wrap, at 49.7; neither is reachable by playing.
	int time;
	// Engine::getTime() as it will stand after the tick this level last
	// ran in.
	uint tickedAt;
	// The share the last frame of a ticking level was drawn at.
	float heldFraction;
	bool finished;
	std::set<Electronics*> allElectronics;

	enum Skin
	{
		SKIN_TILESET = 0,
		SKIN_SPRITES,
		SKIN_PARTICLES,
		SKIN_BACKGROUND,
		SKIN_HINT,
		SKIN_HINTFONT,
		SKIN_NOISE,
		SKIN_SHINE,
		SKIN_RAIN,
		SKIN_CLOUDS,
		SKIN_SNOW,
		SKIN_GAS,

		SKIN_MAX
	};

private:
	// Where a skin's file lies, or "" where it has none. A default_ marker in
	// its place leaves the file to the default skin: *p_useDefault becomes
	// true, and the result is "" as well.
	static std::string findSkinFile(const std::string& name, uint index, bool* p_useDefault);
	static std::string lookUpSkinFile(const std::string& name, uint index, bool* p_useDefault);

	std::string title;
	std::string skin[SKIN_MAX];
	std::string requestedSkin[SKIN_MAX];
	std::string filename;
	bool inEditor;
	bool inCat;
	int firstShownRow;
	int numShownRows;
	bool inPreview;
	bool inMenu;
	TileSet* p_tileSet;
	uint* p_tiles;
	uint* p_aiFlags;
	Texture* p_sprites;
	enum LavaPicture { LP_BACK1, LP_BACK2, LP_FRONT, LP_EDGES, NUM_LAVA_PICTURES };
	Texture* p_lava[NUM_LAVA_PICTURES];
	uint numLavas;
	bool lavaChanged;     // lava has come, gone or moved since Lava::mixFlows()
	Texture* p_noise;

	// Where the two night-vision noise quads are cut from, drawn once a tick
	// by update() and not in render(): a random() in the render path would
	// shift the shared generator the logic reads by however many frames were
	// drawn. The objects' glowJitter lives on the tick for the same reason.
	Vec2i noiseOffset1;
	Vec2i noiseOffset2;
	Vec2i noiseWindow1;
	Vec2i noiseWindow2;
	Texture* p_shine;
	Texture* p_rain;
	Texture* p_clouds;
	bool cloudsOpaque;	// all over
	Texture* p_snow;
	Texture* p_background;
	ScreenRegion panelGaps;	// where the panel is see-through
	int visibleHeight;	// down to the last of them
	Texture* p_hint;
	Font* p_hintFont;
	bool hintScroll;
	// The tiles as finished pictures, see bakeTiles(): a bit for each layer whose
	// picture is out of date, the textures, and what they were baked from
	uint layerDirty;
	uint tilePictures[NUM_LAYERS];
	int bakedDetails;
	uint bakedLoads;
	// Where in them there is anything to draw, and where the tiles leave anything
	// of the background to see
	ScreenRegion floorRegion;
	ScreenRegion wallRegion;
	ScreenRegion openRegion;
	Presets* p_presets;
	std::vector<Object*> emptyObjectList;
	std::vector<Object*>* p_objectsAt;
	std::vector<Object*> objects;
	// Every render layer any object is on, OR'd together in sortObjects().
	uint renderLayersPresent;
	float shineScale;
	std::vector<Object*> objectsToAdd;
	std::vector<Object*> objectsToRemove;
	// The last UID given out, per level; addNewObjects() counts on from it.
	uint nextUID;
	Player* p_activePlayer;
	Exit* p_exit;
	ParticleSystem* p_particleSystem;
	ParticleSystem* p_fireParticleSystem;
	ParticleSystem* p_glowParticleSystem;	// additive like the fire, but drawn over the others, and a light in night vision
	ParticleSystem* p_backParticleSystem;	// behind the objects, for the flames of a fire that something stands in,
											// and before them what has risen above its cell (RP_RISEN)
	ParticleSystem* p_gasParticleSystem;	// the toxic gas before the objects, in a picture of its own
	ParticleSystem* p_backGasParticleSystem;	// and behind them
	ParticleSystem* p_rainParticleSystem;
	Texture* p_particleSprites;
	uint numDiamondsNeeded;
	uint numDiamondsCollected;
	float hudIconFlash[2];
	bool electricityOn;
	bool nightVision;
	// What render() draws: nightVision, except while a change has not yet
	// closed its cover. The cover's ticks are -1 with no change running, and
	// lightChangeFrom is the cover a change starts closing from - nothing, or
	// where a change still running had got to. lightOpenTicks counts from the
	// change of light, -1 before it, and lightCoverDrawn says that a frame has
	// shown the whole cover over the old light, which is what the change
	// waits for.
	bool shownNightVision;
	int lightChangeTicks;
	Vec3f lightChangeColor;
	Vec4f lightChangeFrom;
	int lightOpenTicks;
	bool lightCoverDrawn;
	bool raining;
	bool cloudy;
	bool snowing;
	bool thunderstorm;
	float cameraShake;
	float flash;
	float flashJitter;
	float actualFlash;
	Vec3i lightColor;
	std::string musicFilename;
	float toxic;

	struct ShockWave
	{
		Vec2f center;
		int age;   // ticks
	};
	std::vector<ShockWave> shockWaves;

	uint lightningCounter;
	Lightning lightning;

	static SoundInstance* p_rainSoundInst;
	static SoundInstance* p_thunderstormSoundInst;
	static bool rainSoundOn;
	static bool thunderstormSoundOn;

	Vec2i getShake() const;
	bool isRowShown(int row) const;
	void bakeTiles();
	void drawTiles(int layer) const;
	void renderTiles(int layer);
	void renderBackground(const Vec2i& offset);
	void renderNightVision(const Vec2i& offset, float fraction);
	void renderDistortion(const Vec2i& offset, float fraction);
	Vec4f lightChangeCover() const;
};

#endif