#include "pch.h"
#include "cannon.h"
#include "particlesystem.h"
#include "tileset.h"
#include "engine.h"
#include "projectile.h"

Cannon::Cannon(Level& level,
			   const Vec2i& position,
			   uint color,
			   int dir) : Object(level, 1)
{
	renderLayers = RL_MAIN | RL_LIGHT;
	warpTo(position);
	flags = OF_MASSIVE | OF_FIXED | OF_DESTROYABLE | OF_TRANSPORTABLE;
	destroyTime = 125;
	this->color = color;
	this->dir = wrapIndex(dir, 4);
	shownDir = this->dir;
	reload = 0;
}

Cannon::~Cannon()
{
}

void Cannon::updateSprites()
{
	// Base and barrel. The barrel turns smoothly with shownDir, the base
	// does not.
	const Vec4f realColor = getStdColor(this->color);
	sprites.add(Vec2i(96, 416), realColor);

	int frame;
	if(reload <= 25) frame = 0;
	else if(reload <= 30) frame = 2;
	else frame = 1;
	sprites.add(Vec2i(128 + frame * 32, 416), realColor).rotation = 90.0f * aimAt(level.getTickFraction());
}

void Cannon::onRender(RenderLayer layer,
					  const Vec4f& color)
{
	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
	else if(layer == RL_LIGHT)
	{
		if(reload)
		{
			float s = static_cast<float>(reload) / 100;
			s *= s;
			s *= s;
			s *= s;
			s *= s;
			const Vec2f up = 6 * intToDir(dir);
			level.renderShine(s * 2.0f, s * 2.0f, up);
		}
	}
}

// The barrel's direction a share of a tick past the last, drawn on towards
// where the next tick turns it: onUpdate()'s step, worked out on a copy.
float Cannon::aimAt(float fraction) const
{
	float from = static_cast<float>(shownDir);
	if(fraction == 0.0f) return from;

	float dd = static_cast<float>(dir) - from;
	if(dd > 2.0f) from += 4.0f;
	else if(dd < -2.0f) from -= 4.0f;
	dd = static_cast<float>(dir) - from;
	float to = static_cast<float>(dir);
	if(dd > 0.03f) to = from + 0.03f;
	else if(dd < -0.03f) to = from - 0.03f;
	return from + (to - from) * fraction;
}

void Cannon::onUpdate()
{
	// aim the cannon
	double dd = static_cast<double>(dir) - shownDir;
	if(dd > 2.0) shownDir += 4.0;
	else if(dd < -2.0) shownDir -= 4.0;
	dd = static_cast<double>(dir) - shownDir;
	if(dd > 0.03) shownDir += 0.03;
	else if(dd < -0.03) shownDir -= 0.03;
	else shownDir = dir;

	if(reload)
	{
		Vec2f up = intToDir(dir);

		ParticleSystem* p_particleSystem = level.getParticleSystem();
		ParticleSystem::Particle p;

		// smoke
		p.lifetime = static_cast<ushort>(random(25, 50));
		p.damping = 0.99f;
		p.gravity = 0.005f;
		p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = Vec2f(7.5f, 7.5f) + 6.0f * up + getDrawnPosition() * 16.0f;
		p.velocity = Vec2f(random(-0.25f, 0.25f), -1.0f);
		float c = random(0.75f, 1.0f);
		p.color = Vec4f(c, c, c, random(0.15f, 0.2f));
		p.deltaColor = -p.color / static_cast<float>(p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.1f, 0.1f);
		p.size = random(0.2f, 0.3f);
		p.deltaSize = random(0.01f, 0.05f);
		p_particleSystem->addParticle(p);

		reload--;
	}
}

bool Cannon::changeInEditor(int mod)
{
	if(!mod)
	{
		color++;
		color %= 6;
	}
	else
	{
		dir++;
		dir %= 4;
		shownDir = dir;
	}

	return true;
}

void Cannon::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("color", color);
	p_target->SetAttribute("dir", dir);
}

void Cannon::saveExtendedAttributes(TiXmlElement* p_target)
{
	Object::saveExtendedAttributes(p_target);

	char temp[256] = "";
	sprintf(temp, "%f", shownDir);
	p_target->SetAttribute("shownDir", temp);

	// A cannon saved while it reloads comes back reloading, not ready to fire.
	p_target->SetAttribute("reload", reload);
}

void Cannon::loadExtendedAttributes(TiXmlElement* p_element)
{
	Object::loadExtendedAttributes(p_element);

	// QueryDoubleAttribute rather than Attribute() and sscanf: it leaves
	// shownDir alone where the attribute is missing, whereas Attribute()
	// would hand a null pointer straight into sscanf there.
	p_element->QueryDoubleAttribute("shownDir", &shownDir);

	// onUpdate() closes a gap of more than two quarter turns by four per
	// tick, and fire() waits for it: a barrel a level file puts far off
	// would not fire for hours. Whole turns are the same picture, so the gap
	// is reduced to the two quarter turns either side - where a saved game's
	// own gap, up to about five after quick switching, would have landed in
	// its next tick anyway.
	const double aim = dir;
	if(!isFiniteFloat(static_cast<float>(shownDir))) shownDir = aim;
	else
	{
		double gap = fmod(shownDir - aim, 4.0);
		if(gap > 2.0) gap -= 4.0;
		else if(gap < -2.0) gap += 4.0;
		shownDir = aim + gap;
	}

	// As any level may carry it, held to the 100 that fire() sets: a negative
	// reload never counts down to 0, and the cannon would never fire again.
	p_element->QueryIntAttribute("reload", &reload);
	reload = clamp(reload, 0, 100);
}

