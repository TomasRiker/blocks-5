#include "pch.h"
#include "gs_loading.h"
#include "engine.h"
#include "font.h"
#include "texture.h"
#include "sound.h"
#include "soundinstance.h"
#include "gui.h"
#include "level.h"
#include "bomb.h"
#include "particlesystem.h"
#include "cf_all.h"
#ifdef __EMSCRIPTEN__
#include "web_audio.h"
#endif

#ifdef __EMSCRIPTEN__
// Between the pulsing line and the fullscreen hint under it: enough that the
// two read as a message and an aside, not as one paragraph.
static const int HINT_GAP = 16;
#endif

// The intro: a lit bomb on black that blows up as the jingle starts and leaves
// a burning star, out of which the logo springs part by part. Bomb, fire and
// smoke are the default skin's own pictures.
static const int BLAST_TIME = 1000;

// The middle of the star, in pixels of the screen, and where the bomb stands.
static const Vec2f STAR_CENTER(320.0f, 214.0f);

// The parts of the logo in the order they are drawn: where each lies in
// logo.png and its size, where its top left corner comes to rest on the
// screen, and how long after the blast it comes out. The jingle strikes every
// 100 ms, and the parts come at twice that pace.
struct LogoPart
{
	Vec2i positionOnTexture;
	Vec2i size;
	Vec2i position;
	int delay;
};

static const LogoPart LOGO_PARTS[GS_Loading::NUM_LOGO_PARTS] =
{
	{Vec2i(  2,   2), Vec2i(322,  52), Vec2i(159,  33),   0},   // Scherfgen-Software
	{Vec2i(181,  58), Vec2i(113, 112), Vec2i( 69, 138),  50},   // B
	{Vec2i(296,  58), Vec2i(108, 108), Vec2i(149, 101), 100},   // L
	{Vec2i(407, 174), Vec2i(103, 102), Vec2i(231,  85), 150},   // O
	{Vec2i(407,  58), Vec2i(102, 102), Vec2i(311,  85), 200},   // C
	{Vec2i(297, 174), Vec2i(107, 108), Vec2i(388, 101), 250},   // K
	{Vec2i(181, 174), Vec2i(114, 112), Vec2i(462, 138), 300},   // S
	{Vec2i(  2,  58), Vec2i(175, 220), Vec2i(237, 189), 350}    // 5
};

// The spring that throws a part out of the bomb: it shoots 15 percent past its
// place and size after a quarter of a second, falls 2 percent short on the way
// back and has settled after 0.6 s. More pull is quicker, and more of the
// speed kept shoots further past.
static const float SPRING_PULL = 3.0f;
static const float SPRING_KEEP = 0.76f;

// The star's outline round that middle, tips and notches in turn: the angle in
// degrees, clockwise from the right, and the distance in pixels.
static const int NUM_STAR_POINTS = 22;
static const float STAR_OUTLINE[NUM_STAR_POINTS][2] =
{
	{  8.0f, 228.0f}, { 28.0f, 133.0f}, { 40.0f, 222.0f}, { 56.0f, 135.0f},
	{ 68.0f, 276.0f}, { 92.0f, 133.0f}, {120.0f, 268.0f}, {124.0f, 105.0f},
	{150.0f, 267.0f}, {158.0f, 104.0f}, {186.0f, 253.0f}, {194.0f,  98.0f},
	{214.0f, 198.0f}, {232.0f, 104.0f}, {244.0f, 252.0f}, {270.0f, 101.0f},
	{282.0f, 182.0f}, {294.0f, 110.0f}, {312.0f, 251.0f}, {330.0f, 136.0f},
	{344.0f, 246.0f}, {356.0f, 123.0f}
};

// The star is fire for as long as it stands: at first the blast's own, which
// lives until the burning that follows has taken over. Together 5400 particles
// at most, where the fullest level of the campaign reaches 4506.
static const int BURST_TICKS = 5;
static const int BURST_PER_TICK = 650;
static const int BURN_START = 12;
static const int BURN_PER_TICK = 110;

