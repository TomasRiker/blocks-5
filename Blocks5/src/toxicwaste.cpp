#include "pch.h"
#include "toxicwaste.h"
#include "toxicgas.h"
#include "engine.h"
#include "particlesystem.h"

ToxicWaste::ToxicWaste(Level& level,
					   const Vec2i& position) : Object(level, 1)
{
	renderLayers = RL_MAIN;
	warpTo(position);
	flags = OF_MASSIVE | OF_TRANSPORTABLE | OF_DESTROYABLE;
	destroyTime = 1;
}

ToxicWaste::~ToxicWaste()
{
}

void ToxicWaste::updateSprites()
{
	// toxic waste barrel
	sprites.add(Vec2i(192, 352));
}

void ToxicWaste::onRender(RenderLayer layer,
						  const Vec4f& color)
{
	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
}

void ToxicWaste::onUpdate()
{
}

void ToxicWaste::onExplosion()
{
	disappear(0.2f);

	const Vec2f center = static_cast<Vec2f>(getDrawnPositionInPixels()) + Vec2f(8.0f, 8.0f);

	// The gas shoots out of the barrel, slows down and hangs there while it
	// thins out. The faster a puff is, the sooner it is gone, so the cloud
	// frays from the outside in.
	for(int i = 0; i < 90; i++)
	{
		const bool behind = i % 3 == 0;
		const float speed = random(0.1f, 1.0f);
		const float r = random(0.0f, 6.283f);
		ParticleSystem::Particle p = ToxicGas::createPuff(behind ? random(0.0f, 0.4f) : random(0.3f, 1.0f),
														  random(0.25f, 0.45f), 23.0f, 230.0f - 110.0f * speed, 0.05f);
		p.damping = 0.955f;
		p.gravity = -0.002f;
		p.position = center + Vec2f(random(-3.0f, 3.0f), random(-3.0f, 3.0f));
		p.velocity = 2.6f * speed * Vec2f(sinf(r), cosf(r));
		p.deltaRotation *= 1.5f;
		p.deltaSize = random(1.0f, 1.6f) * p.size / p.lifetime;
		(behind ? level.getBackGasParticleSystem() : level.getGasParticleSystem())->addParticle(p);
	}

	// drops of the waste itself
	for(int i = 0; i < 24; i++)
	{
		ParticleSystem::Particle p;
		p.lifetime = static_cast<ushort>(random(25, 50));
		p.damping = 0.97f;
		p.gravity = 0.09f;
		p.positionOnTexture = Vec2b(96, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = center + Vec2f(random(-4.0f, 4.0f), random(-5.0f, 3.0f));
		p.velocity = Vec2f(random(-1.6f, 1.6f), random(-2.6f, -0.4f));
		p.color = Vec4f(random(0.6f, 0.85f), 1.0f, random(0.1f, 0.3f), 1.0f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.7f / p.lifetime);
		p.size = random(0.15f, 0.4f);
		p.deltaSize = -0.4f * p.size / p.lifetime;
		level.getParticleSystem()->addParticle(p);
	}

	// create the gas object
	new ToxicGas(level, position);
}

bool ToxicWaste::reflectLaser(Vec2i& dir,
							  bool lightBarrier)
{
	if(!lightBarrier) onExplosion();
	return false;
}

bool ToxicWaste::reflectProjectile(Vec2f& velocity)
{
	onExplosion();
	return false;
}

void ToxicWaste::onFire()
{
	onExplosion();
}