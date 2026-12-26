#ifndef _RAINSPLASH_H
#define _RAINSPLASH_H

#include "particlesystem.h"

// The splashes of the rain on the floor: eight droplets each, which fly apart.
// All eight are one particle, whose picture changes from tick to tick and whose quad
// grows with them. A wet floor has hundreds of splashes at a time, and some old
// drivers work out every corner of a quad on the processor.

namespace RainSplash
{
	// The pictures, made at skin load out of the droplet in the particle sprites,
	// which must keep their pixels.
	Texture* bake(Texture* p_sprites);

	// A new splash, for a particle system that draws from that texture
	ParticleSystem::Particle create(const Vec2f& position);
}

#endif
