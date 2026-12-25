#include "pch.h"
#include "level.h"
#include "filesystem.h"
#include "tileset.h"
#include "presets.h"
#include "particlesystem.h"
#include "sound.h"
#include "soundinstance.h"
#include "engine.h"
#include "texture.h"
#include "object.h"
#include "walkorder.h"
#include "lava.h"
#include "arrow.h"
#include "barrage.h"
#include "barrage2.h"
#include "player.h"
#include "exit.h"
#include "elevator.h"
#include "rail.h"
#include "cannon.h"
#include "gui.h"
#include "font.h"
#include "electronics.h"
#include "lightbarriersender.h"

SoundInstance* Level::p_rainSoundInst = 0;
SoundInstance* Level::p_thunderstormSoundInst = 0;
bool Level::rainSoundOn = false;
bool Level::thunderstormSoundOn = false;
// The fallback skin: used where a file of the wanted skin is missing (that is
// what the "default_" markers are for), and where one is there and will not
// load (requestSkinFile()).
const char* p_defaultSkin = "blocks_01";

// A level file that will not load shows this one instead of an empty level:
// the word ERROR built out of blocks, with Bob locked inside the O. The guard
// stops the recursion should the error level itself ever be missing or broken.
const char* p_errorLevelFilename = "level_error.xml";
bool loadingErrorLevel = false;

const char* p_skinFilenames[] = {"tileset.xml", "sprites.png", "particles.png", "background.png", "hint.png", "hintfont.xml", "noise.png", "shine.png", "rain.png", "clouds.png", "snow.png", "gas.png"};

// How long the cover of changeNightVision() takes to close over the old light
// and to open over the new one, in ticks: 140 ms and 1.26 s. In between, the
// light changes in the first tick after a frame has shown the whole cover over
// the old light, so that this frame is the one standing on screen while the
// first frame of the new light is drawn: drawn for the first time, night
// vision's blend and mask states can cost a driver tens of milliseconds - 45
// to 113 measured under llvmpipe. A count of ticks cannot promise that frame,
// because a machine that cannot keep up runs two ticks before it draws again,
// and the one that closed the cover is then never drawn.
const int LIGHT_CLOSE_TICKS = 7;
const int LIGHT_OPEN_TICKS = 63;

// The toxic gas in the night vision: how much brighter it is drawn, and how
// strongly it glows where no light falls. 0 for the glow shows it only in the
// light of something else.
const float NIGHT_GAS_BRIGHTNESS = 0.4f;
const float NIGHT_GAS_GLOW = 0.6f;

// The ring an explosion sends through the picture: how long it lives in ticks,
// how far it runs, how far it moves what is under it at the start (it fades to
// nothing), and how far it reaches to either side of its radius, all in
// pixels. A strength over two thirds of the width would fold the picture over
// itself, which renderShockWaves() keeps from happening by bending it less.
const int SHOCK_WAVE_TICKS = 32;
const float SHOCK_WAVE_RADIUS = 120.0f;
const float SHOCK_WAVE_STRENGTH = 14.0f;
const float SHOCK_WAVE_WIDTH = 28.0f;
// How much the bend may change per pixel. At 1 the picture would fold.
const float SHOCK_WAVE_STEEPEST = 0.95f;

Level::Level()
{
	tickedAt = ~0u;
	heldFraction = 0.0f;
	p_activePlayer = 0;
	p_exit = 0;
	p_tiles = 0;
	p_aiFlags = 0;
	p_objectsAt = 0;

	inEditor = false;
	inCat = false;
	inPreview = false;
	inMenu = false;
	cameraShake = 0.0f;
	flash = 0.0f;
	flashJitter = 0.0f;
	actualFlash = 0.0f;
	toxic = 0.0f;
	finished = false;
	bufferID = 0;
	shownNightVision = false;
	lightChangeTicks = -1;
	lightChangeColor = Vec3f(0.0f, 0.0f, 0.0f);
	lightChangeFrom = Vec4f(0.0f, 0.0f, 0.0f, 0.0f);
	lightOpenTicks = -1;
	lightCoverDrawn = false;

	p_tileSet = 0;
	p_sprites = 0;
	p_lava[0] = p_lava[1] = p_lava[2] = 0;
	secondLavaBake = false;
	numLavas = 0;
	lavaChanged = false;
	p_noise = 0;
	noiseOffset1 = Vec2i(0, 0);
	noiseOffset2 = Vec2i(0, 0);
	noiseWindow1 = Vec2i(0, 0);
	noiseWindow2 = Vec2i(0, 0);
	p_shine = 0;
	p_rain = 0;
	p_clouds = 0;
	p_snow = 0;
	p_background = 0;
	p_hint = 0;
	p_hintFont = 0;
	hintScroll = false;
	p_presets = 0;
	p_particleSystem = 0;
	p_fireParticleSystem = 0;
	p_glowParticleSystem = 0;
	p_backParticleSystem = 0;
	p_gasParticleSystem = 0;
	p_backGasParticleSystem = 0;
	p_rainParticleSystem = 0;
	p_particleSprites = 0;
	renderLayersPresent = 0;
	shineScale = 1.0f;
	// Here as well as in clear(), which the constructor does not call: a Level
	// asked for a UID before its first clear() would otherwise count on from
	// whatever the allocation happened to hold.
	nextUID = 0;

	// Create the rain and thunderstorm sounds, played and paused at once as
	// Player does with its loops: an instance that has never played counts as
	// a one-shot, and a one-shot is what Sound::getFreeSource() takes a source
	// from when the pool runs dry - which deletes the instance under the
	// static that holds it.
	if(!p_rainSoundInst) p_rainSoundInst = createPausedLoop("rain.ogg");
	if(!p_thunderstormSoundInst) p_thunderstormSoundInst = createPausedLoop("thunderstorm.ogg");

	Engine&	engine = Engine::inst();

	// create the texture for the effect buffer
	bufferID = engine.createFrameCopyTexture(false, true);
}

Level::~Level()
{
	clear();

	if(bufferID) Renderer::inst().deleteTexture(bufferID);
}

void Level::clear()
{
	// delete the objects
	removeOldObjects();
	addNewObjects();
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i) removeObject(*i);
	removeOldObjects();

	delete[] p_objectsAt;
	p_objectsAt = 0;
	objects.clear();
	objectsToAdd.clear();
	objectsToRemove.clear();
	nextUID = 0;

	// delete the tiles
	delete[] p_tiles;
	p_tiles = 0;
	// The layer arrays need no GL call to release and no context to be current
	// while they go.
	for(int i = 0; i < NUM_LAYERS; i++) tileVertices[i].clear();

	delete[] p_aiFlags;
	p_aiFlags = 0;

	if(p_tileSet) p_tileSet->release();
	p_tileSet = 0;
	if(p_sprites) p_sprites->release();
	p_sprites = 0;
	for(int i = 0; i < 3; i++)
	{
		if(p_lava[i]) p_lava[i]->release();
		p_lava[i] = 0;
	}
	if(p_noise) p_noise->release();
	p_noise = 0;
	if(p_shine) p_shine->release();
	p_shine = 0;
	if(p_rain) p_rain->release();
	p_rain = 0;
	if(p_clouds) p_clouds->release();
	p_clouds = 0;
	if(p_snow) p_snow->release();
	p_snow = 0;
	if(p_background) p_background->release();
	p_background = 0;
	if(p_hint) p_hint->release();
	p_hint = 0;
	if(p_hintFont) p_hintFont->release();
	p_hintFont = 0;
	if(p_presets) delete p_presets;
	p_presets = 0;
	if(p_particleSystem) delete p_particleSystem;
	p_particleSystem = 0;
	if(p_fireParticleSystem) delete p_fireParticleSystem;
	p_fireParticleSystem = 0;
	if(p_glowParticleSystem) delete p_glowParticleSystem;
	p_glowParticleSystem = 0;
	if(p_backParticleSystem) delete p_backParticleSystem;
	p_backParticleSystem = 0;
	if(p_gasParticleSystem) delete p_gasParticleSystem;
	p_gasParticleSystem = 0;
	if(p_backGasParticleSystem) delete p_backGasParticleSystem;
	p_backGasParticleSystem = 0;
	if(p_rainParticleSystem) delete p_rainParticleSystem;
	p_rainParticleSystem = 0;
	if(p_particleSprites) p_particleSprites->release();
	p_particleSprites = 0;

	counter = 0;
	time = 0;
	// The frame oracle's clock starts over with the level: Engine::update
	// seeds each tick on it, and the previous level's last tick - whatever
	// the harness's timing made of it - would change which slots a gas
	// cloud's first particles take, and so the order they are drawn in.
	Engine::inst().sceneTick = 0;
	numDiamondsNeeded = 0;
	numDiamondsCollected = 0;
	hudIconFlash[0] = hudIconFlash[1] = 0.0f;
	electricityOn = false;
	nightVision = shownNightVision = false;
	lightChangeTicks = lightOpenTicks = -1;
	lightCoverDrawn = false;
	raining = false;
	cloudy = false;
	snowing = false;
	thunderstorm = false;
	lightColor = Vec3i(255, 255, 255);
	title = "";
	musicFilename = "";
	for(int i = 0; i < SKIN_MAX; i++) skin[i] = requestedSkin[i] = "";
	cameraShake = 0.0f;
	flash = 0.0f;
	flashJitter = 0.0f;
	actualFlash = 0.0f;
	toxic = 0.0f;
	shockWaves.clear();
	finished = false;
	lightningCounter = random(50, 150);
}

bool Level::load(const std::string& filename,
				 bool dontReallyLoad)
{
	this->filename = filename;

	// load the XML document
	std::string text = FileSystem::inst().readStringFromFile(filename);
	TiXmlDocument doc;
	doc.SetCondenseWhiteSpace(false);
	doc.Parse(text.c_str());
	if(doc.ErrorId())
	{
		printfLog("+ ERROR: Could not parse level XML file \"%s\" (Error: %d).\n",
				  filename.c_str(),
				  doc.ErrorId());
		loadErrorLevel();
		return false;
	}

	return load(&doc, dontReallyLoad);
}

