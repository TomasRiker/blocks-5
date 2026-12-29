#include "pch.h"
#include "bomb.h"
#include "player.h"
#include "damage.h"
#include "tileset.h"
#include "engine.h"
#include "particlesystem.h"

// How much more of a burning bomb's shine there is each tick: it has faded in
// after half a second.
static const float FUSE_LIGHT_STEP = 0.04f;

Bomb::Bomb(Level& level,
		   const Vec2i& position) : Object(level, 1)
{
	renderLayers = RL_MAIN | RL_LIGHT;
	warpTo(position);
	flags = OF_MASSIVE | OF_COLLECTABLE | OF_TRANSPORTABLE;
	countDown = 0;
	fuseLight = 0.0f;
}

Bomb::~Bomb()
{
}

void Bomb::updateSprites()
{
	// bomb
	if(flags & OF_COLLECTABLE) sprites.add(Vec2i(0, 160));
	else sprites.add(Vec2i(32 + 32 * ((countDown / 6) % 4), 160));
}

void Bomb::onRender(RenderLayer layer,
					const Vec4f& color)
{
	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
	else if(layer == RL_LIGHT)
	{
		if(flags & OF_COLLECTABLE) return;

		if(deathCountDown != 1.0f)
		{
			// The intensity fades with the bomb, see Object::render().
			level.renderShine(5.0f, deathCountDown * 3.0f);
		}
		else if(fuseLight > 0.0f)
		{
			// Faint, and round the burning tip of the fuse.
			const float light = min(1.0f, fuseLight + FUSE_LIGHT_STEP * level.getTickFraction());
			level.renderShine(0.5f * light, 0.7f + 0.05f * glowJitter, Vec2f(2.0f, -6.5f));
		}
	}
}