// How far out in the star the fire gathers: 0.5 spreads it evenly.
static const float OUTWARD = 0.45f;

// A random place in the star, from its middle, rather out in the rays than in
// the middle, which the logo covers. *p_room is how far it lies from the
// outline, so that the fire there can be small enough to keep the rays sharp.
static Vec2f randomPlaceInStar(float* p_room)
{
	static Vec2f points[NUM_STAR_POINTS];
	static float areaUpTo[NUM_STAR_POINTS];
	static bool prepared = false;
	if(!prepared)
	{
		prepared = true;
		for(int i = 0; i < NUM_STAR_POINTS; i++)
		{
			const float angle = STAR_OUTLINE[i][0] * 3.14159265f / 180.0f;
			points[i] = STAR_OUTLINE[i][1] * Vec2f(cosf(angle), sinf(angle));
		}

		float area = 0.0f;
		for(int i = 0; i < NUM_STAR_POINTS; i++)
		{
			const Vec2f& a = points[i];
			const Vec2f& b = points[(i + 1) % NUM_STAR_POINTS];
			area += a.x * b.y - a.y * b.x;
			areaUpTo[i] = area;
		}
	}

	// Each side of the outline makes a triangle with the middle; one is picked
	// by its share of the area.
	const float pick = random(0.0f, areaUpTo[NUM_STAR_POINTS - 1]);
	int side = 0;
	while(side < NUM_STAR_POINTS - 1 && pick > areaUpTo[side]) side++;

	const float along = random(0.0f, 1.0f);
	const Vec2f place = powf(random(0.0f, 1.0f), OUTWARD) *
						((1.0f - along) * points[side] + along * points[(side + 1) % NUM_STAR_POINTS]);

	// The nearest side is its own or, in a ray, the one across.
	float room = 1000.0f;
	for(int i = side + NUM_STAR_POINTS - 1; i <= side + NUM_STAR_POINTS + 1; i++)
	{
		const Vec2f& a = points[i % NUM_STAR_POINTS];
		const Vec2f d = points[(i + 1) % NUM_STAR_POINTS] - a;
		const Vec2f q = place - a;
		room = min(room, fabsf(d.x * q.y - d.y * q.x) / d.length());
	}
	*p_room = room;
	return place;
}

// A flame that fits where it burns, as a share of the 16 pixel picture.
static float fireSize(float room)
{
	return clamp(room / 10.0f + 0.35f, 0.4f, 1.0f);
}

void GS_Loading::Spring::update()
{
	velocity += SPRING_PULL * (1.0f - size);
	size += 0.02f * velocity;
	velocity *= SPRING_KEEP;
}

GS_Loading::GS_Loading() : GameState("GS_Loading"), engine(Engine::inst())
{
	p_font = 0;
	p_logo = 0;
	p_sprites = 0;
	p_particleSystem = 0;
	p_fireParticleSystem = 0;
	p_glowParticleSystem = 0;
}

GS_Loading::~GS_Loading()
{
}