bool Level::load(TiXmlDocument* p_doc,
				 bool dontReallyLoad)
{
	// Both load() overloads come through here, and so does every object this
	// level is about to construct - which is what has to be reproducible.
	Engine::inst().seedForLoad();

	clear();

	TiXmlElement* p_level = p_doc->FirstChildElement("Level");
	if(!p_level)
	{
		printfLog("+ ERROR: Level XML file \"%s\" is invalid.\n",
				  filename.c_str());
		loadErrorLevel();
		return false;
	}

	int extendedAttributes = 0;
	p_level->QueryIntAttribute("extendedAttributes", &extendedAttributes);
	if(extendedAttributes)
	{
		int ndc = 0;
		p_level->Attribute("numDiamondsCollected", &ndc);
		numDiamondsCollected = ndc;
	}

	// read the title
	title = "\xA7" "en:Unnamed Level\xA7" "de:Unbenannter Level";
	const char* p_temp = p_level->Attribute("title");
	if(p_temp) title = p_temp;

	// read the skins
	for(int i = 0; i < SKIN_MAX; i++)
	{
		skin[i] = "";
		char attrName[256] = "";
		sprintf(attrName, "skin%d", i);
		p_temp = p_level->Attribute(attrName);
		if(p_temp) skin[i] = requestedSkin[i] = p_temp;
	}

	if(!dontReallyLoad) loadSkin();

	// Size and layer count are fixed (WIDTH, HEIGHT, NUM_LAYERS). The file
	// names them anyway and is taken at its word, or the rows of a 60x40 file
	// would land in a 40x25 grid. A missing attribute counts as correct, since
	// TiXmlElement::Attribute then leaves the value untouched.
	// The memory comes first: most callers ignore load()'s result, so an
	// abort must leave no half-built level behind.
	allocateTiles();

	int fileWidth = WIDTH, fileHeight = HEIGHT, fileNumLayers = NUM_LAYERS;
	p_level->Attribute("width", &fileWidth);
	p_level->Attribute("height", &fileHeight);
	p_level->Attribute("numLayers", &fileNumLayers);
	if(fileWidth != WIDTH || fileHeight != HEIGHT || fileNumLayers != NUM_LAYERS)
	{
		printfLog("+ ERROR: Level \"%s\" is %dx%d with %d layer(s); only %dx%d with %d is supported.\n",
				  filename.c_str(),
				  fileWidth, fileHeight, fileNumLayers,
				  WIDTH, HEIGHT, NUM_LAYERS);
		loadErrorLevel();
		return false;
	}

	int temp = 0;
	p_level->QueryIntAttribute("numDiamondsNeeded", &temp);
	numDiamondsNeeded = temp;

	if(!dontReallyLoad)
	{
		// process the Layer elements
		int layer = 0;
		TiXmlElement* p_layer = p_level->FirstChildElement("Layer");
		while(p_layer)
		{
			int row = 0;
			TiXmlElement* p_row = p_layer->FirstChildElement("Row");
			while(p_row)
			{
				// set the tiles of this row
				if(p_row->GetText())
				{
					std::string content = p_row->GetText();
					for(uint col = 0; col < content.length() && col < static_cast<uint>(WIDTH); col++)
					{
						// Through unsigned char: char is signed here, so an id
						// of 0x80 or above would sign-extend to a huge number,
						// and setTileAt would then find no destroy time for a
						// tile that cannot exist. A row holds one id per byte.
						uint tile = static_cast<unsigned char>(content[col]);
						if(tile == ' ') tile = 0;
						setTileAt(layer, Vec2i(col, row), tile);
					}
				}

				p_row = p_row->NextSiblingElement("Row");
				row++;
			}

			p_layer = p_layer->NextSiblingElement("Layer");
			layer++;

			// Never past NUM_LAYERS, even where the file brings more <Layer>:
			// p_tiles is reserved for exactly that many, and a file imported from
			// outside decides both numbers itself.
			if(layer >= NUM_LAYERS) break;
		}

		// process the Object elements
		TiXmlElement* p_object = p_level->FirstChildElement("Object");
		std::list<std::pair<Electronics*, TiXmlElement*> > electronics;
		while(p_object)
		{
			// read the type and the position; an Object without a type is a
			// broken file - one imported from outside may be anything - and
			// is left out rather than built from a null pointer
			const char* p_type = p_object->Attribute("type");
			if(!p_type)
			{
				printfLog("+ WARNING: Level \"%s\" has an <Object> without a type. It is left out.\n",
						  filename.c_str());
				p_object = p_object->NextSiblingElement("Object");
				continue;
			}
			const std::string type(p_type);
			// The same for a position that is missing, is not a number or
			// lies off the grid: TinyXML leaves the int at its 0 for the first
			// two, which would stand the object in the top row or the left
			// column, and one off the grid stands where no cell holds it.
			Vec2i position(0, 0);
			if(p_object->QueryIntAttribute("x", &position.x) != TIXML_SUCCESS ||
			   p_object->QueryIntAttribute("y", &position.y) != TIXML_SUCCESS ||
			   !isValidPosition(position))
			{
				printfLog("+ WARNING: Level \"%s\" has a \"%s\" without a valid position. It is left out.\n",
						  filename.c_str(), p_type);
				p_object = p_object->NextSiblingElement("Object");
				continue;
			}

			// instance the object
			Object* p_theObject = p_presets->instancePreset(type, position, p_object);
			if(p_theObject)
			{
				if(p_theObject->getFlags() & Object::OF_ELECTRONICS)
				{
					std::pair<Electronics*, TiXmlElement*> p;
					p.first = static_cast<Electronics*>(p_theObject);
					p.second = p_object;
					electronics.push_back(p);
				}

				if(extendedAttributes)
				{
					int destroyTime = 0;
					p_object->QueryIntAttribute("destroyTime", &destroyTime);
					p_theObject->setDestroyTime(destroyTime);

					int ghost = 0;
					p_object->QueryIntAttribute("ghost", &ghost);
					p_theObject->setGhost(ghost ? true : false);

					p_theObject->loadExtendedAttributes(p_object);
				}
			}

			p_object = p_object->NextSiblingElement("Object");
		}

		// add and sort the objects
		addNewObjects();
		sortObjects();

		// load the connections of the electronics parts
		for(std::list<std::pair<Electronics*, TiXmlElement*> >::const_iterator i = electronics.begin(); i != electronics.end(); ++i)
		{
			i->first->loadConnections(i->second);
		}
	}

	if(!dontReallyLoad)
	{
		// Electricity on? Night vision? Rain?
		temp = 0;
		p_level->QueryIntAttribute("electricityOn", &temp);
		bool on = temp ? true : false;
		electricityOn = !on;
		setElectricityOn(on);
		temp = 0;
		p_level->QueryIntAttribute("nightVision", &temp);
		on = temp ? true : false;
		setNightVision(on);
		temp = 0;
		p_level->QueryIntAttribute("raining", &temp);
		on = temp ? true : false;
		setRaining(on);
		temp = 0;
		p_level->QueryIntAttribute("clouds", &temp);
		on = temp ? true : false;
		setCloudy(on);
		temp = 0;
		p_level->QueryIntAttribute("snowing", &temp);
		on = temp ? true : false;
		setSnowing(on);
		temp = 0;
		p_level->QueryIntAttribute("thunderstorm", &temp);
		on = temp ? true : false;
		setThunderstorm(on);

		// read the light colour
		lightColor = Vec3i(255, 255, 255);
		p_level->QueryIntAttribute("lightColorR", &lightColor.r);
		p_level->QueryIntAttribute("lightColorG", &lightColor.g);
		p_level->QueryIntAttribute("lightColorB", &lightColor.b);

		if(!inEditor && !inCat)
		{
			// Begin the frame
			for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
			{
				(*i)->frameBegin();
			}

			// update the light barriers
			for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
			{
				LightBarrierSender *p_lbs = dynamic_cast<LightBarrierSender*>(*i);
				if(p_lbs) p_lbs->update();
			}

			// process the electronics a few times to begin with
			for(int i = 0; i < 20; i++) Electronics::updateAll(*this);

			// Move the objects
			for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
			{
				Object* p_obj = *i;
				p_obj->update();
				if(p_obj->toBeRemoved()) removeObject(p_obj);
			}
		}
	}

	// read the music filename
	musicFilename = "";
	p_temp = p_level->Attribute("musicFilename");
	if(p_temp) musicFilename = p_temp;

	// Every layer has to be built before it is first drawn.
	layerDirty = ~0;

	return true;
}

bool Level::save(const std::string& filename)
{
	TiXmlDocument* p_doc = save();
	std::string xml;
	xml << *p_doc;
	bool r = FileSystem::inst().writeStringToFile(xml, filename);
	delete p_doc;
	return r;
}

TiXmlDocument* Level::save()
{
	// remove the old objects, add the new ones
	removeOldObjects();
	addNewObjects();

	// sort the objects
	sortObjects();

	TiXmlDocument* p_doc = new TiXmlDocument;

	TiXmlDeclaration* p_decl = new TiXmlDeclaration("1.0", "", "");
	p_doc->LinkEndChild(p_decl);

	TiXmlElement* p_level = new TiXmlElement("Level");

	if(!inEditor)
	{
		p_level->SetAttribute("extendedAttributes", 1);
		p_level->SetAttribute("numDiamondsCollected", numDiamondsCollected);
	}

	p_level->SetAttribute("title", title);

	// write the skins
	for(int i = 0; i < SKIN_MAX; i++)
	{
		char attrName[256] = "";
		sprintf(attrName, "skin%d", i);
		p_level->SetAttribute(attrName, requestedSkin[i]);
	}

	p_level->SetAttribute("width", WIDTH);
	p_level->SetAttribute("height", HEIGHT);
	p_level->SetAttribute("numLayers", NUM_LAYERS);
	p_level->SetAttribute("numDiamondsNeeded", numDiamondsNeeded);
	p_level->SetAttribute("electricityOn", electricityOn ? 1 : 0);
	p_level->SetAttribute("nightVision", nightVision ? 1 : 0);
	p_level->SetAttribute("raining", raining ? 1 : 0);
	p_level->SetAttribute("clouds", cloudy ? 1 : 0);
	p_level->SetAttribute("snowing", snowing ? 1 : 0);
	p_level->SetAttribute("thunderstorm", thunderstorm ? 1 : 0);
	p_level->SetAttribute("lightColorR", lightColor.r);
	p_level->SetAttribute("lightColorG", lightColor.g);
	p_level->SetAttribute("lightColorB", lightColor.b);
	p_level->SetAttribute("musicFilename", musicFilename);

	for(int layer = 0; layer < NUM_LAYERS; layer++)
	{
		TiXmlElement* p_layer = new TiXmlElement("Layer");
		for(int y = 0; y < HEIGHT; y++)
		{
			char* p_temp = new char[WIDTH + 1];
			for(int x = 0; x < WIDTH; x++)
			{
				uint t = getTileAt(layer, Vec2i(x, y));
				// One id per byte is the format; getTileAt masks to that range.
				p_temp[x] = static_cast<char>(t ? t : ' ');
			}

			p_temp[WIDTH] = 0;

			TiXmlElement* p_row = new TiXmlElement("Row");
			TiXmlText* p_rowText = new TiXmlText(p_temp);
			p_row->LinkEndChild(p_rowText);

			p_layer->LinkEndChild(p_row);
			delete[] p_temp;
		}

		p_level->LinkEndChild(p_layer);
	}

	std::list<std::pair<Electronics*, TiXmlElement*> > electronics;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->isAlive() && !(*i)->isFalling())
		{
			TiXmlElement* p_object = new TiXmlElement("Object");
			p_object->SetAttribute("type", (*i)->getType());
			const Vec2i& position = (*i)->getPosition();
			p_object->SetAttribute("x", position.x);
			p_object->SetAttribute("y", position.y);
			(*i)->saveAttributes(p_object);
			if(!inEditor)
			{
				p_object->SetAttribute("destroyTime", (*i)->getDestroyTime());
				p_object->SetAttribute("ghost", (*i)->isGhost() ? 1 : 0);
				(*i)->saveExtendedAttributes(p_object);
			}

			if((*i)->getFlags() & Object::OF_ELECTRONICS)
			{
				std::pair<Electronics*, TiXmlElement*> p;
				p.first = static_cast<Electronics*>(*i);
				p.second = p_object;
				electronics.push_back(p);
			}

			p_level->LinkEndChild(p_object);
		}
	}

	// save the connections of the electronics parts
	for(std::list<std::pair<Electronics*, TiXmlElement*> >::const_iterator i = electronics.begin(); i != electronics.end(); ++i)
	{
		i->first->saveConnections(i->second);
	}

	p_doc->LinkEndChild(p_level);

	return p_doc;
}