void Bomb::onUpdate()
{
	if(!(flags & OF_COLLECTABLE))
	{
		if(!countDown) countDown = 150;
		else
		{
			// smoke
			float c = static_cast<float>(countDown) / 150.0f;
			ParticleSystem* p_particleSystem = level.getParticleSystem();
			ParticleSystem* p_fireParticleSystem = level.getFireParticleSystem();
			ParticleSystem* p_glowParticleSystem = level.getGlowParticleSystem();
			ParticleSystem::Particle p;
			p.lifetime = 100;
			p.damping = 0.99f;
			p.gravity = 0.005f;
			p.positionOnTexture = Vec2b(0, 0);
			p.sizeOnTexture = Vec2b(16, 16);
			p.position = getDrawnPositionInPixels() + Vec2i(11, 4);
			p.velocity = Vec2f(random(-0.5f, 0.5f), -1.0f);
			p.color = Vec4f(c, c, c, 0.2f);
			p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.2f / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.1f, 0.1f);
			p.size = random(0.3f, 0.5f);
			p.deltaSize = random(0.01f, 0.05f);
			p_particleSystem->addParticle(p);

			fuseLight = min(1.0f, fuseLight + FUSE_LIGHT_STEP);
			addFuseSparks(p_glowParticleSystem, getDrawnPositionInPixels() + Vec2f(10.0f, 1.5f), c);

			countDown--;
			if(!countDown)
			{
				// Explosion!
				disappear(0.2f);
				level.addCameraShake(1.0f);
				level.addFlash(2.0f);
				level.addShockWave(getDrawnPositionInPixels() + Vec2i(8, 8));
				Engine::inst().playSound("explosion.ogg", false, 0.15f, 100);

				// The bomb's own debris needs a block of its own: the loop
				// below finds its victims with getFrontObjectAt(), which
				// skips anything that has called disappear(), the bomb too.
				{
					const Sprites& debris = getSprites();
					const int numTries = debris.getTryCount(random(30, 40));
					for(int i = 0; i < numTries; i++)
					{
						p.lifetime = static_cast<ushort>(random(40, 80));
						p.damping = 0.95f;
						p.gravity = 0.075f;
						p.positionOnTexture = Vec2b(96, 0);
						p.sizeOnTexture = Vec2b(16, 16);

						Vec4f sampled;
						Vec2i offset;
						if(!debris.sample(&sampled, &offset)) continue;

						p.position = getDrawnPositionInPixels() + offset;
						const float r = random(0.0f, 6.283f);
						p.velocity = random(3.0f, 6.0f) * Vec2f(sinf(r), cosf(r));
						p.color = sampled + Vec4f(0.0f, 0.0f, 0.0f, random(0.3f, 0.5f));
						p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
						p.rotation = random(0.0f, 10.0f);
						p.deltaRotation = random(-0.1f, 0.1f);
						p.size = random(0.5f, 1.0f);
						p.deltaSize = -p.size / p.lifetime;
						p_particleSystem->addParticle(p);
					}
				}

				int tileID = level.getTileAt(0, position);
				const TileSet::TileInfo& tileInfo = level.getTileSet()->getTileInfo(tileID);

				// A bomb on the main menu's logo has no ground under it to burn.
				const bool inTheSky = level.isInMenu() && tileInfo.type == -1;
				if(tileInfo.type != 3 && !inTheSky) new Damage(level, position);

				for(int x = -1; x <= 1; x++)
				{
					for(int y = -1; y <= 1; y++)
					{
						bool destroyed = false;
						const Sprites* p_sprites = 0;

						Vec2i pos = position + Vec2i(x, y);
						Vec2i debrisAt = pos * 16;
						int tileID = level.getTileAt(1, pos);
						const TileSet::TileInfo& tileInfo = level.getTileSet()->getTileInfo(tileID);
						if(tileInfo.type == 2)
						{
							// destroy the tile
							level.setTileAt(1, pos, 0);
							destroyed = true;
							p_sprites = &tileInfo.sprites;
						}

						Object* p_obj = level.getFrontObjectAt(pos);
						if(p_obj)
						{
							p_obj->onExplosion();
							if(!p_obj->isAlive())
							{
								destroyed = true;
								p_sprites = &p_obj->getSprites();
								debrisAt = p_obj->getDrawnPositionInPixels();
							}
						}

						if(destroyed && p_sprites)
						{
							// debris
							int n = p_sprites->getTryCount(random(30, 40));
							for(int i = 0; i < n; i++)
							{
								p.lifetime = static_cast<ushort>(random(40, 80));
								p.damping = 0.95f;
								p.gravity = 0.075f;
								p.positionOnTexture = Vec2b(96, 0);
								p.sizeOnTexture = Vec2b(16, 16);

								Vec4f sampled;
								Vec2i offset;
								if(!p_sprites->sample(&sampled, &offset)) continue;

								p.position = debrisAt + offset + Vec2i(random(-2, 2), random(-2, 2));

								// Away from the bomb. Its own cell has no away,
								// and whoever stood on it - a player on their own
								// bomb - scatters anywhere rather than by (0, 0)
								// normalized, which is not a number.
								Vec2f away;
								if(x || y) away = static_cast<Vec2f>(Vec2i(x, y)).normalize();
								else
								{
									const float r = random(0.0f, 6.283f);
									away = Vec2f(sinf(r), cosf(r));
								}
								p.velocity = random(4.0f, 7.0f) * away + Vec2f(random(-0.2f, 0.2f), random(-0.2f, 0.2f));
								p.color = sampled + Vec4f(0.0f, 0.0f, 0.0f, random(0.3f, 0.5f));
								p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
								p.rotation = random(0.0f, 10.0f);
								p.deltaRotation = random(-0.1f, 0.1f);
								p.size = random(0.5f, 1.0f);
								p.deltaSize = -p.size / p.lifetime;
								p_particleSystem->addParticle(p);
							}
						}
					}
				}

				// blast wave
				for(int i = 0; i < 500; i++)
				{
					p.lifetime = 100;
					p.damping = 0.99f;
					p.gravity = 0.0f;
					p.positionOnTexture = Vec2b(0, 0);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = getDrawnPositionInPixels() + Vec2i(8, 8);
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

				// Smoke, which goes in first so that the fire hides it until it
				// burns down.
				const Vec2f center = getDrawnPositionInPixels() + Vec2i(8, 8);
				for(int i = 0; i < 70; i++)
				{
					p.lifetime = static_cast<ushort>(random(90, 190));
					p.damping = 0.85f;
					p.gravity = random(-0.06f, -0.02f);
					p.positionOnTexture = Vec2b(0, 0);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = center;
					const float r = random(0.0f, 6.283f);
					p.velocity = random(0.0f, 5.0f) * Vec2f(sinf(r), cosf(r));
					p.color = Vec4f(0.35f, 0.3f, 0.3f, random(0.15f, 0.3f));
					p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
					p.rotation = random(0.0f, 10.0f);
					p.deltaRotation = random(-0.03f, 0.03f);
					p.size = random(0.8f, 1.4f);
					p.deltaSize = random(0.005f, 0.015f);
					p_particleSystem->addParticle(p);
				}

				// The fire shoots out in tongues, each with a direction and a
				// reach of its own, so the ball has a ragged edge.
				const int NUM_TONGUES = 13;
				Vec2f tongues[NUM_TONGUES];
				for(int i = 0; i < NUM_TONGUES; i++)
				{
					const float r = 6.283f * (i + random(-0.5f, 0.5f)) / NUM_TONGUES;
					tongues[i] = random(3.0f, 7.0f) * Vec2f(sinf(r), cosf(r));
				}

				// fireball
				for(int i = 0; i < 450; i++)
				{
					// Every other one is a flame, which licks upwards and
					// shrinks to a tip. The rest billows and turns to soot.
					const bool flame = i % 2 == 0;
					const float reach = random(0.0f, 1.0f);
					const float r = random(0.0f, 6.283f);
					p.lifetime = static_cast<ushort>(flame ? random(35, 85) : random(50, 120));
					p.damping = 0.85f;
					p.gravity = flame ? random(-0.12f, -0.03f) : random(-0.05f, -0.01f);
					p.positionOnTexture = Vec2b(32, 0);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = center;
					p.velocity = reach * tongues[i % NUM_TONGUES] + random(0.0f, 2.2f - 1.2f * reach) * Vec2f(sinf(r), cosf(r));

					// It cools from yellow through orange: the blue goes first,
					// then the green. What starts above 1 stays at its brightest
					// for a while. In the soot all three run out together, just as
					// the alpha does, so that it ends as brown smoke: with the red
					// last, many layers of it add up to a solid dark red cloud.
					const float heat = random(1.2f, 1.9f);
					p.color = Vec4f(heat, heat * random(0.7f, 0.9f), 0.8f, flame ? random(0.15f, 0.27f) : random(0.09f, 0.21f));
					p.deltaColor = (flame ? Vec4f(-1.4f * heat, -1.6f * p.color.g, -2.0f, -p.color.a) : Vec4f(0.05f, 0.05f, 0.05f, 0.0f) - p.color) / p.lifetime;
					p.rotation = random(0.0f, 10.0f);
					p.deltaRotation = random(-0.05f, 0.05f);
					p.size = random(0.8f, 1.3f) - 0.4f * reach;
					p.deltaSize = flame ? -0.8f * p.size / p.lifetime : random(0.004f, 0.012f);
					if(i % 3) p_particleSystem->addParticle(p);
					else p_fireParticleSystem->addParticle(p);
				}

				// The flash: white-hot fire that glows over all of the above and
				// is gone within a second, and a wide glow around it that lights
				// up the surroundings.
				for(int i = 0; i < 100; i++)
				{
					p.lifetime = static_cast<ushort>(random(12, 50));
					p.damping = 0.75f;
					p.gravity = -0.05f;
					p.positionOnTexture = i % 2 ? Vec2b(64, 0) : Vec2b(32, 0);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = center;
					const float r = random(0.0f, 6.283f);
					p.velocity = random(0.0f, 8.0f) * Vec2f(sinf(r), cosf(r));
					p.color = Vec4f(1.0f, random(0.45f, 0.7f), random(0.15f, 0.4f), random(0.14f, 0.25f));
					p.deltaColor = Vec4f(0.0f, -0.8f * p.color.g, -p.color.b, -p.color.a) / p.lifetime;
					p.rotation = random(0.0f, 10.0f);
					p.deltaRotation = random(-0.05f, 0.05f);
					p.size = random(1.0f, 1.8f);
					p.deltaSize = -0.3f * p.size / p.lifetime;
					p_glowParticleSystem->addParticle(p);
				}
				for(int i = 0; i < 10; i++)
				{
					p.lifetime = static_cast<ushort>(10 + 4 * i);
					p.damping = 1.0f;
					p.gravity = 0.0f;
					p.positionOnTexture = Vec2b(32, 32);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = center;
					p.velocity = Vec2f(0.0f, 0.0f);
					p.color = Vec4f(1.0f, 0.5f, 0.15f, 0.07f);
					p.deltaColor = Vec4f(0.0f, -0.3f, -0.15f, -p.color.a) / p.lifetime;
					p.rotation = 0.0f;
					p.deltaRotation = 0.0f;
					p.size = 3.0f + 1.3f * i;
					p.deltaSize = 0.05f;
					p_glowParticleSystem->addParticle(p);
				}

				// embers
				for(int i = 0; i < 60; i++)
				{
					p.lifetime = static_cast<ushort>(random(40, 120));
					p.damping = 0.94f;
					p.gravity = random(-0.02f, 0.04f);
					p.positionOnTexture = Vec2b(32, 32);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = center;
					const float r = random(0.0f, 6.283f);
					p.velocity = random(1.5f, 6.0f) * Vec2f(sinf(r), cosf(r));
					p.color = Vec4f(2.0f, 1.1f, 0.3f, 1.0f);
					p.deltaColor = Vec4f(-1.0f, -1.0f, -0.4f, -0.6f) / p.lifetime;
					p.rotation = 0.0f;
					p.deltaRotation = 0.0f;
					p.size = random(0.12f, 0.28f);
					p.deltaSize = -0.8f * p.size / p.lifetime;
					if(i % 2) p_particleSystem->addParticle(p);
					else p_fireParticleSystem->addParticle(p);
				}
			}
		}
	}
}