void GS_Loading::onRender()
{
	Renderer& renderer = Renderer::inst();
	renderer.clear(Vec4f(0.0f, 0.0f, 0.0f, 1.0f));

#ifdef __EMSCRIPTEN__
	if(waitingForClick)
	{
		// Gentle pulsing, or the line would read as a frozen still. No logo
		// yet: its entrance belongs to the intro and starts with the jingle.
		const Vec4f color(1.0f, 1.0f, 1.0f, 0.65f + 0.35f * sinf(waitTime * 0.004f));
		const std::string text = localizeString("$WEB_CLICK_TO_START");

		Vec2i dim;
		p_font->measureText(text, &dim, 0);

		// Each line centred on its own: after a break renderText starts again
		// at position.x, flush left.
		int y = 240 - dim.y / 2;
		for(size_t begin = 0; begin <= text.length(); )
		{
			size_t end = text.find_first_of("\n\xB6", begin);
			if(end == std::string::npos) end = text.length();

			const std::string line = text.substr(begin, end - begin);
			Vec2i lineDim;
			p_font->measureText(line, &lineDim, 0);
			p_font->renderText(line, Vec2i(320 - lineDim.x / 2, y), color);

			y += lineDim.y;
			begin = end + 1;
		}

		// The first gesture takes the fullscreen, but nobody guesses that
		// Alt+Enter is the way back into it, so it is said here, in the tooltip
		// font as an aside. Not where the on-screen pad is up: that has a
		// button for it, and there is no Alt to press.
		Font* p_hintFont = GUI::inst().getToolTipFont();
		if(p_hintFont && !engine.isPadShown())
		{
			const std::string hint = localizeString("$WEB_FULLSCREEN_HINT");
			Vec2i hintDim;
			p_hintFont->measureText(hint, &hintDim, 0);
			p_hintFont->renderText(hint, Vec2i(320 - hintDim.x / 2, y + HINT_GAP), color);
		}

		return;
	}
#endif

	if(p_particleSystem)
	{
		// Bomb and star shake as a level does, the logo stands still.
		const float phase = 0.075f * static_cast<float>(time);
		renderer.push();
		renderer.translate(truncf(sinf(phase) * cameraShake), truncf(cosf(phase) * 5.0f * cameraShake));

		if(time < BLAST_TIME)
		{
			// The lit bomb's four pictures, six ticks each, as Bomb shows them.
			const int frame = ((BLAST_TIME - time) / 120) % 4;
			engine.renderSprite(p_sprites, STAR_CENTER - Vec2f(8.0f, 8.0f), Vec2i(32 + 32 * frame, 160), Vec2i(16, 16), Vec4f(1.0f));
		}

		const float fraction = engine.getTickFraction();
		renderer.setBlend(BM_ADDITIVE);
		p_fireParticleSystem->render(fraction);
		renderer.setBlend(BM_NORMAL);
		p_particleSystem->render(fraction);
		renderer.setBlend(BM_ADDITIVE);
		p_glowParticleSystem->render(fraction);
		renderer.setBlend(BM_NORMAL);
		renderer.pop();

		if(flash > 0.0f) renderer.rect(Vec2f(0.0f, 0.0f), Vec2f(640.0f, 480.0f), Vec4f(1.0f, 1.0f, 1.0f, min(0.5f, flash)));
	}

	if(p_logo)
	{
		renderer.setTexture(p_logo->ref());
		for(int i = 0; i < NUM_LOGO_PARTS; i++)
		{
			// A share of a tick further on, by what the next one adds.
			Spring next = logoSprings[i];
			if(time + 20 >= BLAST_TIME + LOGO_PARTS[i].delay) next.update();
			const float size = logoSprings[i].size + engine.getTickFraction() * (next.size - logoSprings[i].size);
			if(size <= 0.0f) continue;

			// Growing and flying out are one: the whole screen scaled round
			// the bomb, with the part in its place.
			renderer.push();
			renderer.translate(STAR_CENTER.x, STAR_CENTER.y);
			renderer.scale(size, size);
			engine.renderSprite(static_cast<Vec2f>(LOGO_PARTS[i].position) - STAR_CENTER,
								LOGO_PARTS[i].positionOnTexture, LOGO_PARTS[i].size, Vec4f(1.0f));
			renderer.pop();
		}
	}

	if(time >= 2900)
	{
		std::string text = localizeString("$LOADING");
		Vec2i dim;
		p_font->measureText(text, &dim, 0);
		p_font->renderText(text, Vec2i(320 - dim.x / 2, 440), Vec4f(1.0f));
	}
}