void Level::render()
{
	// Bring the appearance of every object up to date once per frame, before
	// the passes: an update in onRender would run once for every pass the
	// object is on, each time under that pass's colour.
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		(*i)->onBeforeRender();
	}

	Renderer& renderer = Renderer::inst();

	// How far past the last tick this frame stands: what the particles and
	// the weather's clocks are drawn on by.
	Engine& engine = Engine::inst();
	if(engine.getTime() == tickedAt) heldFraction = engine.getTickFraction();
	const float fraction = getTickFraction();
	const float extraMs = 20.0f * fraction;

	bool targetRaining = raining;
	bool targetThunderstorm = thunderstorm;
	if(inEditor) targetRaining = false, targetThunderstorm = false;

	if(!inCat)
	{
		if(targetRaining != rainSoundOn)
		{
			if(targetRaining)
			{
				if(!inEditor)
				{
					if(p_rainSoundInst)
					{
						p_rainSoundInst->play(true);
						p_rainSoundInst->slideVolume(0.5f, 0.03f);
					}
					rainSoundOn = true;
				}
			}
			else
			{
				if(p_rainSoundInst) p_rainSoundInst->slideVolume(-1.0f, 0.03f);
				rainSoundOn = false;
			}
		}

		if(targetThunderstorm != thunderstormSoundOn)
		{
			if(targetThunderstorm)
			{
				if(!inEditor)
				{
					if(p_thunderstormSoundInst)
					{
						p_thunderstormSoundInst->play(true);
						p_thunderstormSoundInst->slideVolume(0.5f, 0.03f);
					}
					thunderstormSoundOn = true;
				}
			}
			else
			{
				if(p_thunderstormSoundInst) p_thunderstormSoundInst->slideVolume(-1.0f, 0.03f);
				thunderstormSoundOn = false;
			}
		}

		if(!inMenu)
		{
			// render the background image
			renderer.setTexture(p_background->ref());
			const Vec2f corners[4] = {Vec2f(0.0f, 0.0f), Vec2f(640.0f, 0.0f), Vec2f(640.0f, 480.0f), Vec2f(0.0f, 480.0f)};
			renderer.quad(renderer.state(), corners, corners, Vec4f(1.0f, 1.0f, 1.0f, 1.0f));
		}
	}

	Vec2i offset;
	if(cameraShake > 0.0f)
	{
		// shake the camera
		offset.x = static_cast<int>(sinf(static_cast<float>(counter) * 1.5f) * cameraShake);
		offset.y = static_cast<int>(cosf(static_cast<float>(counter) * 1.5f) * 5.0f * cameraShake);
	}
	else offset = Vec2i(0, 0);

	renderer.push();
	renderer.translate(static_cast<float>(offset.x), static_cast<float>(offset.y));

	// sort the objects
	sortObjects();

	// render the background
	renderTiles(0, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f));

	// The lava goes through a texture of the frame's size: drawn there, its
	// outline punched out wherever the edge sprites have any alpha at all,
	// then laid over the frame. Both layers are baked by adding up shares, of
	// the flow directions and, in the back, of the two bakes, which gives a
	// premultiplied picture. The back is laid over the frame, the front added.
	// Only where there is lava, since each pass costs a full-screen quad and
	// two flushes.
	if(renderLayersPresent & (RL_LAVA_BACK | RL_LAVA_FRONT))
	{
		if(lavaChanged)
		{
			Lava::mixFlows(*this);
			lavaChanged = false;
		}

		renderLava(RL_LAVA_BACK, p_lava[0], BM_PREMULTIPLIED);
		renderLava(RL_LAVA_FRONT, p_lava[1], BM_ADD_ALL);
	}

	// render the background objects
	renderObjects(RL_FLOOR, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);

	// render the electronics connections
	renderer.push();
	renderer.translate(0.5f, 0.5f);
	renderObjects(RL_WIRE, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);
	renderer.pop();

	// render the rain particle system
	p_rainParticleSystem->render(fraction);

	// render the shadows
	Vec2i samples[] = {Vec2i(2, 1), Vec2i(1, 2), Vec2i(2, 2)};
	int start = 0;
	int numSamples = 2;
	int details = engine.getDetails();
	if(details == 0) start = 2, numSamples = 1;
	Vec4f shadowColor(0.0f, 0.0f, 0.0f, 0.7f / numSamples);
	for(int i = 0; i < numSamples; i++)
	{
		renderTiles(1, samples[start + i], shadowColor);
		renderObjects(RL_MAIN, samples[start + i], shadowColor, true);
	}

	// render the middle ground
	renderTiles(1, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f));
	p_backGasParticleSystem->render(fraction);
	p_backParticleSystem->render(fraction);
	renderObjects(RL_MAIN, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);

	// render the particle systems
	renderer.setBlend(BM_ADDITIVE);
	p_fireParticleSystem->render(fraction);
	renderer.setBlend(BM_NORMAL);
	p_gasParticleSystem->render(fraction);
	if(shownNightVision && !inEditor)
	{
		// The night vision leaves only shades of green, in which the gas would
		// hardly stand out from the floor, so there it is brighter.
		renderer.setBlend(BM_ADDITIVE);
		p_gasParticleSystem->render(fraction, NIGHT_GAS_BRIGHTNESS);
		renderer.setBlend(BM_NORMAL);
	}
	p_particleSystem->render(fraction);
	renderer.setBlend(BM_ADDITIVE);
	p_glowParticleSystem->render(fraction);
	renderer.setBlend(BM_NORMAL);

	// render the special effect layer
	renderObjects(RL_EFFECT, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);

	if(inEditor && !inCat && !inPreview) renderObjects(RL_EDITOR, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);

	// The weather: layers of one picture each, scrolling on top of the
	// picture's own scale through a texture matrix of their own, which the
	// renderer applies to the corners in GL's own arithmetic.
	const Vec2f screen[4] = {Vec2f(0.0f, 0.0f), Vec2f(640.0f, 0.0f), Vec2f(640.0f, 480.0f), Vec2f(0.0f, 480.0f)};

	// Rain
	if(!inEditor && raining)
	{
		const TextureRef rain = p_rain->ref();

		int start = 2;
		int numLayers = 3;
		float alpha = 0.12f;
		if(details == 0) start = 1, numLayers = 1, alpha = 0.2f;
		else if(details == 1) start = 2, numLayers = 2, alpha = 0.16f;

		for(int i = start; i > start - numLayers; i--)
		{
			float s[] = {1.0f, 0.5f, 0.25f};
			const float fi = static_cast<float>(i);
			// The offset, 100 * i + time, is reduced from the level's clock
			// rather than from a value that has already grown: rain scrolls
			// twenty texels a tick and is the first to go steppy without it.
			// The angle's phase reads 0.02 * s of the same clock.
			const float angle = 15.0f + sinf(clockPhase(time, 0.02f * s[i], 2.0f * s[i] * fi + fi, extraMs));
			const float y = scrollOffset(time, 1.0f, 100.0f * fi, static_cast<float>(p_rain->getSize().y), extraMs);

			Mat4 scroll = Mat4::scaling(rain.texelScale.x, rain.texelScale.y, 1.0f);
			scroll.scale(s[i], s[i], s[i]);
			scroll.translate(0.0f, -y / s[i], 0.0f);
			scroll.rotate(angle, 0.0f, 0.0f, 1.0f);
			renderer.scrolledQuad(rain, scroll, screen, screen, Vec4f(0.8f, 0.8f, 0.8f, alpha));
		}
	}

	// Snow
	if(!inEditor && snowing)
	{
		const TextureRef snow = p_snow->ref();

		int numLayers = 3;
		if(details == 0) numLayers = 1;
		else if(details == 1) numLayers = 2;
		float alphaFactor = 3.0f / static_cast<float>(numLayers);

		for(int i = numLayers - 1; i >= 0; i--)
		{
			float s[] = {1.0f, 1.5f, 1.75f};
			const float fi = static_cast<float>(i);
			// The phase runs at 0.001 * f a millisecond and the fall at 0.15
			// texels, both lines in the clock. x is bounded by its own sine
			// and y is not, but both are wrapped: the snow translates on both
			// axes, and one rule is easier to keep right than two.
			const float f = 0.1f * (1.0f + 1.0f / (1.0f + fi));
			const float phase = clockPhase(time, 0.001f * f, fi, extraMs);
			const float x = wrapTextureOffset(500.0f * sinf(phase), p_snow->getSize().x);
			const float y = wrapTextureOffset(
				scrollOffset(time, 0.15f, 0.0f, static_cast<float>(p_snow->getSize().y), extraMs) + 300.0f * cosf(phase),
				p_snow->getSize().y);

			Mat4 scroll = Mat4::scaling(snow.texelScale.x, snow.texelScale.y, 1.0f);
			scroll.translate(-x, -y, 0.0f);
			scroll.scale(s[i], s[i], s[i]);
			renderer.scrolledQuad(snow, scroll, screen, screen, Vec4f(1.0f, 1.0f, 1.0f, 0.65f * alphaFactor));
		}
	}

	// Clouds
	if(!inEditor && cloudy)
	{
		const TextureRef clouds = p_clouds->ref();

		int numLayers = 3;
		if(details == 0) numLayers = 1;
		else if(details == 1) numLayers = 2;

		for(int i = numLayers - 1; i >= 0; i--)
		{
			float s[] = {1.0f, 0.5f, 0.25f};
			const float fi = static_cast<float>(i);
			// The offset is 100 * i + 0.05 * time and the wobble reads
			// 0.02 * s of it, so both are a line in the clock. The wobble is
			// added after the reduction and the sum wrapped again: it is
			// bounded by its own sine, so whole periods stay whole periods.
			float x = scrollOffset(time, 0.05f, 100.0f * fi, static_cast<float>(p_clouds->getSize().x), extraMs);
			x += 2.0f * sinf(clockPhase(time, 0.001f * s[i], 2.0f * s[i] * fi + fi, extraMs));
			x = wrapTextureOffset(x, p_clouds->getSize().x);

			Mat4 scroll = Mat4::scaling(clouds.texelScale.x, clouds.texelScale.y, 1.0f);
			scroll.scale(s[i], s[i] * 2.0f, s[i]);
			scroll.translate(-x / s[i], 0.0f, 0.0f);
			scroll.rotate(15.0f + 5.0f * i, 0.0f, 0.0f, 1.0f);
			const float c = 1.0f - 0.05f * i;
			const float a = 0.175f - 0.05f * i;
			renderer.scrolledQuad(clouds, scroll, screen, screen, Vec4f(c, c, c, a));
		}
	}

	// Light
	if(lightColor != Vec3i(255, 255, 255))
	{
		renderer.setBlend(BM_MULTIPLY);
		const Vec3f tint = Vec3f(1.0f / 255.0f) * lightColor;
		renderer.rect(Vec2f(-100.0f, -100.0f), Vec2f(740.0f, 580.0f),
					  Vec4f(tint.r, tint.g, tint.b, 1.0f));
		renderer.setBlend(BM_NORMAL);
	}

	// Thunderstorm
	if(!inEditor && thunderstorm) lightning.render();

	if(toxic > 0.1f)
	{
		renderToxicEffect();
	}

	// Night vision
	if(shownNightVision && !inEditor)
	{
		const Vec2f screen[4] = {Vec2f(-100.0f, -100.0f), Vec2f(740.0f, -100.0f), Vec2f(740.0f, 580.0f), Vec2f(-100.0f, 580.0f)};
		{
			// The alpha channel becomes the light field: wiped to zero, then
			// the lights are added into it and nothing else is written.
			Renderer::ColorMaskScope alphaOnly(false, false, false, true);
			renderer.setBlend(BM_ZERO);
			renderer.rect(screen[0], screen[2], Vec4f(0.0f, 0.0f, 0.0f, 0.0f));
			renderer.setBlend(BM_ADD_ALL);
			renderObjects(RL_LIGHT, Vec2i(0, 0), Vec4f(1.0f), false);
			p_glowParticleSystem->render(fraction);
			p_gasParticleSystem->render(fraction, NIGHT_GAS_GLOW);
			if(thunderstorm) lightning.render();
		}
		{
			// darken everything unlit
			Renderer::ColorMaskScope colorOnly(true, true, true, false);
			const float c = 21.0f / 255.0f;
			renderer.setBlend(BM_DARKEN_UNLIT);
			renderer.rect(screen[0], screen[2], Vec4f(c, c, c, c));
			renderer.setBlend(BM_NORMAL);
		}

		// render the sparkle layer
		renderObjects(RL_SPARKLE, Vec2i(0, 0), Vec4f(1.0f), false);

		// render the noise
		renderer.setBlend(BM_MULTIPLY);
		renderer.setTexture(p_noise->ref());
		// The windows update() cut, and not a second copy of their size: the
		// two have to agree, and the tick is where the texture's real size
		// was asked about.
		const Vec2f o1 = static_cast<Vec2f>(noiseOffset1);
		const Vec2f o2 = static_cast<Vec2f>(noiseOffset2);
		const Vec2f w1 = static_cast<Vec2f>(noiseWindow1);
		const Vec2f w2 = static_cast<Vec2f>(noiseWindow2);
		const Vec2f uv1[4] = {o1, o1 + Vec2f(w1.x, 0.0f), o1 + w1, o1 + Vec2f(0.0f, w1.y)};
		const Vec2f uv2[4] = {o2, o2 + Vec2f(w2.x, 0.0f), o2 + w2, o2 + Vec2f(0.0f, w2.y)};
		const Vec4f green(0.4f, 1.0f, 0.4f, 1.0f);
		renderer.quad(renderer.state(), screen, uv1, green);
		renderer.quad(renderer.state(), screen, uv2, green);
		renderer.setBlend(BM_NORMAL);
	}

	// The shock waves bend everything up to here. The hint note and the speech
	// balloons come after, so that they stay readable, and so do the panel and
	// the GUI, which are drawn over the level.
	renderShockWaves(offset, fraction);

	// render the layer on which overlays are shown
	renderObjects(RL_OVERLAY, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);

	if(flash > 0.0f)
	{
		// draw the flash
		const Vec4f color = shownNightVision ? Vec4f(0.0f, 1.0f, 0.0f, min(0.75f, actualFlash))
											 : Vec4f(1.0f, 1.0f, 1.0f, min(0.5f, actualFlash));
		renderer.rect(Vec2f(-100.0f, -100.0f), Vec2f(740.0f, 580.0f), color);
	}

	// The light changing: the cover over everything above
	if(lightChangeTicks >= 0)
	{
		renderer.setBlend(BM_NORMAL);
		renderer.rect(Vec2f(-100.0f, -100.0f), Vec2f(740.0f, 580.0f), lightChangeCover());

		// The one thing this draw tells the tick, and it reaches nothing but
		// the picture: the whole cover has been on screen over the old light.
		if(lightOpenTicks < 0 && lightChangeTicks >= LIGHT_CLOSE_TICKS) lightCoverDrawn = true;
	}

	renderer.pop();
}

float Level::getTickFraction() const
{
	const Engine& engine = Engine::inst();
	if(engine.getTime() == tickedAt) return engine.getTickFraction();

	// Stopped: drawn where the last frame drew it. Back at the tick it would
	// jump back by up to a tick's movement the moment the game pauses.
	return engine.drawsBetweenTicks() && !inEditor ? heldFraction : 0.0f;
}

float Level::getTickFractionMs() const
{
	return 20.0f * getTickFraction();
}