uint Cannon::getColor() const
{
	return color;
}

bool Cannon::fire()
{
	// Not reloaded yet?
	if(reload) return false;

	// Not finished aiming yet?
	const double dd = static_cast<double>(dir) - shownDir;
	if(fabs(dd) > 0.1) return false;

	// compute the direction vectors
	Vec2f up, right;
	switch(dir % 4)
	{
	case 0: up = Vec2f(0.0f, -1.0f), right = Vec2f(1.0f, 0.0f); break;
	case 1: up = Vec2f(1.0f, 0.0f), right = Vec2f(0.0f, 1.0f); break;
	case 2: up = Vec2f(0.0f, 1.0f), right = Vec2f(-1.0f, 0.0f); break;
	case 3: up = Vec2f(-1.0f, 0.0f), right = Vec2f(0.0f, -1.0f); break;
	}

	// fire the projectile
	new Projectile(level, Vec2f(7.5f, 7.5f) + 5.0f * up + shownPosition * 16.0f, up * Projectile::CANNON_SPEED);

	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem* p_glowParticleSystem = level.getGlowParticleSystem();
	const Vec2f muzzle = Vec2f(7.5f, 7.5f) + 5.0f * up + getDrawnPosition() * 16.0f;
	ParticleSystem::Particle p;

	// The flash: a long tongue of fire forward and a short one to each side.
	// Few and solid particles, 30 in all, because a level can have ten cannons
	// that all fire in the same tick. The colours are the skin's own flame
	// picture's, so that its fire and its cannons go together.
	p.gravity = 0.0f;
	p.positionOnTexture = Vec2b(34, 2);
	p.sizeOnTexture = Vec2b(12, 12);
	const Vec2f jets[] = {up, right, -right};
	for(int j = 0; j < 3; j++)
	{
		const Vec2f along = jets[j];
		const Vec2f across(-along.y, along.x);
		const float reach = j ? 0.75f : 1.0f;

		// The flames. Their speeds are spread evenly from the muzzle to the
		// tip, or so few would leave gaps, and they brake hard, so the fire
		// stays at the barrel. Towards the tip they are smaller and die sooner.
		// They cool from yellow to red: the blue goes first, then the green.
		const int numFlames = j ? 5 : 8;
		for(int i = 0; i < numFlames; i++)
		{
			const float tip = (static_cast<float>(i) + random(0.0f, 1.0f)) / numFlames;
			p.lifetime = static_cast<ushort>(random(10.0f, 15.0f) - 4.0f * tip);
			p.damping = 0.72f;
			p.position = muzzle;
			p.velocity = reach * (1.0f + 7.5f * tip) * along + random(-0.7f, 0.7f) * across;
			p.color = Vec4f(1.3f, random(0.9f, 1.3f), 0.9f, 1.1f);
			p.deltaColor = Vec4f(-0.4f, -0.9f, -0.9f, -0.9f) / p.lifetime;
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.1f, 0.1f);
			p.size = (j ? 0.6f : 1.0f) * (random(0.75f, 0.95f) - 0.4f * tip);
			p.deltaSize = -0.6f * p.size / p.lifetime;
			p_particleSystem->addParticle(p);
		}

		// The white-hot core, which shines over the flames and is gone first.
		const int numCores = j ? 2 : 4;
		for(int i = 0; i < numCores; i++)
		{
			const float tip = (static_cast<float>(i) + 0.5f) / numCores;
			p.lifetime = static_cast<ushort>(random(5, 8));
			p.position = muzzle;
			p.velocity = reach * (0.5f + 5.0f * tip) * along;
			p.color = Vec4f(1.3f, 1.1f, 0.9f, 0.7f);
			p.deltaColor = Vec4f(0.0f, -0.4f, -0.6f, -p.color.a) / p.lifetime;
			p.size = (j ? 0.65f : 1.0f) * (1.0f - 0.4f * tip);
			p.deltaSize = -0.3f * p.size / p.lifetime;
			p_glowParticleSystem->addParticle(p);
		}
	}

	// Sparks that fly on ahead of the fire
	p.positionOnTexture = Vec2b(37, 5);
	p.sizeOnTexture = Vec2b(6, 6);
	for(int i = 0; i < 4; i++)
	{
		p.lifetime = static_cast<ushort>(random(12, 25));
		p.damping = 0.9f;
		p.gravity = 0.05f;
		p.position = muzzle;
		p.velocity = random(2.5f, 6.0f) * up + random(-2.0f, 2.0f) * right;
		p.color = Vec4f(2.0f, 1.8f, 1.2f, 1.0f);
		p.deltaColor = Vec4f(-1.0f, -1.3f, -1.0f, -0.7f) / p.lifetime;
		p.size = random(0.25f, 0.4f);
		p.deltaSize = -0.5f * p.size / p.lifetime;
		p_glowParticleSystem->addParticle(p);
	}

	reload = 100;
	return true;
}

void Cannon::rotate()
{
	dir++;
	dir %= 4;
}