void GS_Loading::onUpdate()
{
	// Nothing here can be skipped or left, so an Escape has only the browser's
	// fullscreen to leave, which the first gesture took.
	if(engine.wasKeyPressed(SDLK_ESCAPE)) engine.takeEscapeForFullScreen();

#ifdef __EMSCRIPTEN__
	if(waitingForClick)
	{
		waitTime += 20;

		// A press counts as a gesture. Emscripten's own resume hangs off
		// the first mousedown/keydown/touchstart and is spent even when it
		// fails (once: true in autoResumeAudioContext), hence the follow-up
		// here. Only mouse buttons 1-3: 4 and 5 are the wheel, which the
		// browser does not count as a gesture, so it would end the wait below
		// without unblocking the audio.
		bool input = false;
		for(uint button = SDL_BUTTON_LEFT; button <= SDL_BUTTON_RIGHT; button++)
			if(engine.wasButtonPressed(button)) input = true;

		// A key by the tick's presses, as GUI::update has taken the key
		// events by now. Not Escape: the browser counts it as no gesture, so
		// it could not resume the audio, and pre.js leaves it out too.
		for(int key = 0; key < SDLK_LAST; key++)
			if(key != SDLK_ESCAPE && engine.wasKeyPressed(static_cast<SDLKey>(key))) input = true;

		if(input)
		{
			WebAudio::resume();
			if(gestureTime < 0) gestureTime = waitTime;
		}

		// A gesture goes on in the same tick without waiting for the audio:
		// resume() returns a promise that can take two seconds to settle on a
		// phone, with the line still pulsing and the player tapping again. The
		// jingle, at time >= 1000, waits briefly for the audio itself.
		//
		// Without a gesture it goes on once the audio is free of its own
		// accord: the click may have landed beside the canvas, where only the
		// browser saw it.
		if(gestureTime >= 0 || !WebAudio::isSuspended()) waitingForClick = false;

		return;
	}
#endif

	time += 20;

	// The clock the frame oracle runs on, as Level::update and the credits
	// report theirs; the logo, the jingle and the loading line hang off it.
	engine.sceneTick = static_cast<uint>(time);

	if(p_particleSystem)
	{
		if(time < BLAST_TIME) updateBomb();
		else
		{
			if(time == BLAST_TIME) explode();
			updateStar((time - BLAST_TIME) / 20);
		}

		cameraShake = max(0.0f, cameraShake - 0.02f);
		flash = flash < 1.0f / 256.0f ? 0.0f : 0.8f * flash;
		p_particleSystem->update();
		p_fireParticleSystem->update();
		p_glowParticleSystem->update();
	}

	if(time >= BLAST_TIME)
	{
		if(!soundPlayed)
		{
#ifdef __EMSCRIPTEN__
			// The context needs a few milliseconds after the gesture, and
			// the second that has passed is almost always enough. Otherwise
			// it waits until 2000 and gives up, or the jingle would fire
			// only as the menu comes up.
			const bool ready = !WebAudio::isSuspended();
			if(ready) playIntroSounds();
			if(ready || time >= 2000) soundPlayed = true;
#else
			playIntroSounds();
			soundPlayed = true;
#endif
		}

		for(int i = 0; i < NUM_LOGO_PARTS; i++)
			if(time >= BLAST_TIME + LOGO_PARTS[i].delay) logoSprings[i].update();
	}

	if(time >= 3000)
	{
		if(load == 0)
		{
			loadGraphics();
			load = 1;
		}
		else if(load == 1)
		{
			loadSounds();
			load = 2;
		}
		else if(load == 2)
		{
			engine.setGameState("GS_Menu");
			engine.crossfade(new CF_Mosaic, 1.0f);
			load = 3;
		}
	}
}