void Level::update()
{
	clearAIFlags(Vec2i(-1, -1));

	// The night vision's noise, on the tick like everything else that moves:
	// two windows cut out of the noise texture at a fresh place every tick and
	// stretched over the screen. Their size and range come from the texture
	// really loaded, since a skin may bring one smaller than 300x240: past its
	// edge a sample wraps or smears, and in an atlas page reads the neighbour.
	const Vec2i noiseSize = p_noise ? p_noise->getSize() : Vec2i(0, 0);
	noiseWindow1 = Vec2i(min(200, noiseSize.x), min(160, noiseSize.y));
	noiseWindow2 = Vec2i(min(300, noiseSize.x), min(240, noiseSize.y));
	noiseOffset1 = Vec2i(random(0, noiseSize.x - noiseWindow1.x),
						 random(0, noiseSize.y - noiseWindow1.y));
	noiseOffset2 = Vec2i(random(0, noiseSize.x - noiseWindow2.x),
						 random(0, noiseSize.y - noiseWindow2.y));

	// Sort first and add the new objects after that: this way they come last on
	// their first tick, whatever their row, as in 1.1.2, and only then take
	// their place in the walk order. Sorting after adding would walk a new
	// diamond before the belt it lies on, and its ride would begin a tick late.
	// Level::render() sorts as well, which changes nothing here (walkorder.h):
	// this call is what makes a tick independent of the frames painted.
	sortObjects();
	removeOldObjects();
	addNewObjects();

	// Begin the frame
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		(*i)->frameBegin();
	}

	// And the icons in the HUD fade on the same tick as the objects.
	for(int i = 0; i < 2; i++)
	{
		if(hudIconFlash[i] > 0.0f)
		{
			hudIconFlash[i] *= FLASH_DECAY;
			if(hudIconFlash[i] < 1.0f / 256.0f) hudIconFlash[i] = 0.0f;
		}
	}

	// Move the objects
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		(*i)->update();
		if((*i)->toBeRemoved()) removeObject(*i);
	}

	// process the electronics
	Electronics::updateAll(*this);

	// update the particle systems
	p_particleSystem->update();
	p_fireParticleSystem->update();
	p_glowParticleSystem->update();
	p_backParticleSystem->update();
	p_gasParticleSystem->update();
	p_backGasParticleSystem->update();
	p_rainParticleSystem->update();

	// Let the AI traces fade, one step per tick off every cell that still
	// carries one.
	for(int i = 0; i < WIDTH * HEIGHT; i++)
	{
		uint trace = p_aiFlags[i] & 0xFFFFFF00;
		if(trace) p_aiFlags[i] -= 0x100;
	}

	// Have enough diamonds been collected?
	if(!inEditor && p_exit)
	{
		if(p_exit->isGhost() && getNumDiamondsCollected() >= numDiamondsNeeded)
		{
			// make the exit appear
			p_exit->setGhost(false);
			Engine::inst().playSound("exit.ogg", false, 0.0f, 100);

			// stars
			ParticleSystem::Particle p;
			for(int i = 0; i < 150; i++)
			{
				p.lifetime = static_cast<ushort>(random(50, 100));
				p.damping = 0.95f;
				p.gravity = 0.0f;
				p.positionOnTexture = Vec2b(0, 32);
				p.sizeOnTexture = Vec2b(16, 16);
				p.position = p_exit->getPosition() * 16 + Vec2i(8, 8);
				const float r = random(0.0f, 6.283f);
				p.velocity = random(2.0f, 5.0f) * Vec2f(sinf(r), cosf(r));
				p.color = Vec4f(random(0.75f, 1.0f), random(0.75f, 1.0f), random(0.75f, 1.0f), random(0.25f, 0.9f));
				p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
				p.rotation = random(0.0f, 10.0f);
				p.deltaRotation = random(-0.1f, 0.1f);
				p.size = random(0.25f, 0.8f);
				p.deltaSize = random(0.0f, 0.01f);
				if(randomInt() % 2) p_particleSystem->addParticle(p);
				else p_fireParticleSystem->addParticle(p);
			}
		}
	}

	// Rain
	if(!inEditor && raining)
	{
		int r = 10;
		int details = Engine::inst().getDetails();
		if(details == 0) r = 30;
		else if(details == 1) r = 20;
		for(int x = 0; x < WIDTH; x++)
		{
			for(int y = 0; y < HEIGHT; y++)
			{
				Vec2i pos(x, y);
				uint l0 = getTileAt(0, pos);
				if(l0 != 0)
				{
					const TileSet::TileInfo& t0 = p_tileSet->getTileInfo(l0);
					if(t0.type == 0)
					{
						uint l1 = getTileAt(1, pos);
						if(!l1)
						{
							if(random(0, r) == 0)
							{
								ParticleSystem::Particle p;
								p.lifetime = static_cast<ushort>(random(5, 10));
								p.damping = 0.95f;
								p.gravity = 0.1f;
								p.positionOnTexture = Vec2b(96, 32);
								p.sizeOnTexture = Vec2b(16, 16);
								p.position = 16 * pos + Vec2i(random(0, 15), random(0, 15));
								const float c = random(0.4f, 0.6f);
								p.color = Vec4f(c, c, c, random(0.1f, 0.2f));
								p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
								p.rotation = random(0.0f, 10.0f);
								p.deltaRotation = random(-0.1f, 0.1f);
								p.size = random(0.25f, 0.3f);
								p.deltaSize = random(-0.002f, -0.001f);

								for(int i = 0; i < 8; i++)
								{
									const float r = random(0.0f, 6.283f);
									p.velocity = random(2.0f, 3.0f) * Vec2f(sinf(r), cosf(r));
									p_rainParticleSystem->addParticle(p);
								}
							}
						}
					}
				}
			}
		}
	}

	// Thunderstorm
	if(!inEditor && thunderstorm)
	{
		if(lightningCounter)
		{
			lightning.update();
			lightningCounter--;

			if(lightningCounter == 10)
			{
				addFlash(random(1.5f, 3.0f));
				flashJitter = random(0.5f, 1.0f);
				Engine::inst().playSound("thunder.ogg", false, 0.2f, 100);
			}
			else if(random(0, 700) == 0)
			{
				addFlash(random(0.5f, 1.0f));
				flashJitter = random(0.5f, 1.0f);
			}
		}
		else
		{
			lightning.generate();
			lightningCounter = random(50, 700);
		}
	}

	if(cameraShake > 0.0f)
	{
		cameraShake -= 0.02f;
		if(cameraShake < 0.0f) cameraShake = 0.0f;
	}

	if(flash > 0.0f)
	{
		flash *= 0.8f;
		if(flash < 1.0f / 256.0f)
		{
			flash = 0.0f;
			flashJitter = 0.0f;
		}

		actualFlash = flash * random(1.0f - flashJitter, 1.0f + flashJitter);
	}
	else actualFlash = 0.0f;

	if(toxic > 0.0f)
	{
		toxic *= 0.95f;
		if(toxic < 1.0f / 256.0f) toxic = 0.0f;
	}

	for(uint i = 0; i < shockWaves.size(); )
	{
		if(++shockWaves[i].age >= SHOCK_WAVE_TICKS) shockWaves.erase(shockWaves.begin() + i);
		else i++;
	}

	// The light changing: the picture takes the new light once a frame has
	// shown the whole cover over the old one, and the cover is gone once it
	// has opened again.
	if(lightOpenTicks >= 0)
	{
		if(++lightOpenTicks >= LIGHT_OPEN_TICKS) lightChangeTicks = lightOpenTicks = -1;
	}
	else if(lightChangeTicks >= 0)
	{
		lightChangeTicks++;
		if(lightCoverDrawn)
		{
			shownNightVision = nightVision;
			lightOpenTicks = 0;
		}
	}

	counter++;
	time += 20;

	Engine& engine = Engine::inst();
	tickedAt = engine.getTime() + engine.getLogicRate();

	// The clock the frame oracle runs on - see Engine::sceneTick: the level's
	// own, which starts at zero with the screen, as GS_Loading and GS_Credits
	// report theirs.
	// Not behind BLOCKS5_TEST_HOOKS: the builds pass that define to a few
	// named sources, level.cpp not among them, so a guarded line here would
	// never be compiled.
	Engine::inst().sceneTick = static_cast<uint>(time);
}

void Level::renderTiles(int layer,
						const Vec2i& offset,
						const Vec4f& color)
{
	// Before the matrix is pushed, so that nothing has to be popped again.
	// There is no tile set only where not even the default skin's would load;
	// loadSkin() has toasted the skin the level asked for if it was another
	// one, and the log has the rest.
	if(!isValidLayer(layer) || !p_tileSet) return;

	Renderer& renderer = Renderer::inst();
	renderer.push();
	renderer.translate(static_cast<float>(offset.x), static_cast<float>(offset.y));

	std::vector<QuadVertex>& vertices = tileVertices[layer];

	// Built only where layerDirty says the grid changed. load(),
	// allocateTiles(), setTileAt(), setTileSet(), invalidate() and loadSkin()
	// set it, which covers every way a tile or the picture it is cut from can
	// move - a skin change moves every tile without changing a single id.
	if(layerDirty & (1 << layer))
	{
		// Not reserved: clear() keeps the capacity, so a layer grows to its
		// size once and never allocates again, and reserving the 64 KB
		// ceiling would only cost the editor's five nearly empty palettes.
		vertices.clear();

		for(int x = 0; x < WIDTH; x++)
		{
			for(int y = 0; y < HEIGHT; y++)
			{
				const Vec2i p(x, y);
				const Vec2f corner(static_cast<float>(p.x * TileSet::TILE_SIZE),
								   static_cast<float>(p.y * TileSet::TILE_SIZE));
				p_tileSet->writeTile(getTileAt(layer, p), corner, vertices);
			}
		}

		layerDirty &= ~(1 << layer);
	}

	p_tileSet->drawVertices(vertices.empty() ? 0 : &vertices[0],
							static_cast<uint>(vertices.size()), color);

	renderer.pop();
}

void Level::renderObjects(RenderLayer layer,
						  const Vec2i& offset,
						  const Vec4f& color,
						  bool shadow)
{
	// The passes that bring a texture of their own: the wires draw untextured
	// and the three lava passes bind lava_edges or the lava itself.
	const uint ownTexture = RL_WIRE | RL_LAVA_EDGE | RL_LAVA_BACK | RL_LAVA_FRONT;
	if(!(layer & ownTexture)) Renderer::inst().setTexture(p_sprites->ref());

	// Nothing on this layer, nothing to walk. The bind above comes first on
	// purpose: the renderer's current texture outlives the call and every
	// pass leaves the sprite sheet in it, so an empty pass must not leave
	// something else behind for whatever draws next.
	if(!(renderLayersPresent & layer)) return;

	// One pass over one layer is one draw of the renderer's, or a few where
	// an object in the middle of it changes the texture or the blend.
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		// Most objects draw on one or two of the twelve layers, so most of
		// this walk is a matrix bracket and a virtual call that would draw
		// nothing. The mask is a plain member, so asking costs a load.
		if(!((*i)->getRenderLayers() & layer)) continue;

		if(!shadow || (shadow && !((*i)->getFlags() & Object::OF_NO_SHADOW)))
		{
			(*i)->shadowPass = shadow;
			(*i)->render(layer, offset, color);
		}
	}
}

void Level::sortObjects()
{
	sortIntoWalkOrder(objects);

	// Which layers have anything on them at all: renderObjects() skips the
	// walk of an empty one, and render() the lava's passes through a texture,
	// which the renderer must flush for.
	renderLayersPresent = 0;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
		renderLayersPresent |= (*i)->getRenderLayers();
}

void Level::renderLava(RenderLayer layer,
						Texture* p_texture,
						BlendMode composeBlend)
{
	Engine& engine = Engine::inst();
	Renderer& renderer = Renderer::inst();

	// A power of two like the frame's own texture, since WebGL 1 restricts
	// the others. Under the caller's transform, so a texel lands on the
	// frame pixel it stands for.
	const Vec2i size(1024, 512);
	const uint target = engine.acquireOffscreenTexture(size);
	if(!engine.beginRenderToTexture(target, size, true))
	{
		if(target) engine.releaseOffscreenTexture(target);
		return;
	}

	renderer.clear(Vec4f(0.0f, 0.0f, 0.0f, 0.0f));
	renderer.setBlend(BM_ADDITIVE);
	renderer.setTexture(p_texture->ref());
	renderObjects(layer, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);
	if(layer == RL_LAVA_BACK)
	{
		// The second bake over the first, by an amount that drifts in time
		// and across the level (Lava::onRender), so the surface boils.
		secondLavaBake = true;
		renderer.setTexture(p_lava[2]->ref());
		renderObjects(layer, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);
		secondLavaBake = false;
	}

	if(renderLayersPresent & RL_LAVA_EDGE)
	{
		// The edge's alpha takes that much of the lava away, all four
		// channels, so the frame shows through by as much and a soft edge
		// gives a soft cut. Where two pieces overlap, both take their share.
		Texture* p_lavaEdges = Manager<Texture>::inst().request("lava_edges.png");
		renderer.setTexture(p_lavaEdges->ref());
		renderer.setBlend(BM_ERASE);
		renderObjects(RL_LAVA_EDGE, Vec2i(0, 0), Vec4f(1.0f, 1.0f, 1.0f, 1.0f), false);
		p_lavaEdges->release();
	}

	renderer.setBlend(BM_NORMAL);
	engine.endRenderToTexture();

	// The texture's rows run bottom up, as GL draws them, and the picture
	// fills its top left 640x480.
	const Vec2f s = static_cast<Vec2f>(engine.getScreenSize());
	const Vec2f corners[4] = {Vec2f(0.0f, 0.0f), Vec2f(s.x, 0.0f), s, Vec2f(0.0f, s.y)};
	Vec2f uvs[4];
	for(int i = 0; i < 4; i++)
		uvs[i] = Vec2f(corners[i].x / size.x, 1.0f - corners[i].y / size.y);
	renderer.push();
	renderer.loadIdentity();
	renderer.quad(RenderState(TextureRef(target, Vec2f(1.0f, 1.0f)), composeBlend), corners, uvs, Vec4f(1.0f, 1.0f, 1.0f, 1.0f));
	renderer.pop();

	// Back in the pool while the quad still waits in the batch: the next
	// beginRenderToTexture flushes before it draws into the texture again.
	engine.releaseOffscreenTexture(target);
}

void Level::renderShine(float intensity,
						float size,
						const Vec2f& offset)
{
	Engine::inst().renderSprite(p_shine, offset + Vec2f(-56.0f, -56.0f), Vec2i(0, 0), Vec2i(128, 128), Vec4f(intensity * shineScale), false, 0.0f, size);
}

void Level::setShineScale(float shineScale)
{
	this->shineScale = shineScale;
}

