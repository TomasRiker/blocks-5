#include "pch.h"
#include "fire.h"
#include "engine.h"
#include "particlesystem.h"

Fire::Fire(Level& level,
		   const Vec2i& position) : Object(level, 100)
{
	renderLayers = RL_FLOOR | RL_LIGHT;
	warpTo(position);
	flags = OF_FIXED;
	anim = position.x * 5 + position.y * 200;
}

Fire::~Fire()
{
}

void Fire::updateSprites()
{
	// fire
	sprites.add(Vec2i((anim / 5 % 8) * 32, 320), Vec4f(1.0f, 1.0f, 1.0f, 0.5f));
}

void Fire::onRender(RenderLayer layer,
					const Vec4f& color)
{
	if(layer == RL_FLOOR) Engine::inst().renderSprites(sprites, color);
	else if(layer == RL_LIGHT)
	{
		level.renderShine(0.5f, 1.0f + 0.05f * sinf(anim / 5.0f) + 0.05f * glowJitter);
	}
}

void Fire::onUpdate()
{
	// fire
	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem* p_fireParticleSystem = level.getFireParticleSystem();
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(random(60, 100));
	p.damping = 0.9f;
	p.gravity = -0.04f;
	p.positionOnTexture = Vec2b(32, 0);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = position * 16 + Vec2i(random(6, 10), random(6, 10));
	p.velocity = Vec2f(random(-0.5f, 0.5f), random(-0.5f, 0.5f));
	p.color = Vec4f(random(0.5f, 1.0f), random(0.8f, 1.0f), random(0.0f, 0.25f), random(0.2f, 0.4f));
	const float dc = -1.5f / (p.lifetime + random(-25, 25));
	p.deltaColor = Vec4f(dc, dc, dc, -p.color.a / p.lifetime);
	p.rotation = random(0.0f, 10.0f);
	p.deltaRotation = random(-0.1f, 0.1f);
	p.size = random(0.5f, 0.9f);
	p.deltaSize = random(-0.015f, -0.0075f);
	if(randomInt() % 2) p_particleSystem->addParticle(p);
	else p_fireParticleSystem->addParticle(p);

	// Is there an object on the fire?
	const std::vector<Object*> objectsOnMe = level.getObjectsAt(position);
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
				p_obj->disappear(0.2f);

				Engine::inst().playSound("vaporize.ogg", false, 0.15f);

				// debris
				const Sprites& debris = p_obj->getSprites();
				int n = debris.getTryCount(random(50, 80));
				for(int i = 0; i < n; i++)
				{
					p.lifetime = static_cast<ushort>(random(60, 120));
					p.damping = 0.9f;
					p.gravity = -0.1f;
					p.positionOnTexture = Vec2b(96, 0);
					p.sizeOnTexture = Vec2b(16, 16);
					Vec4f sampled;
					Vec2i offset;
					if(!debris.sample(&sampled, &offset)) continue;

					p.position = p_obj->getDrawnPositionInPixels() + offset + Vec2i(random(-2, 2), random(-2, 2));
					p.velocity = Vec2f(random(-0.2f, 0.2f), random(-0.2f, 0.2f));
					p.color = sampled;
					p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
					p.rotation = random(0.0f, 10.0f);
					p.deltaRotation = random(-0.1f, 0.1f);
					p.size = random(0.5f, 1.5f);
					p.deltaSize = random(0.01f, 0.05f);
					if(randomInt() % 2) p_particleSystem->addParticle(p);
					else p_fireParticleSystem->addParticle(p);
				}

				if(p_obj->getFlags() & OF_KILL_FIRE)
				{
					// The fire goes out now!
					const Sprites& ownDebris = getSprites();
					const int numTries = ownDebris.getTryCount(50);
					for(int i = 0; i < numTries; i++)
					{
						p.lifetime = static_cast<ushort>(random(80, 150));
						p.damping = 0.9f;
						p.gravity = -0.03f;
						p.positionOnTexture = Vec2b(0, 0);
						p.sizeOnTexture = Vec2b(16, 16);

						Vec4f sampled;
						Vec2i offset;
						if(!ownDebris.sample(&sampled, &offset)) continue;

						p.position = position * 16 + offset + Vec2i(random(-2, 2), random(-2, 2));
						p.velocity = Vec2f(random(-0.5f, 0.5f), random(-0.5f, 0.5f));
						p.color = sampled;
						const float dc = -0.5f / (p.lifetime + random(-25, 25));
						p.deltaColor = Vec4f(dc, dc, dc, -p.color.a / p.lifetime);
						p.rotation = random(0.0f, 10.0f);
						p.deltaRotation = random(-0.1f, 0.1f);
						p.size = random(0.6f, 0.9f);
						p.deltaSize = random(0.01f, 0.02f);
						if(randomInt() % 2) p_particleSystem->addParticle(p);
						else p_fireParticleSystem->addParticle(p);
					}

					disappear(0.2f);
				}
			}
		}
	}

	anim++;
}