void GS_Loading::onEnter(const ParameterBlock& context)
{
	p_font = GUI::inst().getFont();

	// -nosplash does not request logo and jingle at all. The rest follows:
	// without a logo time starts at 3000 and the intro falls away, the same
	// path the game takes when logo.png will not load.
	const bool skipSplash = Engine::inst().isSplashSkipped();
	p_logo = 0;
	if(!skipSplash)
	{
		p_logo = Manager<Texture>::inst().request("logo.png", Texture::WM_CLAMP | Texture::NEVER_PACK);
		Manager<Sound>::inst().request("logo.ogg");
		Manager<Sound>::inst().request("explosion.ogg");
	}

	// Without the bomb's pictures the logo comes out of plain black.
	if(p_logo)
	{
		p_sprites = Manager<Texture>::inst().request(Level::getDefaultSkinFilename(Level::SKIN_SPRITES));
		Texture* p_particleSprites = Manager<Texture>::inst().request(Level::getDefaultSkinFilename(Level::SKIN_PARTICLES));
		if(p_sprites && p_particleSprites)
		{
			p_particleSystem = new ParticleSystem(p_particleSprites);
			p_fireParticleSystem = new ParticleSystem(p_particleSprites);
			p_glowParticleSystem = new ParticleSystem(p_particleSprites);
		}
		if(p_particleSprites) p_particleSprites->release();
	}

	if(p_logo) time = 0;
	else time = 3000;
	engine.sceneTick = static_cast<uint>(time);
	for(int i = 0; i < NUM_LOGO_PARTS; i++) logoSprings[i] = Spring();
	cameraShake = 0.0f;
	flash = 0.0f;
	load = 0;

	// Without a logo time is already past the jingle's threshold, and the
	// first tick would play it. -nosplash does not want that; where only the
	// file is missing, the jingle still plays.
	soundPlayed = skipSplash;

#ifdef __EMSCRIPTEN__
	waitingForClick = WebAudio::isSuspended();
	waitTime = 0;
	gestureTime = -1;
#endif
}

void GS_Loading::onLeave(const ParameterBlock& context)
{
	if(p_logo)
	{
		p_logo->release();
		p_logo = 0;
	}

	delete p_particleSystem;
	delete p_fireParticleSystem;
	delete p_glowParticleSystem;
	p_particleSystem = 0;
	p_fireParticleSystem = 0;
	p_glowParticleSystem = 0;
	if(p_sprites)
	{
		p_sprites->release();
		p_sprites = 0;
	}
}

void GS_Loading::onGetFocus()
{
}

void GS_Loading::onLoseFocus()
{
}

// The jingle, and the blast under it at half volume.
void GS_Loading::playIntroSounds()
{
	engine.playSound("logo.ogg");
	if(p_particleSystem)
	{
		SoundInstance* p_inst = engine.playSound("explosion.ogg");
		if(p_inst) p_inst->setVolume(0.5f);
	}
}

// The fuse's smoke, as Bomb::onUpdate makes it, and its sparks.
void GS_Loading::updateBomb()
{
	const float c = static_cast<float>(BLAST_TIME - time) / 3000.0f;
	ParticleSystem::Particle p;
	p.lifetime = 100;
	p.damping = 0.99f;
	p.gravity = 0.005f;
	p.positionOnTexture = Vec2b(0, 0);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = STAR_CENTER + Vec2f(3.0f, -4.0f);
	p.velocity = Vec2f(random(-0.5f, 0.5f), -1.0f);
	p.color = Vec4f(c, c, c, 0.2f);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.2f / p.lifetime);
	p.rotation = random(0.0f, 10.0f);
	p.deltaRotation = random(-0.1f, 0.1f);
	p.size = random(0.3f, 0.5f);
	p.deltaSize = random(0.01f, 0.05f);
	p_particleSystem->addParticle(p);

	Bomb::addFuseSparks(p_glowParticleSystem, STAR_CENTER + Vec2f(2.0f, -6.5f), c);
}