namespace
{
	// A value in [-1, 1] for one point of a beam: steady for as long as the
	// seed is, different from its neighbours along the beam. The caller's bare
	// glowJitter would make every point breathe in unison, which reads as the
	// beam pulsing rather than light scattering along it; a random() per point
	// would draw from the shared generator the logic reads, and a varying
	// number of times, since the beam's length moves with its mirrors. The
	// hash is the usual fract(sin(x) * large): no state, no draws.
	//
	// In float the fraction resolves 1/256 where |h| passes 32768, nearly half
	// the points, and 1/512 over most of the rest. Measured over 200 points of
	// each of 2001 seeds it is still a hash: uniform on [-1, 1] (rms 0.5772
	// against the ideal 0.5774), deciles flat within 3%, neighbours correlated
	// at -0.002, 0.2% of neighbouring pairs equal.
	float pointJitter(float seed, int index)
	{
		float h = sinf(seed * 12.9898f + index * 78.233f) * 43758.5453f;
		h -= floorf(h);
		return h * 2.0f - 1.0f;
	}
}

void Level::renderBeamShines(const std::list<Vec2f>& beam,
							 const std::list<Vec2f>& drawnBeam,
							 const Vec2i& origin,
							 float intensity,
							 float size,
							 float jitter,
							 float seed)
{
	if(beam.empty() || beam.size() != drawnBeam.size()) return;

	// A beam holds a point every four pixels, and a glow on every fourth of
	// them carries the light along it. The field goes as intensity * size /
	// spacing, and the size is the delicate half: the disc is 128 * size
	// pixels across, so below about 0.25 the next glow's centre falls outside
	// it, and since the night vision darkens by this field, the beam between
	// two glows that no longer meet comes out dark rather than dim.
	//
	// The corners are drawn whatever the count: a corner is a mirror, the one
	// place along a beam the light really is brightest, and a stride of four
	// would miss it three times in four. So are the two ends: the emitter, and
	// whatever the beam stops against.
	Vec2f previous(0.0f);
	int n = 0;

	std::list<Vec2f>::const_iterator drawn = drawnBeam.begin();
	for(std::list<Vec2f>::const_iterator i = beam.begin(); i != beam.end(); ++i, ++drawn, n++)
	{
		std::list<Vec2f>::const_iterator after = i;
		++after;

		bool corner = (i == beam.begin() || after == beam.end());
		if(!corner)
		{
			// The step in against the step out, as a cross product rather
			// than a comparison: the walk snaps the point at a mirror onto
			// the mirror's own centre, so the step into a corner is shorter
			// than a whole one and two steps of unequal length along one
			// straight run would otherwise read as a turn.
			const Vec2f in(*i - previous);
			const Vec2f out(*after - *i);
			corner = (in.x * out.y != in.y * out.x);
		}

		previous = *i;
		if(n % 4 && !corner) continue;

		renderShine(intensity, size + jitter * pointJitter(seed, n),
					*drawn - origin - Vec2f(7.5f, 7.5f));
	}
}

Vec2f Level::getDrawnBeamPoint(const Vec2f& point,
							   const BeamAnchor& anchor) const
{
	// Whole pixels on both sides, as the trace read the shown position and
	// as Object::render() places the sprite, so a beam leaves an emitter
	// exactly where its art is.
	Vec2f p(point);
	const Object* p_x = getObjectByUID(anchor.uidX);
	if(p_x) p.x += static_cast<float>(p_x->getDrawnPositionInPixels().x - anchor.shownAt.x);
	const Object* p_y = getObjectByUID(anchor.uidY);
	if(p_y) p.y += static_cast<float>(p_y->getDrawnPositionInPixels().y - anchor.shownAt.y);
	return p;
}

// Only the corners are anchored: a point between two of them took its
// coordinate along the run from the run's start, and moving it with that
// alone would carry it past the run's end whenever the start moves and the
// end does not. It keeps its share of the run instead. The corners are
// found as renderBeamShines() finds them.
void Level::getDrawnBeam(const std::list<Vec2f>& beam,
						 const std::vector<BeamAnchor>& anchors,
						 std::list<Vec2f>* p_drawnOut) const
{
	p_drawnOut->clear();
	if(beam.size() != anchors.size())
	{
		*p_drawnOut = beam;
		return;
	}

	if(beam.empty()) return;

	const std::vector<Vec2f> points(beam.begin(), beam.end());
	const size_t n = points.size();

	size_t a = 0;
	Vec2f drawnA = getDrawnBeamPoint(points[0], anchors[0]);
	p_drawnOut->push_back(drawnA);

	for(size_t i = 1; i < n; i++)
	{
		if(i != n - 1)
		{
			const Vec2f in(points[i] - points[i - 1]);
			const Vec2f out(points[i + 1] - points[i]);
			if(in.x * out.y == in.y * out.x) continue;
		}

		const Vec2f drawnB = getDrawnBeamPoint(points[i], anchors[i]);
		const Vec2f shiftA = drawnA - points[a];
		const Vec2f shiftB = drawnB - points[i];
		const Vec2f ab = points[i] - points[a];
		const float lenSq = ab.lengthSq();
		for(size_t k = a + 1; k < i; k++)
		{
			// Both ends moved alike, which is every run of a beam at rest:
			// the point moves alike too, bit for bit.
			if(shiftA == shiftB) p_drawnOut->push_back(points[k] + shiftA);
			else
			{
				const float t = (lenSq > 0.0f) ? ((points[k] - points[a]) ^ ab) / lenSq : 0.0f;
				p_drawnOut->push_back(drawnA + (drawnB - drawnA) * t);
			}
		}

		p_drawnOut->push_back(drawnB);
		a = i;
		drawnA = drawnB;
	}
}

bool Level::isFreeAt(const Vec2i& position,
					 int* p_tileTypeOut)
{
	// Does a solid tile block the way?
	uint tileID = getTileAt(1, position);
	if(tileID)
	{
		const TileSet::TileInfo& tileInfo = p_tileSet->getTileInfo(tileID);
		if(p_tileTypeOut) *p_tileTypeOut = tileInfo.type;
		switch(tileInfo.type)
		{
		case 1:
		case 2:
			return false;
			break;
		}
	}

	// Objects?
	std::vector<Object*> objects = getObjectsAt(position);
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getFlags() & Object::OF_MASSIVE) return false;
	}

	return true;
}

bool Level::isFreeAt2(const Vec2i& positionInPixels,
					  Object* p_except,
					  Object** pp_objectOut,
					  Vec2i* p_tileOut,
					  float radiusSq)
{
	Vec2i position = positionInPixels / 16;
	*pp_objectOut = 0;

	const Vec2i q[] = {Vec2i(0, 0), Vec2i(-1, 0), Vec2i(1, 0), Vec2i(0, -1), Vec2i(0, 1)};
	for(int i = 0; i < sizeof(q) / sizeof(Vec2i); i++)
	{
		// Does a solid tile block the way?
		const Vec2i tilePos = (positionInPixels + q[i]) / 16;
		const uint tileID = getTileAt(1, tilePos);
		if(tileID)
		{
			const TileSet::TileInfo& tileInfo = p_tileSet->getTileInfo(tileID);
			switch(tileInfo.type)
			{
			case 1:
			case 2:
				*p_tileOut = tilePos;
				return false;
				break;
			}
		}
	}

	// test the objects around it
	const Vec2i p[] = {Vec2i(0, 0), Vec2i(-2, 0), Vec2i(-1, 0), Vec2i(1, 0), Vec2i(2, 0), Vec2i(0, -2), Vec2i(0, -1), Vec2i(0, 1), Vec2i(0, 2)};
	Object* p_closestObject = 0;
	float closestDist = 0.0f;
	for(int i = 0; i < sizeof(p) / sizeof(Vec2i); i++)
	{
		const std::vector<Object*>& allObjectsHere = getAllObjectsAt(position + p[i]);
		for(std::vector<Object*>::const_iterator j = allObjectsHere.begin(); j != allObjectsHere.end(); ++j)
		{
			Object* const p_obj = *j;
			if(p_obj != p_except &&
			   (p_obj->getFlags() & Object::OF_MASSIVE) &&
			   !(p_obj->getFlags() & Object::OF_PROXY) &&
			   p_obj->isAlive() &&
			   !p_obj->isGhost() &&
			   !p_obj->isTeleporting() &&
			   !p_obj->isFalling())
			{
				const float dist = (static_cast<Vec2f>(p_obj->getShownPositionInPixels()) + Vec2f(7.5f, 7.5f) - positionInPixels).lengthSq();
				if(dist <= radiusSq && (!p_closestObject || dist < closestDist))
				{
					p_closestObject = p_obj;
					closestDist = dist;
				}
			}
		}
	}

	if(p_closestObject)
	{
		*pp_objectOut = p_closestObject;
		return false;
	}

	return true;
}

Object* Level::getFrontObjectAt(const Vec2i& position)
{
	if(!isValidPosition(position)) return 0;

	// pick out every object at this position
	Object* p_minObj = 0;
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && !(p_obj->getFlags() & Object::OF_PROXY))
		{
			if(!p_minObj) p_minObj = p_obj;
			else if(p_obj->getDepth() < p_minObj->getDepth()) p_minObj = p_obj;
		}
	}

	return p_minObj;
}

Object* Level::getBackObjectAt(const Vec2i& position)
{
	if(!isValidPosition(position)) return 0;

	// pick out every object at this position
	Object* p_maxObj = 0;
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && !(p_obj->getFlags() & Object::OF_PROXY))
		{
			if(!p_maxObj) p_maxObj = p_obj;
			else if(p_obj->getDepth() > p_maxObj->getDepth()) p_maxObj = p_obj;
		}
	}

	return p_maxObj;
}

std::vector<Object*> Level::getObjectsAt(const Vec2i& position)
{
	// pick out every object at this position
	std::vector<Object*> result;
	if(!isValidPosition(position)) return result;
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && !(p_obj->getFlags() & Object::OF_PROXY))
		{
			// add to the list
			result.push_back(p_obj);
		}
	}

	return result;
}

std::vector<Object*> Level::getObjectsAt2(const Vec2i& position,
										  float radiusSq)
{
	std::vector<Object*> result;

	Vec2f positionInPixels = Vec2f(7.5f, 7.5f) + position * 16;
	Vec2i p[] = {Vec2i(0, 0), Vec2i(-2, 0), Vec2i(-1, 0), Vec2i(1, 0), Vec2i(2, 0), Vec2i(0, -2), Vec2i(0, -1), Vec2i(0, 1), Vec2i(0, 2)};
	for(int i = 0; i < sizeof(p) / sizeof(Vec2i); i++)
	{
		const std::vector<Object*>& allObjectsHere = getAllObjectsAt(position + p[i]);
		for(std::vector<Object*>::const_iterator j = allObjectsHere.begin(); j != allObjectsHere.end(); ++j)
		{
			Object* const p_obj = *j;
			if(p_obj->isAlive() && !p_obj->isGhost() && !(p_obj->getFlags() & Object::OF_PROXY))
			{
				const float dist = (static_cast<Vec2f>(p_obj->getShownPositionInPixels()) + Vec2f(7.5f, 7.5f) - positionInPixels).lengthSq();
				if(dist <= radiusSq) result.push_back(p_obj);
			}
		}
	}

	return result;
}

const std::vector<Object*>& Level::getAllObjectsAt(const Vec2i& position)
{
	// pick out every object at this position
	if(!isValidPosition(position)) return emptyObjectList;
	return p_objectsAt[position.y * WIDTH + position.x];
}

Elevator* Level::getElevatorAt(const Vec2i& position)
{
	if(!isValidPosition(position)) return 0;

	// pick out every object at this position
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && p_obj->getType() == "Elevator")
		{
			return static_cast<Elevator*>(p_obj);
		}
	}

	return 0;
}

Rail* Level::getRailAt(const Vec2i& position)
{
	if(!isValidPosition(position)) return 0;

	// pick out every object at this position
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && p_obj->getType() == "Rail")
		{
			return static_cast<Rail*>(p_obj);
		}
	}

	return 0;
}

Player* Level::getPlayerAt(const Vec2i& position)
{
	if(!isValidPosition(position)) return 0;

	// pick out every object at this position
	const std::vector<Object*>& theList = p_objectsAt[position.y * WIDTH + position.x];
	for(std::vector<Object*>::const_iterator i = theList.begin(); i != theList.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj->isAlive() && !p_obj->isGhost() && p_obj->getType() == "Player")
		{
			return static_cast<Player*>(p_obj);
		}
	}

	return 0;
}

bool Level::isValidPosition(const Vec2i& position) const
{
	return position.x >= 0 && position.y >= 0 &&
		   position.x < WIDTH && position.y < HEIGHT;
}

// The layer needs checking exactly as the position does: the index is
// layer * WIDTH * HEIGHT + ...
bool Level::isValidLayer(int layer) const
{
	return layer >= 0 && layer < NUM_LAYERS;
}

uint Level::getTileAt(int layer,
					  const Vec2i& position) const
{
	// Outside the level ~0, an id no tile has: TileSet::getTileInfo() answers
	// badTile for it, and the editor's transition tool takes it for no ground.
	return isValidPosition(position) && isValidLayer(layer)
		   ? p_tiles[layer * WIDTH * HEIGHT + position.y * WIDTH + position.x] & 0x000000FF : -1;
}

void Level::setTileAt(int layer,
					  const Vec2i& position,
					  uint tile)
{
	if(isValidPosition(position) && isValidLayer(layer))
	{
		int index = layer * WIDTH * HEIGHT + position.y * WIDTH + position.x;
		p_tiles[index] = tile;
		setTileDestroyTimeAt(layer, position, p_tileSet->getTileInfo(tile).destroyTime);
		layerDirty |= 1 << layer;
	}
}

