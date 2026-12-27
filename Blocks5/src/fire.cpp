#include "pch.h"
#include "fire.h"
#include "engine.h"
#include "particlesystem.h"

// How long each picture of the embers takes to become the next
static const int EMBER_TICKS = 12;

// How long the embers take to fade out under the growing flames
static const int EMBER_FADE_TICKS = 50;

// How long the flames stay behind an object that has begun to burn up
static const int BURN_TICKS = 40;

Fire::Fire(Level& level,
		   const Vec2i& position) : Object(level, 100)
{
	renderLayers = RL_FLOOR | RL_LIGHT;
	warpTo(position);
	flags = OF_FIXED;
	anim = position.x * 5 + position.y * 200;
	emberFade = EMBER_FADE_TICKS;
	burnTicks = 0;
	particleId = ParticleSystem::nextId();
}

Fire::~Fire()
{
}

void Fire::updateSprites()
{
	// The embers. They are the whole fire where no tick runs, in the editor and
	// the previews, and what stands in for the flames until those have built up
	// (onRender). Their colours light the surroundings all the time. Each
	// picture fades into the next one.
	const float next = static_cast<float>(anim % EMBER_TICKS) / EMBER_TICKS;
	const int picture = anim / EMBER_TICKS;
	sprites.add(Vec2i((picture % 8) * 32, 320), Vec4f(1.0f, 1.0f, 1.0f, 0.5f * (1.0f - next)));
	sprites.add(Vec2i(((picture + 1) % 8) * 32, 320), Vec4f(1.0f, 1.0f, 1.0f, 0.5f * next));
}

void Fire::onRender(RenderLayer layer,
					const Vec4f& color)
{
	if(layer == RL_FLOOR)
	{
		if(!emberFade) return;

		const float left = (emberFade - level.getTickFraction()) / EMBER_FADE_TICKS;
		Engine::inst().renderSprites(sprites, Vec4f(color.r, color.g, color.b, color.a * left));
	}
	else if(layer == RL_LIGHT)
	{
		level.renderShine(0.5f, 1.0f + 0.05f * sinf(anim / 5.0f) + 0.05f * glowJitter);
	}
}

float Fire::getHeat() const
{
	const float fraction = level.getTickFraction();
	const float embers = max(0.0f, emberFade - fraction) / EMBER_FADE_TICKS;
	const float left = isAlive() ? 1.0f : max(0.0f, deathCountDown - fraction * deathSpeed * 0.02f);
	return left * (1.0f - embers);
}