// What a bomb's blast is besides its fire: the shake, the flash and the wave.
void GS_Loading::explode()
{
	cameraShake = 1.0f;
	flash = 2.0f;

	for(int i = 0; i < 500; i++)
	{
		ParticleSystem::Particle p;
		p.lifetime = 100;
		p.damping = 0.99f;
		p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = STAR_CENTER;
		const float r = random(0.0f, 6.283f);
		p.velocity = random(13.0f, 15.0f) * Vec2f(sinf(r), cosf(r));
		p.color = Vec4f(1.0f, 1.0f, 1.0f, 0.2f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.2f / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.1f, 0.1f);
		p.size = random(0.3f, 0.5f);
		p.deltaSize = random(0.01f, 0.05f);
		p_particleSystem->addParticle(p);
	}
}

// The star's fire, tick by tick since the blast.
void GS_Loading::updateStar(int tick)
{
	float room;
	ParticleSystem::Particle p;
	p.sizeOnTexture = Vec2b(16, 16);

	if(tick < BURST_TICKS)
	{
		// Out of the bomb. A fifth of the way each tick, slowed by a fifth
		// each tick, adds up to the whole way: every spark comes to rest at
		// its own place in the star.
		p.damping = 0.8f;
		p.position = STAR_CENTER;
		for(int i = 0; i < BURST_PER_TICK; i++)
		{
			p.lifetime = static_cast<ushort>(random(60, 150));
			p.positionOnTexture = Vec2b(32, 0);
			p.velocity = 0.2f * randomPlaceInStar(&room);
			p.color = Vec4f(random(0.7f, 1.0f), random(0.6f, 1.0f), 1.0f, random(0.15f, 0.35f));
			const float dc = -0.45f / p.lifetime;
			p.deltaColor = Vec4f(dc, dc, dc, -p.color.a / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.025f, 0.025f);
			p.size = random(0.7f, 1.0f) * fireSize(room);
			p.deltaSize = random(0.001f, 0.004f);
			if(i % 3) p_particleSystem->addParticle(p);
			else p_fireParticleSystem->addParticle(p);
		}

		// the hot middle
		for(int i = 0; i < BURST_PER_TICK / 3; i++)
		{
			p.lifetime = static_cast<ushort>(random(60, 120));
			p.positionOnTexture = Vec2b(64, 0);
			p.velocity = 0.2f * random(0.2f, 0.7f) * randomPlaceInStar(&room);
			p.color = Vec4f(random(0.75f, 1.0f), random(0.5f, 0.8f), random(0.05f, 0.3f), 0.18f);
			p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.05f, 0.05f);
			p.size = random(0.6f, 1.1f);
			p.deltaSize = random(0.002f, 0.006f);
			p_fireParticleSystem->addParticle(p);
		}
	}

	if(tick > BURN_START)
	{
		// And it goes on burning: flames, and over them a glow that is yellow
		// in the middle and orange at the tips.
		p.damping = 0.98f;
		for(int i = 0; i < BURN_PER_TICK; i++)
		{
			const bool glow = i % 3 == 0;
			const Vec2f place = randomPlaceInStar(&room);
			const float out = min(1.0f, place.length() / 230.0f);
			p.lifetime = static_cast<ushort>(random(30, 70));
			p.gravity = -0.004f;
			p.positionOnTexture = glow ? Vec2b(64, 0) : Vec2b(32, 0);
			p.position = STAR_CENTER + place;
			p.velocity = 0.0016f * place + Vec2f(random(-0.08f, 0.08f), random(-0.12f, 0.04f));
			p.color = glow ? Vec4f(1.0f, 0.75f - 0.38f * out, 0.25f * (1.0f - out), 0.35f)
						   : Vec4f(random(0.8f, 1.0f), random(0.6f, 1.0f), 1.0f, random(0.25f, 0.5f));
			const float dc = glow ? 0.0f : -0.5f / p.lifetime;
			p.deltaColor = Vec4f(dc, dc, dc, -p.color.a / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.03f, 0.03f);
			p.size = random(0.7f, 1.0f) * fireSize(room);
			p.deltaSize = random(0.0f, 0.004f);
			if(glow || i % 3 == 1) p_fireParticleSystem->addParticle(p);
			else p_particleSystem->addParticle(p);
		}
	}
}