uint Level::getTileDestroyTimeAt(int layer,
								 const Vec2i& position) const
{
	return isValidPosition(position) && isValidLayer(layer)
		   ? (p_tiles[layer * WIDTH * HEIGHT + position.y * WIDTH + position.x] & 0xFFFFFF00) >> 8 : 1;
}

void Level::setTileDestroyTimeAt(int layer,
								 const Vec2i& position,
								 uint destroyTime)
{
	if(isValidPosition(position) && isValidLayer(layer))
	{
		int index = layer * WIDTH * HEIGHT + position.y * WIDTH + position.x;
		p_tiles[index] &= ~0xFFFFFF00;
		p_tiles[index] |= destroyTime << 8;
	}
}

bool Level::clearPosition(const Vec2i& position,
						  const std::string& except)
{
	// delete every object at this spot
	const std::vector<Object*> objects = getObjectsAt(position);
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() != except) removeObject(*i);
	}

	return !objects.empty();
}

void Level::turnArrows()
{
	bool playSound = false;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Arrow")
		{
			Arrow* p_arrow = reinterpret_cast<Arrow*>(*i);
			p_arrow->turn();
			playSound = true;
		}
	}

	if(playSound) Engine::inst().playSound("magnet.ogg", false, 0.15f, 100);
}

bool Level::changeBarrages(uint color)
{
	std::vector<Barrage*> changed;

	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Barrage")
		{
			Barrage* p_barrage = reinterpret_cast<Barrage*>(*i);
			if(p_barrage->getColor() == color)
			{
				if(p_barrage->change()) changed.push_back(p_barrage);
				else
				{
					// change every previous barrage back
					for(std::vector<Barrage*>::const_iterator j = changed.begin(); j != changed.end(); ++j) (*j)->change();
					Engine::inst().playSound("barrageswitch_failed.ogg", false, 0.0f, 100);
					return false;
				}
			}
		}
	}

	if(!changed.empty()) Engine::inst().playSound("barrageswitch.ogg", false, 0.0f, 100);
	return true;
}

bool Level::changeBarrages2(uint color,
						   bool up)
{
	std::vector<Barrage2*> changed;

	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Barrage2")
		{
			Barrage2* p_barrage = reinterpret_cast<Barrage2*>(*i);
			if(p_barrage->getColor() == color)
			{
				int code = p_barrage->change(up);
				if(code == 1) changed.push_back(p_barrage);
				else if(code == -1)
				{
					// change every previous barrage back
					for(std::vector<Barrage2*>::const_iterator j = changed.begin(); j != changed.end(); ++j)
					{
						(*j)->change(!up);
					}

					Engine::inst().playSound("barrageswitch_failed.ogg", false, 0.0f, 100);
					return false;
				}
			}
		}
	}

	if(!changed.empty()) Engine::inst().playSound("barrageswitch.ogg", false, 0.0f, 100);
	return true;
}

int Level::fireCannons(uint color)
{
	int c = 0;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Cannon")
		{
			Cannon* p_cannon = reinterpret_cast<Cannon*>(*i);
			if(p_cannon->getColor() == color)
			{
				if(p_cannon->fire()) c++;
			}
		}
	}

	if(c) Engine::inst().playSound("cannon_fire.ogg", false, 0.05f, 100);

	return c;
}

int Level::rotateCannons(uint color)
{
	int c = 0;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Cannon")
		{
			Cannon* p_cannon = reinterpret_cast<Cannon*>(*i);
			if(p_cannon->getColor() == color)
			{
				p_cannon->rotate();
				c++;
			}
		}
	}

	if(c) Engine::inst().playSound("cannon_turn.ogg", false, 0.05f);

	return c;
}

const std::string& Level::getTitle() const
{
	return title;
}

void Level::setTitle(const std::string& title)
{
	this->title = title;
}

std::string Level::getSkin(uint index) const
{
	if(index >= SKIN_MAX) return "";
	return requestedSkin[index];
}

bool Level::setSkin(uint index,
					const std::string& skin)
{
	if(index >= SKIN_MAX) return false;
	if(this->requestedSkin[index] == skin) return false;
	this->skin[index] = this->requestedSkin[index] = skin;
	loadSkin();
	return true;
}

// The error level takes the place of a file that will not load; all three of
// load()'s failure paths (broken XML, no <Level>, the wrong size) meet here,
// and so does the message. The caller's filename is restored afterwards, so
// the log lines go on naming the file that was meant.
bool Level::loadErrorLevel()
{
	if(loadingErrorLevel) return false;

	const std::string wanted(filename);

	// Not for the palette levels cat<N>.xml, which belong to the game. In the
	// preview without a sound, or stepping through a broken campaign would
	// beep at every key press. Only the bare filename: the full path leads
	// through the archive, password and all.
	if(!inCat)
	{
		const std::string::size_type slash = wanted.find_last_of('/');
		Engine::inst().showToast(Engine::TOAST_ERROR,
								 localizeString("$ERROR_LEVEL_INVALID") + " \"" +
								 (slash == std::string::npos ? wanted : wanted.substr(slash + 1)) + "\"",
								 0.0f, inPreview);
	}

	loadingErrorLevel = true;
	const bool ok = load(p_errorLevelFilename);
	loadingErrorLevel = false;
	filename = wanted;
	return ok;
}

void Level::allocateTiles()
{
	if(p_tiles) return;

	const int n = NUM_LAYERS * WIDTH * HEIGHT;
	p_tiles = new uint[n];
	for(int i = 0; i < n; i++) p_tiles[i] = 0;

	p_objectsAt = new std::vector<Object*>[WIDTH * HEIGHT];

	p_aiFlags = new uint[WIDTH * HEIGHT];
	memset(p_aiFlags, 0, WIDTH * HEIGHT * sizeof(uint));

	layerDirty = ~0;
}

bool Level::isInEditor() const
{
	return inEditor;
}

void Level::setInEditor(bool inEditor)
{
	this->inEditor = inEditor;
}

bool Level::isInCat() const
{
	return inCat;
}

void Level::setInCat(bool inCat)
{
	this->inCat = inCat;
}

bool Level::isInPreview() const
{
	return inPreview;
}

void Level::setInPreview(bool inPreview)
{
	this->inPreview = inPreview;
}

bool Level::isInMenu() const
{
	return inMenu;
}

void Level::setInMenu(bool inMenu)
{
	this->inMenu = inMenu;
}

TileSet* Level::getTileSet()
{
	return p_tileSet;
}

void Level::setTileSet(TileSet* p_tileSet)
{
	if(p_tileSet == this->p_tileSet) return;

	// release the old tile set
	if(this->p_tileSet) this->p_tileSet->release();

	// take on the new one
	this->p_tileSet = p_tileSet;
	if(p_tileSet) p_tileSet->addRef();

	layerDirty = ~0;
}

ParticleSystem* Level::getParticleSystem()
{
	return p_particleSystem;
}

ParticleSystem* Level::getFireParticleSystem()
{
	return p_fireParticleSystem;
}

ParticleSystem* Level::getGlowParticleSystem()
{
	return p_glowParticleSystem;
}

ParticleSystem* Level::getBackParticleSystem()
{
	return p_backParticleSystem;
}

ParticleSystem* Level::getGasParticleSystem()
{
	return p_gasParticleSystem;
}

ParticleSystem* Level::getBackGasParticleSystem()
{
	return p_backGasParticleSystem;
}

Texture* Level::getParticlesTexture()
{
	return p_particleSprites;
}

Texture* Level::getSpritesTexture()
{
	return p_sprites;
}

bool Level::isSecondLavaBake() const
{
	return secondLavaBake;
}

uint Level::getNumLavas() const
{
	return numLavas;
}

void Level::countLava(int change)
{
	numLavas += change;
}

Texture* Level::getBackground()
{
	return p_background;
}

Texture* Level::getHint()
{
	return p_hint;
}

Font* Level::getHintFont()
{
	return p_hintFont;
}

bool Level::isHintScroll() const
{
	return hintScroll;
}

Presets* Level::getPresets()
{
	return p_presets;
}

Object* Level::getObjectByUID(uint uid) const
{
	if(!uid) return 0;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getUID() == uid) return *i;
	}
	return 0;
}

const std::vector<Object*>& Level::getObjects() const
{
	return objects;
}

Player* Level::getActivePlayer()
{
	return p_activePlayer;
}

bool Level::dismissDisplay()
{
	// Only on the field the player stands on: that is where the note they are
	// reading stands. Object::dismiss() returns false everywhere else.
	if(!p_activePlayer) return false;

	const std::vector<Object*>& here = getAllObjectsAt(p_activePlayer->getPosition());
	for(std::vector<Object*>::const_iterator i = here.begin(); i != here.end(); ++i)
	{
		if((*i)->dismiss()) return true;
	}

	return false;
}

bool Level::isDisplayShown()
{
	if(!p_activePlayer) return false;

	const std::vector<Object*>& here = getAllObjectsAt(p_activePlayer->getPosition());
	for(std::vector<Object*>::const_iterator i = here.begin(); i != here.end(); ++i)
	{
		if((*i)->isDisplayShown()) return true;
	}

	return false;
}

void Level::switchToNextPlayer()
{
	Player* p_firstPlayer = 0;
	bool currentPlayerFound = false;
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Player")
		{
			Player* p = static_cast<Player*>(*i);
			if(currentPlayerFound)
			{
				// This is the next player!
				p->activate();
				return;
			}

			if(!p_firstPlayer) p_firstPlayer = p;
			if(p == p_activePlayer) currentPlayerFound = true;
		}
	}

	// No further player found!
	if(p_firstPlayer) p_firstPlayer->activate();
}

uint Level::getNumDiamondsCollected() const
{
	return numDiamondsCollected;
}

void Level::flashHudIcon(uint index)
{
	if(index < 2) hudIconFlash[index] = FLASH_STRENGTH;
}

float Level::getHudIconFlash(uint index) const
{
	return (index < 2) ? hudIconFlash[index] : 0.0f;
}

void Level::setNumDiamondsCollected(uint numDiamondsCollected)
{
	this->numDiamondsCollected = numDiamondsCollected;
}

Exit* Level::getExit()
{
	return p_exit;
}

uint Level::getNumDiamondsNeeded() const
{
	return numDiamondsNeeded;
}

void Level::setNumDiamondsNeeded(uint numDiamondsNeeded)
{
	this->numDiamondsNeeded = numDiamondsNeeded;
}

void Level::addObject(Object* p_object)
{
	objectsToAdd.push_back(p_object);
}

void Level::removeObject(Object* p_object)
{
	// onRemove() must run exactly once. The deletion waits for the next
	// removeOldObjects(), and until then clean() (F5) or clearPosition() can
	// reach the object again. Player, Laser, Elevator, ConveyorBelt and
	// ToxicGas count their instances down in onRemove(), in a uint that a
	// second call would wrap: Player's would never read 1 again, and no
	// player would create the toxic and mask sounds.
	if(p_object->removed) return;
	p_object->removed = true;

	p_object->onRemove();
	objectsToRemove.push_back(p_object);
}

void Level::addNewObjects()
{
	if(objectsToAdd.empty()) return;

	// add the new objects
	objects.insert(objects.end(), objectsToAdd.begin(), objectsToAdd.end());

	// Hash the new objects and number them twice. The UID comes from the level's
	// own counter, so no other object has it or had it. The batch number starts
	// at 1 again every time and can be shared, and the walk order goes by that
	// one, as in 1.1.2 (walkorder.h). Going by the UID would walk everything
	// created during play behind the older objects of its row, and the bomb
	// next to one that Bob planted would go off a tick later.
	// The editor's level doesn't run, so there the UID is the batch number too:
	// no two objects rank the same then, and an unchanged level always saves in
	// the same order, which is how the editor tells that it is unchanged
	// (GS_LevelEditor::levelDiffers).
	uint batchNumber = 0;
	for(std::vector<Object*>::const_iterator i = objectsToAdd.begin(); i != objectsToAdd.end(); ++i)
	{
		hashObject(*i);
		(*i)->setUID(++nextUID);
		(*i)->setBatchNumber(inEditor ? nextUID : ++batchNumber);
	}

	objectsToAdd.clear();
}

void Level::removeOldObjects()
{
	if(objectsToRemove.empty()) return;

	for(std::vector<Object*>::const_iterator i = objectsToRemove.begin(); i != objectsToRemove.end(); ++i)
	{
		for(std::vector<Object*>::iterator j = objects.begin(); j != objects.end(); ++j)
		{
			if(*i == *j)
			{
				objects.erase(j);
				unhashObject(*i);
				delete *i;
				break;
			}
		}
	}

	objectsToRemove.clear();
}

void Level::hashObject(Object* p_obj)
{
	// insert the object into the list of the corresponding field. Both
	// coordinates are tested, not the flat index: x == WIDTH would otherwise
	// land in the first cell of the next row.
	const Vec2i& p = p_obj->getPosition();
	if(p.x >= 0 && p.x < WIDTH && p.y >= 0 && p.y < HEIGHT)
	{
		const int index = p.y * WIDTH + p.x;
		if(p_obj->lastHashedAt == index) return;
		else unhashObject(p_obj);

		p_obj->lastHashedAt = index;
		p_objectsAt[index].push_back(p_obj);
		if(p_obj->getRenderLayers() & RL_LAVA_BACK) lavaChanged = true;
	}
}

