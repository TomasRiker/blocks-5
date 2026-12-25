#ifndef _TOXICGAS_H
#define _TOXICGAS_H

#include "object.h"
#include "particlesystem.h"

/*** Class for toxic gas ***/

class SoundInstance;

class ToxicGas : public Object
{
public:
	ToxicGas(Level& level, const Vec2i& position);
	~ToxicGas();

	void onRemove();
	void onUpdate();
	void frameBegin();

	// A puff of gas, which the caller still has to place and to set in motion.
	// tone goes from 0, murky, to 1, bright. alpha is how solid it gets, size
	// its width in pixels, ticks how long it lives, both give or take a fifth,
	// and fadeIn the share of its life that it takes to get there.
	static ParticleSystem::Particle createPuff(float tone, float alpha, float size, float ticks, float fadeIn);

private:
	void addPuffs();

	int spreadCounter;
	int puffCounter[2];	// ticks to the next puff behind and before the objects, -1 for a new cloud

	static uint numInstances;
	static SoundInstance* p_soundInst;

	void updateSound();
};

#endif