void Fire::onUpdate()
{
	if(emberFade) emberFade--;

	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem* p_glowParticleSystem = level.getGlowParticleSystem();
	const Vec2f corner = static_cast<Vec2f>(position * 16);
	const std::vector<Object*> objectsOnMe = level.getObjectsAt(position);
	ParticleSystem::Particle p;
	p.id = particleId;
	p.edge = static_cast<uchar>(8 * position.y);

	// Something that stands in the fire hides behind the flames, so they go
	// behind it instead, the ones that are up already included. They stay there
	// until what burns up has done so, or they would hide that. Whoever stands
	// above the fire is covered by them all the same (ParticleSystem::RP_RISEN).
	bool occupied = false;
	if(burnTicks)
	{
		burnTicks--;
		occupied = true;
	}
	for(std::vector<Object*>::const_iterator i = objectsOnMe.begin(); i != objectsOnMe.end(); ++i)
	{
		if((*i)->getFlags() & (OF_MASSIVE | OF_ELEVATOR)) occupied = true;
	}
	if(occupied) p_particleSystem->moveParticles(particleId, level.getBackParticleSystem());
	ParticleSystem* const p_flameSystem = occupied ? level.getBackParticleSystem() : p_particleSystem;

	// The flames: three tongues that rise and sink, each at a pace of its own,
	// and lean together. A particle is born wide and yellow at the bottom,
	// moves in towards its tongue's middle on the way up and ends as an orange
	// tip. It starts all but transparent and grows solid while it shrinks, so
	// that none is ever seen to appear: at full strength each new one would make
	// the bottom of the fire flicker. The core below does the same. Halfway
	// through its life it begins to fade out and stops turning redder, or the
	// tips would be hard dark red spots that vanish all at once. Behind an
	// object they stand further apart and rise higher, to show around it.
	const float time = static_cast<float>(anim);
	const float lean = 0.2f * sinf(0.045f * time) + 0.08f * sinf(0.11f * time);
	for(int i = 0; i < 2; i++)
	{
		const int tongue = random(-1, 1);
		const float reach = (tongue ? (occupied ? 0.6f : 0.7f) : 1.0f) * (0.8f + 0.2f * sinf((0.07f + 0.02f * tongue) * time + 2.0f * tongue));
		const float across = random(-3.0f, 3.0f);
		p.lifetime = static_cast<ushort>((occupied ? 1.25f : 1.0f) * reach * random(36.0f, 58.0f));
		p.damping = 0.9f;
		p.gravity = -0.042f;
		p.positionOnTexture = Vec2b(34, 2);
		p.sizeOnTexture = Vec2b(12, 12);
		p.position = corner + Vec2f(8.0f + (occupied ? 5.0f : 3.0f) * tongue + across, occupied ? random(5.0f, 13.0f) : random(10.0f, 13.0f));
		p.velocity = Vec2f(-0.08f * across + lean, random(-0.4f, -0.2f));
		p.color = Vec4f(1.0f, random(0.85f, 1.0f), random(0.4f, 0.8f), 0.05f);
		p.deltaColor = Vec4f(-0.05f, -0.7f, -0.6f, 1.4f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.03f, 0.03f);
		p.size = random(0.5f, 0.8f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		p_flameSystem->addParticle(p);
	}
	p.fadeOutTicks = 0;

	if(occupied)
	{
		// Small flames that lick at the foot of the object, so that it stands in
		// the fire and not before it.
		p.lifetime = static_cast<ushort>(random(16, 28));
		p.position = corner + Vec2f(8.0f + random(-7.0f, 7.0f), random(13.0f, 15.5f));
		p.velocity = Vec2f(0.5f * lean, random(-0.2f, -0.05f));
		p.size = random(0.38f, 0.55f);
		p.deltaColor = Vec4f(-0.05f, -0.7f, -0.6f, 1.2f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.deltaSize = -0.85f * p.size / p.lifetime;
		p.id = 0;
		p_particleSystem->addParticle(p);
		p.id = particleId;
		p.fadeOutTicks = 0;
	}
	// the white-hot core at the bottom, which rises and turns as the last flame
	// above does
	else if(anim % 2)
	{
		p.lifetime = static_cast<ushort>(random(20, 36));
		p.position = corner + Vec2f(8.0f + random(-3.0f, 3.0f), random(10.0f, 13.0f));
		p.velocity = Vec2f(0.0f, -0.1f);
		p.color = Vec4f(1.0f, 0.8f, 0.6f, 0.0f);
		p.deltaColor = Vec4f(0.0f, -0.4f, -0.4f, 0.3f) / p.lifetime;
		p.size = random(0.6f, 0.9f);
		p.deltaSize = -0.95f * p.size / p.lifetime;
		p_glowParticleSystem->addParticle(p);
	}

	// Sparks that whirl up now and then, cut out of the middle of the
	// flame picture, as a white disc would not take on the colours of the skin.
	if(randomInt() % 25 == 0)
	{
		p.lifetime = static_cast<ushort>(random(30, 60));
		p.damping = 0.95f;
		p.gravity = random(-0.05f, -0.03f);
		p.positionOnTexture = Vec2b(37, 5);
		p.sizeOnTexture = Vec2b(6, 6);
		p.position = corner + Vec2f(8.0f + random(-4.0f, 4.0f), random(4.0f, 10.0f));
		p.velocity = Vec2f(random(-0.4f, 0.4f), random(-0.6f, -0.2f));
		p.color = Vec4f(2.0f, 1.6f, 1.0f, 1.0f);
		p.deltaColor = Vec4f(-1.0f, -1.3f, -0.8f, -0.8f) / p.lifetime;
		p.size = random(0.2f, 0.35f);
		p.deltaSize = -0.4f * p.size / p.lifetime;
		p_glowParticleSystem->addParticle(p);
	}

	// The light on the surroundings, in the colours of the skin's own fire.
	// It is also what brightens the fire in the night vision, which counts
	// the glow system as light. Each is faint and lasts long, as many together
	// make a steady light. With no core before the object it is a little
	// brighter.
	Vec4f light;
	Vec2i lit;
	if(anim % 3 == 0 && getSprites().sample(&light, &lit))
	{
		p.lifetime = static_cast<ushort>(random(50, 80));
		p.damping = 1.0f;
		p.gravity = 0.0f;
		p.positionOnTexture = Vec2b(32, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = corner + Vec2f(8.0f, 6.0f);
		p.velocity = Vec2f(0.0f, 0.0f);
		p.color = Vec4f(light.r, light.g, light.b, occupied ? 0.028f : 0.02f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = 0.0f;
		p.deltaRotation = 0.0f;
		p.size = random(1.5f, 4.0f);
		p.deltaSize = 0.0f;
		p_glowParticleSystem->addParticle(p);
	}

	// Is there an object on the fire?
	for(std::vector<Object*>::const_iterator i = objectsOnMe.begin(); i != objectsOnMe.end(); ++i)
	{
		Object* p_obj = *i;
		if(p_obj == this) continue;

		p_obj->onFire();

		if(p_obj->getFlags() & OF_DESTROYABLE)
		{
			p_obj->setDestroyTime(p_obj->getDestroyTime() - 1);
			if(!p_obj->getDestroyTime())
			{
				// The smoke of the dead fire belongs under the steam.
				if(p_obj->getFlags() & OF_KILL_FIRE) goOut();
				p_obj->burnUp();
				burnTicks = BURN_TICKS;
			}
		}
	}

	anim++;
}

void Fire::goOut()
{
	disappear(0.2f);

	// The flames that are up collapse where they are.
	ParticleSystem* const p_systems[] = {level.getParticleSystem(), level.getGlowParticleSystem(), level.getBackParticleSystem()};
	for(int i = 0; i < 3; i++)
	{
		for(ParticleSystem::ParticleList::iterator it = p_systems[i]->begin(); it != p_systems[i]->end(); ++it)
		{
			ParticleSystem::Particle& p = *it;
			if(p.id != particleId || p.lifetime <= 12) continue;

			p.lifetime = static_cast<ushort>(random(5, 12));
			p.deltaSize = -p.size / p.lifetime;
			p.deltaColor.a = -p.color.a / p.lifetime;
		}
	}

	// dark smoke from the embers
	ParticleSystem::Particle p;
	for(int i = 0; i < 10; i++)
	{
		p.lifetime = static_cast<ushort>(random(60, 140));
		p.damping = 0.9f;
		p.gravity = random(-0.05f, -0.02f);
		p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = static_cast<Vec2f>(position * 16) + Vec2f(8.0f + random(-5.0f, 5.0f), random(9.0f, 14.0f));
		p.velocity = Vec2f(random(-0.2f, 0.2f), random(-0.2f, 0.0f));
		p.color = Vec4f(0.35f, 0.32f, 0.3f, random(0.2f, 0.35f));
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.03f, 0.03f);
		p.size = random(0.4f, 0.8f);
		p.deltaSize = random(0.004f, 0.012f);
		p_systems[0]->addParticle(p);
	}
}