void Level::unhashObject(Object* p_obj)
{
	if(p_obj->lastHashedAt != -1)
	{
		if(p_obj->getRenderLayers() & RL_LAVA_BACK) lavaChanged = true;

		// remove the object from its list
		std::vector<Object*>& oldList = p_objectsAt[p_obj->lastHashedAt];
		for(std::vector<Object*>::iterator it = oldList.begin(); it != oldList.end(); ++it)
		{
			if(*it == p_obj)
			{
				if(oldList.size() > 1) *it = oldList.back();
				oldList.pop_back();
				p_obj->lastHashedAt = -1;
				return;
			}
		}
	}
}

void Level::setAIFlag(const Vec2i& where,
					  uint flag)
{
	if(where == Vec2i(-1, -1)) for(int i = 0; i < WIDTH * HEIGHT; i++) p_aiFlags[i] |= flag;
	else if(!isValidPosition(where)) return;
	else p_aiFlags[where.y * WIDTH + where.x] |= flag;
}

void Level::unsetAIFlag(const Vec2i& where,
						uint flag)
{
	if(where == Vec2i(-1, -1)) for(int i = 0; i < WIDTH * HEIGHT; i++) p_aiFlags[i] &= ~flag;
	else if(!isValidPosition(where)) return;
	else p_aiFlags[where.y * WIDTH + where.x] &= ~flag;
}

void Level::clearAIFlags(const Vec2i& where)
{
	if(where == Vec2i(-1, -1)) for(int i = 0; i < WIDTH * HEIGHT; i++) p_aiFlags[i] &= 0xFFFFFF00;
	else if(!isValidPosition(where)) return;
	else p_aiFlags[where.y * WIDTH + where.x] &= 0xFFFFFF00;
}

uint Level::getAIFlags(const Vec2i& where) const
{
	if(!isValidPosition(where)) return ~0;
	else return p_aiFlags[where.y * WIDTH + where.x];
}

uint Level::getAITrace(const Vec2i& where) const
{
	if(!isValidPosition(where)) return 0;
	else return (p_aiFlags[where.y * WIDTH + where.x] & 0xFFFFFF00) >> 8;
}

void Level::setAITrace(const Vec2i& where,
					   uint value)
{
	if(isValidPosition(where))
	{
		uint index = where.y * WIDTH + where.x;
		p_aiFlags[index] &= ~0xFFFFFF00;
		p_aiFlags[index] |= value << 8;
	}
}

void Level::clean()
{
	// reset every tile
	for(int layer = 0; layer < NUM_LAYERS; layer++)
	{
		for(int x = 0; x < WIDTH; x++)
		{
			for(int y = 0; y < HEIGHT; y++)
			{
				setTileAt(layer, Vec2i(x, y), 0);
			}
		}
	}

	// delete every object
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i) removeObject(*i);
}

bool Level::isElectricityOn() const
{
	return electricityOn;
}

void Level::setElectricityOn(bool electricityOn)
{
	if(this->electricityOn == electricityOn) return;
	this->electricityOn = electricityOn;

	if(!inEditor)
	{
		// tell every object
		for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
		{
			Object* p_obj = *i;
			p_obj->onElectricitySwitch(electricityOn);
		}
	}
}

bool Level::isNightVision() const
{
	return nightVision;
}

void Level::setNightVision(bool nightVision)
{
	this->nightVision = shownNightVision = nightVision;
	lightChangeTicks = lightOpenTicks = -1;
}

void Level::changeNightVision(bool nightVision)
{
	// A change still running hands on its cover, so that a second one in
	// quick succession goes on from where the first had got to, turning the
	// colour as it closes, rather than jumping.
	const Vec3f color = nightVision ? Vec3f(0.0f, 0.0f, 0.0f) : Vec3f(1.0f, 1.0f, 1.0f);
	lightChangeFrom = lightChangeTicks >= 0 ? lightChangeCover() : Vec4f(color.r, color.g, color.b, 0.0f);
	lightChangeColor = color;
	lightChangeTicks = 0;
	lightOpenTicks = -1;
	lightCoverDrawn = false;
	this->nightVision = nightVision;
}

Vec4f Level::lightChangeCover() const
{
	const Vec4f whole(lightChangeColor.r, lightChangeColor.g, lightChangeColor.b, 1.0f);
	if(lightOpenTicks >= 0)
	{
		const float opened = static_cast<float>(lightOpenTicks) / static_cast<float>(LIGHT_OPEN_TICKS);
		return Vec4f(whole.r, whole.g, whole.b, 1.0f - opened);
	}

	if(lightChangeTicks < LIGHT_CLOSE_TICKS)
	{
		const float closed = static_cast<float>(lightChangeTicks) / static_cast<float>(LIGHT_CLOSE_TICKS);
		return lightChangeFrom + (whole - lightChangeFrom) * closed;
	}

	return whole;
}

bool Level::isRaining() const
{
	return raining;
}

void Level::setRaining(bool raining)
{
	this->raining = raining;
}

bool Level::isSnowing() const
{
	return snowing;
}

void Level::setSnowing(bool snowing)
{
	this->snowing = snowing;
}

bool Level::isCloudy() const
{
	return cloudy;
}

void Level::setCloudy(bool cloudy)
{
	this->cloudy = cloudy;
}

bool Level::isThunderstorm() const
{
	return thunderstorm;
}

void Level::setThunderstorm(bool thunderstorm)
{
	this->thunderstorm = thunderstorm;
}

const Vec3i& Level::getLightColor() const
{
	return lightColor;
}

void Level::setLightColor(const Vec3i& lightColor)
{
	this->lightColor = lightColor;
}

const std::string& Level::getMusicFilename() const
{
	return musicFilename;
}

void Level::setMusicFilename(const std::string& musicFilename)
{
	this->musicFilename = musicFilename;
}

void Level::addCameraShake(float value)
{
	cameraShake += value;
	cameraShake = min(cameraShake, 4.0f);
}

void Level::addFlash(float value)
{
	flash += value;
}

void Level::addToxic(float value)
{
	toxic += value;
}

void Level::addShockWave(const Vec2i& center)
{
	ShockWave wave;
	wave.center = static_cast<Vec2f>(center);
	wave.age = 0;
	shockWaves.push_back(wave);
}

void Level::renderToxicEffect()
{
	static float phase[65][41];
	static bool tablesInitialized = false;

	if(!tablesInitialized)
	{
		tablesInitialized = true;

		// From a generator of its own with a fixed seed, not from random():
		// the table is built on the first frame that needs it, where the
		// shared generator stands wherever the frames before it left it, so
		// the table would differ from run to run.
		MTRand table(0x70C1);
		float temp[65][41];
		for(int x = 0; x <= 64; x++)
		{
			for(int y = 0; y <= 40; y++)
			{
				temp[x][y] = static_cast<float>(table.rand(2.5f));
			}
		}

		for(int x = 1; x < 64; x++)
		{
			for(int y = 1; y < 40; y++)
			{
				phase[x][y] = (1.0f / 9.0f) *
							  (temp[x - 1][y - 1] + temp[x][y - 1] + temp[x + 1][y - 1] +
							   temp[x - 1][y] + temp[x][y] + temp[x + 1][y] +
							   temp[x - 1][y + 1] + temp[x][y + 1] + temp[x + 1][y + 1]);
			}
		}
	}

	Engine& engine = Engine::inst();

	// The frame so far, the level's queued quads included, into the buffer
	// the grid samples in pixels.
	engine.captureFrame(bufferID);

	const float t = static_cast<float>(time) / 1000.0f;
	const float r = min(6.0f, toxic * 6.0f);

	// build the grid
	Vec2f grid[65][41];
	Vec4f color[65][41];
	for(int x = 0; x <= 64; x++)
	{
		for(int y = 0; y <= 40; y++)
		{
			grid[x][y] = Vec2i(x * 10, y * 10);
			color[x][y] = Vec4f(1.0f);

			if(!x || !y || x == 64 || y == 40)
			{
				// At the edge everything stays as it is.
			}
			else
			{
				const float p = phase[x][y];
				grid[x][y] += r * Vec2f(sinf(p + t), cosf(p + t));
				color[x][y] = Vec4f(0.85f + 0.15f * sinf(p + 0.31f + 1.1f * t),
								    0.85f + 0.15f * cosf(p + 0.94f + 1.42f * t),
									0.85f + 0.15f * sinf(p + 1.46f + 1.27f * t),
					                min(toxic, 1.0f) * (0.75f + 0.25f * sinf(p + 0.71f + 1.23f * t)));
			}
		}
	}

	// draw the grid: 2560 quads with a colour and a texture coordinate a
	// corner, the corners in the same order as the cells
	static std::vector<Vertex> vertices;
	vertices.resize(64 * 40 * 4);
	Vertex* p_vertex = &vertices[0];
	for(int x = 0; x < 64; x++)
	{
		for(int y = 0; y < 40; y++)
		{
			const int cx[4] = {x, x + 1, x + 1, x};
			const int cy[4] = {y, y, y + 1, y + 1};
			for(int k = 0; k < 4; k++)
			{
				p_vertex->position = static_cast<Vec2f>(Vec2i(cx[k] * 10, cy[k] * 10));
				p_vertex->uv = grid[cx[k]][cy[k]];
				p_vertex->color = color[cx[k]][cy[k]];
				p_vertex++;
			}
		}
	}

	// In the screen's own coordinates, as the copy is: the camera shake is in
	// the copy already, and under the level's transform it would be added to
	// the haze a second time.
	Renderer& renderer = Renderer::inst();
	renderer.push();
	renderer.loadIdentity();
	renderer.quads(RenderState(engine.getFrameCopyRef(bufferID), BM_NORMAL), &vertices[0], static_cast<uint>(vertices.size()));
	renderer.pop();
}

void Level::renderShockWaves(const Vec2i& offset,
							 float fraction)
{
	if(shockWaves.empty()) return;

	Engine& engine = Engine::inst();
	Renderer& renderer = Renderer::inst();

	// The part of the field that is on the screen, in the level's own pixels.
	// The camera shake pushes the field past the edges of the screen and
	// uncovers the background on the other side, and neither may be drawn into
	// the picture. Half a pixel in, so that the filter reads nothing beyond.
	const Vec2f lower(max(0.0f, static_cast<float>(-offset.x)) + 0.5f,
					  max(0.0f, static_cast<float>(-offset.y)) + 0.5f);
	const Vec2f upper(min(640.0f, static_cast<float>(640 - offset.x)) - 0.5f,
					  min(400.0f, static_cast<float>(480 - offset.y)) - 0.5f);

	// How far every corner of the grid reads from its own place. All waves
	// share one grid, so a chain of bombs costs one copy of the frame.
	const int CELL = 8;
	const int COLUMNS = 640 / CELL;
	const int ROWS = 400 / CELL;
	static Vec2f position[COLUMNS + 1][ROWS + 1];
	static Vec2f shift[COLUMNS + 1][ROWS + 1];
	static float weight[COLUMNS + 1][ROWS + 1];
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			position[x][y] = Vec2f(clamp(static_cast<float>(x * CELL), lower.x, upper.x),
								   clamp(static_cast<float>(y * CELL), lower.y, upper.y));
			shift[x][y] = Vec2f(0.0f, 0.0f);
			weight[x][y] = 0.0f;
		}
	}

	for(std::vector<ShockWave>::const_iterator i = shockWaves.begin(); i != shockWaves.end(); ++i)
	{
		// The ring runs out fast and slows down while it fades.
		const float t = min(1.0f, (static_cast<float>(i->age) + fraction) / static_cast<float>(SHOCK_WAVE_TICKS));
		const float left = 1.0f - t;
		const float radius = SHOCK_WAVE_RADIUS * (1.0f - left * left);
		const float strength = SHOCK_WAVE_STRENGTH * left;

		for(int x = 0; x <= COLUMNS; x++)
		{
			for(int y = 0; y <= ROWS; y++)
			{
				const Vec2f away = position[x][y] - i->center;
				const float distance = away.length();
				const float across = (distance - radius) / SHOCK_WAVE_WIDTH;
				if(distance < 0.01f || across <= -1.0f || across >= 1.0f) continue;

				// What is under the ring is pushed outwards, so a corner reads
				// from nearer the center, but never from past it.
				const float bump = (1.0f - across * across) * (1.0f - across * across);
				const float push = min(strength * bump, 0.5f * distance);
				shift[x][y] -= away * (push * push / distance);
				weight[x][y] += push;
			}
		}
	}

	// The waves' average, each weighted by its own push: bombs side by side
	// bend the picture as one does, where their sum would tear it to pieces.
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			const Vec2f& p = position[x][y];
			Vec2f& s = shift[x][y];
			if(weight[x][y] > 0.0f) s = s / weight[x][y];

			// Half the way to the edge at most: the picture is stretched
			// there rather than read from outside.
			s.x = clamp(s.x, 0.5f * (lower.x - p.x), 0.5f * (upper.x - p.x));
			s.y = clamp(s.y, 0.5f * (lower.y - p.y), 0.5f * (upper.y - p.y));
		}
	}

	// Rings that run into each other can still push so differently from one
	// corner to the next that the picture folds over itself. A triangle keeps
	// its side up as long as the shift changes by less than the distance, so
	// the steepest one of the grid says how much of the bend is drawn. One
	// bomb never gets there.
	float steepest = 0.0f;
	for(int x = 0; x < COLUMNS; x++)
	{
		for(int y = 0; y < ROWS; y++)
		{
			const float width = position[x + 1][y].x - position[x][y].x;
			const float height = position[x][y + 1].y - position[x][y].y;
			if(width <= 0.0f || height <= 0.0f) continue;

			// The two triangles the renderer splits a quad into
			const Vec2f top = (shift[x + 1][y] - shift[x][y]) / width;
			const Vec2f right = (shift[x + 1][y + 1] - shift[x + 1][y]) / height;
			const Vec2f bottom = (shift[x + 1][y + 1] - shift[x][y + 1]) / width;
			const Vec2f left = (shift[x][y + 1] - shift[x][y]) / height;
			steepest = max(steepest, max(top.lengthSq() + right.lengthSq(), bottom.lengthSq() + left.lengthSq()));
		}
	}
	steepest = sqrtf(steepest);
	const float bend = steepest > SHOCK_WAVE_STEEPEST ? SHOCK_WAVE_STEEPEST / steepest : 1.0f;

	// Copied with everything queued so far, and with the shake already in it.
	engine.captureFrame(bufferID);

	static std::vector<Vertex> vertices;
	vertices.clear();
	for(int x = 0; x < COLUMNS; x++)
	{
		for(int y = 0; y < ROWS; y++)
		{
			const int cx[4] = {x, x + 1, x + 1, x};
			const int cy[4] = {y, y, y + 1, y + 1};

			bool moved = false;
			Vertex corners[4];
			for(int k = 0; k < 4; k++)
			{
				const Vec2f& p = position[cx[k]][cy[k]];
				const Vec2f s = shift[cx[k]][cy[k]] * bend;
				if(s.x != 0.0f || s.y != 0.0f) moved = true;

				// The grid shakes with the level, and the copy is of the
				// screen, so where to read is where the level's transform puts
				// the point.
				corners[k].position = p;
				corners[k].uv = renderer.transformed(p + s);
				corners[k].color = Vec4f(1.0f);
			}
			if(moved) vertices.insert(vertices.end(), corners, corners + 4);
		}
	}

	if(!vertices.empty())
	{
		renderer.quads(RenderState(engine.getFrameCopyRef(bufferID), BM_NORMAL), &vertices[0], static_cast<uint>(vertices.size()));
	}
}