void GS_Loading::loadGraphics()
{
	// load the images
	printfLog("Loading graphics ...\n");
	Manager<Texture>& texMgr = Manager<Texture>::inst();
	Texture* p_misc = texMgr.request("misc.png");
	texMgr.request("icons.png");
	texMgr.request("languages.png");
	texMgr.request("lightning.png");
	texMgr.request("lava_edges.png");

	engine.setMuteIcon(p_misc, Vec2i(50, 0), Vec2i(38, 38));
	engine.setRecordingIcon(p_misc, Vec2i(90, 0), Vec2i(48, 16));
}

void GS_Loading::loadSounds()
{
	// load the sounds
	printfLog("Loading sounds ...\n");
	Manager<Sound>& sndMgr = Manager<Sound>::inst();
	sndMgr.request("barrageswitch.ogg");
	sndMgr.request("barrageswitch_failed.ogg");
	sndMgr.request("block.ogg");
	sndMgr.request("bomb.ogg");
	sndMgr.request("bomb_plant.ogg");
	sndMgr.request("burn.ogg");
	sndMgr.request("cannon_fire.ogg");
	sndMgr.request("cannon_turn.ogg");
	sndMgr.request("character1.ogg");
	sndMgr.request("character2.ogg");
	sndMgr.request("character3.ogg");
	sndMgr.request("conveyorbelt.ogg");
	sndMgr.request("destroy.ogg");
	sndMgr.request("diamond.ogg");
	sndMgr.request("diamondmachine.ogg");
	sndMgr.request("e_valueswitch_off.ogg");
	sndMgr.request("e_valueswitch_on.ogg");
	sndMgr.request("electricityswitch.ogg");
	sndMgr.request("elevator.ogg");
	sndMgr.request("enemy1_burp1.ogg");
	sndMgr.request("enemy1_burp2.ogg");
	sndMgr.request("enemy1_eat.ogg");
	sndMgr.request("enemy1_turn.ogg");
	sndMgr.request("enemy2_eat.ogg");
	sndMgr.request("enemy2_growl.ogg");
	sndMgr.request("enemy2_laugh.ogg");
	sndMgr.request("enemy_burst.ogg");
	sndMgr.request("exit.ogg");
	sndMgr.request("explosion.ogg");
	sndMgr.request("falling.ogg");
	sndMgr.request("finished.ogg");
	sndMgr.request("gameover.ogg");
	sndMgr.request("gas.ogg");
	sndMgr.request("geiger.ogg");
	sndMgr.request("grass.ogg");
	sndMgr.request("hint.ogg");
	sndMgr.request("hintscroll.ogg");
	sndMgr.request("hotel.ogg");
	sndMgr.request("laser.ogg");
	sndMgr.request("light_off.ogg");
	sndMgr.request("light_on.ogg");
	sndMgr.request("magnet.ogg");
	sndMgr.request("mask.ogg");
	sndMgr.request("player_burst.ogg");
	sndMgr.request("push.ogg");
	sndMgr.request("rain.ogg");
	sndMgr.request("rewind.ogg");
	sndMgr.request("ricochet.ogg");
	sndMgr.request("screenshot.ogg");
	sndMgr.request("syringe.ogg");
	sndMgr.request("teleport_begin.ogg");
	sndMgr.request("teleport_end.ogg");
	sndMgr.request("teleport_failed.ogg");
	sndMgr.request("thunder.ogg");
	sndMgr.request("thunderstorm.ogg");
	sndMgr.request("toxic.ogg");
	sndMgr.request("vaporize.ogg");
}