void Bomb::addFuseSparks(ParticleSystem* p_glowParticleSystem,
						 const Vec2f& tip,
						 float left)
{
	ParticleSystem::Particle p;

	// The burning tip. Each of these stands for two frames at a size of its
	// own, which makes it flicker.
	p.lifetime = 3;
	p.positionOnTexture = Vec2b(32, 32);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = tip;
	p.color = Vec4f(1.0f, 0.6f, 0.25f, 0.35f);
	p.size = random(0.4f, 1.3f);
	p_glowParticleSystem->addParticle(p);

	// The sparks: a few every tick, more towards the end, and now and then a
	// whole burst of them, as a firecracker's fuse crackles.
	int numSparks = 1 + static_cast<int>(3.0f * (1.0f - left));
	if(randomInt() % 10 == 0) numSparks += 7;
	for(int i = 0; i < numSparks; i++)
	{
		p.lifetime = static_cast<ushort>(random(6, 18));
		p.damping = 0.9f;
		p.gravity = 0.06f;
		// A strip out of the middle of the white disc, turned the way the
		// spark flies, is a streak.
		p.positionOnTexture = Vec2b(32, 38);
		p.sizeOnTexture = Vec2b(16, 4);
		const float r = random(0.0f, 6.283f);
		p.velocity = random(0.8f, 3.2f) * Vec2f(sinf(r), cosf(r)) + Vec2f(0.0f, -0.5f);
		p.rotation = atan2f(-p.velocity.y, p.velocity.x);
		p.color = Vec4f(2.0f, 1.6f, 0.9f, 1.0f);
		p.deltaColor = Vec4f(-1.0f, -1.3f, -0.9f, -0.7f) / p.lifetime;
		p.size = random(0.15f, 0.35f);
		p.deltaSize = -0.5f * p.size / p.lifetime;
		p_glowParticleSystem->addParticle(p);
	}
}