void Level::invalidate()
{
	layerDirty = ~0;
}

void Level::loadSkin(bool forceReload)
{
	// Which skins were unusable - by name, not by file. Where an archive is
	// missing altogether, all twelve files inside it are missing, and nobody
	// wants to read twelve messages about the same skin.
	std::set<std::string> badSkins;

	// check that every needed skin is there
	for(uint i = 0; i < SKIN_MAX; i++)
	{
		if(!requestedSkin[i].empty())
		{
			skin[i] = requestedSkin[i];
			std::string f = getSkinFilename(i);
			if(f.empty())
			{
				badSkins.insert(requestedSkin[i]);
				skin[i] = "";
			}
		}
	}

	// load the tiles
	TileSet* p_oldTileSet = p_tileSet;
	p_tileSet = requestSkinFile<TileSet>(SKIN_TILESET, badSkins);
	if(p_oldTileSet) p_oldTileSet->release();

	// load the sprites
	Texture* p_oldSprites = p_sprites;
	p_sprites = requestSkinFile<Texture>(SKIN_SPRITES, badSkins);
	if(p_sprites) p_sprites->keepInMemory();
	if(p_oldSprites) p_oldSprites->release();

	// bake the lava: the back twice, from two seeds, for the boil
	for(int i = 0; i < 3; i++)
		if(p_lava[i]) p_lava[i]->release();
	p_lava[0] = Lava::bake(p_sprites, Vec2i(0, 480), 1);
	p_lava[1] = Lava::bake(p_sprites, Vec2i(32, 480), 2);
	p_lava[2] = Lava::bake(p_sprites, Vec2i(0, 480), 3);

	// load the noise
	Texture* p_oldNoise = p_noise;
	p_noise = requestSkinFile<Texture>(SKIN_NOISE, badSkins);
	if(p_oldNoise) p_oldNoise->release();

	// load the shine
	Texture* p_oldShine = p_shine;
	p_shine = requestSkinFile<Texture>(SKIN_SHINE, badSkins);
	if(p_oldShine) p_oldShine->release();

	// load the rain
	Texture* p_oldRain = p_rain;
	p_rain = requestSkinFile<Texture>(SKIN_RAIN, badSkins, Texture::WM_REPEAT);
	if(p_oldRain) p_oldRain->release();

	// load the clouds
	Texture* p_oldClouds = p_clouds;
	p_clouds = requestSkinFile<Texture>(SKIN_CLOUDS, badSkins, Texture::WM_REPEAT);
	if(p_oldClouds) p_oldClouds->release();

	// load the snow
	Texture* p_oldSnow = p_snow;
	p_snow = requestSkinFile<Texture>(SKIN_SNOW, badSkins, Texture::WM_REPEAT);
	if(p_oldSnow) p_oldSnow->release();

	// load the background image
	Texture* p_oldBackground = p_background;
	p_background = requestSkinFile<Texture>(SKIN_BACKGROUND, badSkins);
	if(p_oldBackground) p_oldBackground->release();

	// Load the hint note. A marker file hintscroll.txt beside the picture says
	// whether it may roll up; only its existence counts. Beside the picture
	// and not in tileset.xml, because each skin slot is chosen separately, and
	// beside the picture really loaded, so it is looked for after the
	// request: getSkinFilename() follows a default_hint.png marker, and a
	// picture that will not load has fallen back to the default skin's.
	Texture* p_oldHint = p_hint;
	p_hint = requestSkinFile<Texture>(SKIN_HINT, badSkins);
	if(p_oldHint) p_oldHint->release();
	const std::string hintFile = getSkinFilename(Level::SKIN_HINT);

	hintScroll = false;
	const std::string::size_type slash = hintFile.find_last_of('/');
	if(slash != std::string::npos)
	{
		hintScroll = FileSystem::inst().fileExists(hintFile.substr(0, slash + 1) + "hintscroll.txt");
	}

	// load the hint note's font
	Font* p_oldHintFont = p_hintFont;
	p_hintFont = requestSkinFile<Font>(SKIN_HINTFONT, badSkins);
	if(p_oldHintFont) p_oldHintFont->release();

	// create the object presets
	Presets* p_oldPresets = p_presets;
	p_presets = new Presets(*this, p_sprites);
	if(p_oldPresets) delete p_oldPresets;

	// initialize the particle systems
	Texture* p_oldParticleSprites = p_particleSprites;
	p_particleSprites = requestSkinFile<Texture>(SKIN_PARTICLES, badSkins);
	if(p_oldParticleSprites) p_oldParticleSprites->release();
	ParticleSystem* p_oldParticleSystem = p_particleSystem;
	p_particleSystem = new ParticleSystem(p_particleSprites);
	if(p_oldParticleSystem) delete p_oldParticleSystem;
	ParticleSystem* p_oldFireParticleSystem = p_fireParticleSystem;
	p_fireParticleSystem = new ParticleSystem(p_particleSprites);
	if(p_oldFireParticleSystem) delete p_oldFireParticleSystem;
	ParticleSystem* p_oldGlowParticleSystem = p_glowParticleSystem;
	p_glowParticleSystem = new ParticleSystem(p_particleSprites);
	if(p_oldGlowParticleSystem) delete p_oldGlowParticleSystem;
	ParticleSystem* p_oldBackParticleSystem = p_backParticleSystem;
	p_backParticleSystem = new ParticleSystem(p_particleSprites);
	if(p_oldBackParticleSystem) delete p_oldBackParticleSystem;
	Texture* p_gasSprites = requestSkinFile<Texture>(SKIN_GAS, badSkins);
	ParticleSystem* p_oldGasParticleSystem = p_gasParticleSystem;
	p_gasParticleSystem = new ParticleSystem(p_gasSprites);
	if(p_oldGasParticleSystem) delete p_oldGasParticleSystem;
	ParticleSystem* p_oldBackGasParticleSystem = p_backGasParticleSystem;
	p_backGasParticleSystem = new ParticleSystem(p_gasSprites);
	if(p_oldBackGasParticleSystem) delete p_oldBackGasParticleSystem;
	p_gasSprites->release();
	ParticleSystem* p_oldRainParticleSystem = p_rainParticleSystem;
	p_rainParticleSystem = new ParticleSystem(p_particleSprites);
	if(p_oldRainParticleSystem) delete p_oldRainParticleSystem;

	layerDirty = ~0;

	if(forceReload)
	{
		// reload everything
		Manager<Texture>::inst().reload();
		Manager<TileSet>::inst().reload();
		Manager<Font>::inst().reload();
	}

	// Say what is missing. Not for the editor's palettes, which load the same
	// skin five times over; in the level select preview without a sound, or a
	// broken campaign would beep at every key press.
	if(!inCat)
	{
		for(std::set<std::string>::const_iterator i = badSkins.begin(); i != badSkins.end(); ++i)
		{
			Engine::inst().showToast(Engine::TOAST_ERROR,
									 localizeString("$ERROR_SKIN_MISSING") + " \"" + *i + "\"",
									 0.0f, inPreview);
		}
	}
}

// A file that is there and will not load - a truncated picture, an archive
// whose password.txt is wrong, a tileset.xml with another tile size - is as
// unusable as a missing one, and the pictures, fonts and tiles a level draws
// are taken as given everywhere they are drawn. So the slot falls back to the
// shipped skin, as a missing file does, and the skin is reported.
template<typename T> T* Level::requestSkinFile(uint index,
											  std::set<std::string>& badSkins,
											  int options)
{
	T* p_resource = Manager<T>::inst().request(getSkinFilename(index), options);
	if(!p_resource && !skin[index].empty() && skin[index] != p_defaultSkin)
	{
		printfLog("+ WARNING: Skin \"%s\" has no usable %s; falling back to \"%s\".\n",
				  skin[index].c_str(), p_skinFilenames[index], p_defaultSkin);
		badSkins.insert(skin[index]);
		skin[index] = p_defaultSkin;
		p_resource = Manager<T>::inst().request(getSkinFilename(index), options);
	}
	return p_resource;
}

// 0 where there is no source for it, as for Player's loops.
SoundInstance* Level::createPausedLoop(const std::string& filename)
{
	Sound* p_sound = Manager<Sound>::inst().request(filename);
	if(!p_sound) return 0;
	SoundInstance* p_inst = p_sound->createInstance(true);
	p_sound->release();
	if(!p_inst) return 0;

	p_inst->setVolume(0.0f);
	p_inst->play(true);
	p_inst->pause();
	return p_inst;
}

std::string Level::getAlternative(const std::string& filename,
								  const std::string& dir1,
								  const std::string& dir2)
{
	FileSystem& fs = FileSystem::inst();
	if(fs.fileExists(dir1 + filename)) return dir1 + filename;
	else if(fs.fileExists(dir2 + filename)) return dir2 + filename;
	else return "";
}

std::string Level::getSkinFilename(uint index)
{
	if(index >= SKIN_MAX) return "";

	if(!skin[index].empty())
	{
		bool useDefault = false;
		const std::string result = findSkinFile(skin[index], index, &useDefault);
		if(!useDefault) return result;
		skin[index] = "";
	}

	return getDefaultSkinFilename(index);
}

std::string Level::getDefaultSkinFilename(uint index)
{
	return findSkinFile(p_defaultSkin, index, 0);
}

std::string Level::findSkinFile(const std::string& name,
								uint index,
								bool* p_useDefault)
{
	// Does the wanted file exist in an ordinary folder?
	// resolveContentPath() asks the game folder first and then the user
	// directory: the five shipped skins sit with the game, imported and
	// self-built ones with the player.
	FileSystem& fs = FileSystem::inst();
	const std::string skinDir("levels/skins/" + name);
	const std::string looseFile = fs.resolveContentPath(skinDir + "/" + p_skinFilenames[index]);
	if(fs.fileExists(looseFile)) return looseFile;

	// use the default?
	if(fs.fileExists(fs.resolveContentPath(skinDir + "/default_" + p_skinFilenames[index])))
	{
		if(p_useDefault) *p_useDefault = true;
		return "";
	}

	// Does the skin archive exist?
	const std::string archiveFile = fs.resolveContentPath(skinDir + ".zip");
	if(!fs.fileExists(archiveFile)) return "";

	// use the default?
	if(fs.fileExists(archiveFile + "/default_" + p_skinFilenames[index]))
	{
		if(p_useDefault) *p_useDefault = true;
		return "";
	}

	// Does the file exist in there?
	const std::string skinFile = archiveFile + "/" + p_skinFilenames[index];
	if(!fs.fileExists(skinFile)) return "";

	// Is there a password.txt in there?
	const std::string pwFile = archiveFile + "/password.txt";
	if(!fs.fileExists(pwFile)) return skinFile;

	// Read it in, without trailing whitespace: saved by hand the file ends in
	// a line break, which is no part of the password.
	std::string encryptedPassword = fs.readStringFromFile(pwFile);
	const size_t last = encryptedPassword.find_last_not_of(" \t\r\n");
	encryptedPassword.erase(last == std::string::npos ? 0 : last + 1);
	return archiveFile + "[" + encryptedPassword + "]/" + p_skinFilenames[index];
}
