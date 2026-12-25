#include "pch.h"
#include "toxicgas.h"
#include "tileset.h"
#include "engine.h"
#include "sound.h"
#include "soundinstance.h"
#include "particlesystem.h"

uint ToxicGas::numInstances = 0;
SoundInstance* ToxicGas::p_soundInst = 0;

ToxicGas::ToxicGas(Level& level,
				   const Vec2i& position) : Object(level, 0)
{
	type = "ToxicGas";
	warpTo(position);
	flags = OF_PROXY | OF_NO_SHADOW;
	spreadCounter = random(50, 80);
	puffCounter[0] = puffCounter[1] = -1;

	numInstances++;

	if(numInstances == 1)
	{
		// This is the first instance. Play the sound!
		Sound* p_sound = Manager<Sound>::inst().request("gas.ogg");
		p_soundInst = p_sound->createInstance(true);
		p_sound->release();
		if(p_soundInst)
		{
			p_soundInst->setVolume(0.0f);
			p_soundInst->play(true);
		}
	}

	// Every new cloud, not only the first, or the hiss would stay where the
	// first put it however far the gas spread.
	updateSound();
}

ToxicGas::~ToxicGas()
{
}

void ToxicGas::onRemove()
{
	numInstances--;

	if(!numInstances)
	{
		if(p_soundInst)
		{
			// The last instance is gone. Stop the sound.
			p_soundInst->stop();
			p_soundInst = 0;
		}
	}
	else updateSound();
}

void ToxicGas::onUpdate()
{
	addPuffs();

	std::vector<Object*> objects = level.getObjectsAt(position);
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getFlags() & OF_BLOCK_GAS)
		{
			disappear(0.0f);
			return;
		}
	}

	if(spreadCounter > 0) spreadCounter--;
	else if(spreadCounter == 0)
	{
		// spread in every free direction
		for(int dir = 0; dir < 4; dir++)
		{
			Vec2i p = position + intToDir(dir);
			if(!level.isValidPosition(p)) continue;

			// if there is already gas there, skip it
			if(level.getAIFlags(p) & 2) continue;

			// Tiles block the gas.
			uint tileID = level.getTileAt(1, p);
			const TileSet::TileInfo& tileInfo = level.getTileSet()->getTileInfo(tileID);
			if(tileInfo.type == 1 || tileInfo.type == 2) continue;

			// Objects?
			objects = level.getObjectsAt(p);
			bool blocked = false;
			for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
			{
				if((*i)->getFlags() & OF_BLOCK_GAS)
				{
					blocked = true;
					break;
				}
			}

			if(blocked) continue;

			// create a new gas object
			new ToxicGas(level, p);
		}

		spreadCounter = random(50, 80);
	}
}

ParticleSystem::Particle ToxicGas::createPuff(float tone,
											  float alpha,
											  float size,
											  float ticks,
											  float fadeIn)
{
	ParticleSystem::Particle p;
	p.lifetime = static_cast<ushort>(ticks * random(0.8f, 1.2f));
	p.fadeOutTicks = static_cast<ushort>((1.0f - fadeIn) * p.lifetime);
	p.damping = 1.0f;
	p.positionOnTexture = Vec2b(static_cast<uchar>(64 * random(0, 1)), static_cast<uchar>(64 * random(0, 1)));
	p.sizeOnTexture = Vec2b(64, 64);
	p.color = Vec4f(0.2f + 0.65f * tone, 0.42f + 0.58f * tone, 0.05f + 0.25f * tone, 0.0f);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, alpha / (p.lifetime - p.fadeOutTicks));
	p.rotation = random(0.0f, 6.283f);
	p.deltaRotation = random(0.004f, 0.016f) * (randomInt() % 2 ? 1.0f : -1.0f);
	p.size = size * random(0.8f, 1.2f) / 64.0f;
	p.deltaSize = 0.4f * p.size / p.lifetime;
	return p;
}

// The gas is made of large thin puffs that turn slowly and drift. Each one
// fades in and out again, so that none is ever seen to appear or to go. The dark
// ones lie behind the objects and the bright ones before them, which puts
// whatever stands in the gas inside it.
void ToxicGas::addPuffs()
{
	for(int i = 0; i < 2; i++)
	{
		// One puff every so many ticks, not one at random, or some cells would
		// have none for a while. A new cloud starts with a few at once that end
		// at different times. More puffs or stronger ones (the alphas) make the
		// gas denser.
		if(puffCounter[i] > 0)
		{
			puffCounter[i]--;
			continue;
		}
		const bool behind = !i;
		const int n = puffCounter[i] < 0 ? 3 : 1;
		puffCounter[i] = behind ? random(38, 60) : random(48, 76);

		for(int j = 0; j < n; j++)
		{
			ParticleSystem::Particle p = behind ?
				createPuff(random(0.1f, 0.5f), random(0.3f, 0.5f), 36.0f, 110.0f - 25.0f * j, 0.4f) :
				createPuff(random(0.6f, 1.0f), random(0.22f, 0.42f), 31.0f, 90.0f - 20.0f * j, 0.4f);
			const float r = random(0.0f, 6.283f);
			p.position = static_cast<Vec2f>(position * 16) + Vec2f(random(1.0f, 15.0f), random(1.0f, 15.0f));
			p.velocity = random(0.02f, 0.1f) * Vec2f(sinf(r), cosf(r));
			(behind ? level.getBackGasParticleSystem() : level.getGasParticleSystem())->addParticle(p);
		}
	}
}

void ToxicGas::frameBegin()
{
	Object::frameBegin();
	level.setAIFlag(position, 2);
}

void ToxicGas::updateSound()
{
	if(!p_soundInst) return;

	// The hiss follows the amount of gas, and slides there rather than
	// jumping: from the 0 the first cloud starts it at, 0.05 per tick has it
	// most of the way up after half a second and settled after one and a
	// half. Larger is quicker.
	const float volume = 1.0f / (40.0f * 20.0f) * numInstances;
	p_soundInst->slideVolume(clamp(volume, 0.5f, 1.0f), 0.05f);
}