void Bomb::onCollect(Player* p_player)
{
	// give the bomb to the player
	p_player->addInventory(0, 1);
	disappear(0.2f);

	Engine::inst().playSound("bomb.ogg", false, 0.15f, 100);
}

void Bomb::onExplosion()
{
	if(flags & OF_COLLECTABLE)
	{
		flags &= ~OF_COLLECTABLE;
		countDown = 5;
	}
	else if(countDown > 5) countDown = 5;
}

bool Bomb::reflectLaser(Vec2i& dir,
						bool lightBarrier)
{
	if(!lightBarrier) onExplosion();
	return false;
}

bool Bomb::reflectProjectile(Vec2f& velocity)
{
	onExplosion();
	return false;
}

void Bomb::onFire()
{
	onExplosion();
}

// A lit bomb is one that has lost OF_COLLECTABLE, and countDown is its fuse.
// The level file holds neither, so a hotel save carries both, or the bomb
// would come back unlit and could be picked up again.
void Bomb::saveExtendedAttributes(TiXmlElement* p_target)
{
	Object::saveExtendedAttributes(p_target);

	if(!(flags & OF_COLLECTABLE))
	{
		p_target->SetAttribute("lit", 1);
		p_target->SetAttribute("countDown", countDown);
	}
}

void Bomb::loadExtendedAttributes(TiXmlElement* p_element)
{
	Object::loadExtendedAttributes(p_element);

	int lit = 0;
	p_element->QueryIntAttribute("lit", &lit);
	if(lit)
	{
		flags &= ~OF_COLLECTABLE;
		p_element->QueryIntAttribute("countDown", &countDown);

		// As any level may carry these, held to the 150 that onUpdate()
		// lights a fuse with: a negative count never comes down to the bang.
		countDown = clamp(countDown, 0, 150);
	}
}