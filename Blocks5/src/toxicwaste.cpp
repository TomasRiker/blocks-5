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

	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem::Particle p;

	// green toxic gas cloud
	for(int i = 0; i < 250; i++)
	{
		p.lifetime = static_cast<ushort>(random(150, 300));
		p.damping = 0.96f;
		p.gravity = -0.005f;
		if(randomInt() % 2) p.positionOnTexture = Vec2b(0, 64);
		else p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = getDrawnPositionInPixels() + Vec2i(random(6, 10), random(6, 10));
		const float r = random(0.0f, 6.283f);
		p.velocity = random(0.0f, 3.0f) * Vec2f(sinf(r), cosf(r));
		p.color = Vec4f(random(0.4f, 1.0f), random(0.75f, 1.0f), random(0.0f, 0.5f), random(0.15f, 0.4f));
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.05f, 0.05f);
		p.size = random(0.3f, 1.0f);
		p.deltaSize = random(0.0f, 0.025f);
		p_particleSystem->addParticle(p);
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