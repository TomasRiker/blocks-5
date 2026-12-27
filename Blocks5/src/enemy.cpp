#include "pch.h"
#include "enemy.h"
#include "player.h"
#include "engine.h"
#include "tileset.h"
#include "particlesystem.h"

// What a hunting devil's flames gain or lose with every tick, out of 1
static const float FLARE_UP = 0.1f;
static const float DIE_DOWN = 0.04f;

Enemy::Enemy(Level& level,
			 const Vec2i& position,
			 int subType,
			 int dir) : Object(level, 0)
{
	renderLayers = RL_MAIN | RL_LIGHT;
	warpTo(position);
	setMass(1);

	// subType comes out of the level file unchecked (presets.cpp), and only 0
	// and 1 mean anything: any other value would be an enemy that neither
	// draws nor moves.
	if(subType < 0 || subType > 1)
	{
		printfLog("+ WARNING: Enemy with subType %d, which does not exist. Treating it as 0.\n", subType);
		subType = 0;
	}

	this->subType = subType;
	this->dir = wrapIndex(dir, 4);
	shownDir = static_cast<float>(this->dir);
	anim = 0;
	moveCounter = 40;
	thinkCounter = 40;
	soundCounter = 40;
	eatCounter = 40;
	burpCounter = 0;
	targetPosition = Vec2i(-1, -1);
	interest = 0;
	contamination = 100;
	height = 0.0f;
	vy = 0.0f;
	invisibility = 0;
	blaze = 0.0f;
	flamesAt = static_cast<Vec2f>(position * 16);
	flamesEdge = 0;
	flamesHop = 0;
	particleId = ParticleSystem::nextId();

	if(subType == 0)
	{
		flags = OF_MASSIVE | OF_COLLECTABLE | OF_DESTROYABLE | OF_TRANSPORTABLE | OF_BURSTABLE;
		destroyTime = 1;
	}
	else if(subType == 1)
	{
		flags = OF_MASSIVE | OF_COLLECTABLE | OF_DESTROYABLE | OF_TRANSPORTABLE | OF_BURSTABLE | OF_TRIGGER_PANELS;
		destroyTime = 1;
	}

	burstSound = "enemy_burst.ogg";
}

Enemy::~Enemy()
{
}

void Enemy::updateSprites()
{
	if(subType == 0)
	{
		// odd green insect. It wobbles by up to 10 degrees about the direction
		// it faces; the debris gets the angle unrounded.
		int f[] = {0, 1, 0, 2};
		int frame = f[(anim / 4) % 4];

		// Between ticks a share of the next tick's turn and wobble further on.
		float facing = shownDir;
		float wobble = static_cast<float>(anim);
		const float fraction = level.getTickFraction();
		if(fraction != 0.0f)
		{
			float d = static_cast<float>(dir) - shownDir;
			if(d > 2.0f) d -= 4.0f;
			else if(d < -2.0f) d += 4.0f;
			facing += 0.125f * d * fraction;
			if(anim) wobble -= fraction;
		}
		sprites.add(Vec2i(frame * 32, 416)).rotation = 90.0f * facing + 10.0f * sinf(wobble / 4.0f);
	}
	else if(subType == 1)
	{
		// devil's face
		int f[] = {0, 1, 1, 1, 0};
		int frame = f[(anim / 4) % 5];
		sprites.add(Vec2i(64 + frame * 32, 448));
	}
}

void Enemy::onRender(RenderLayer layer,
					 const Vec4f& color)
{
	Vec4f realColor = color;

	if(invisibility)
	{
		realColor.a -= 0.1f * invisibility;
	}

	if(layer == RL_MAIN)
	{
		if(subType == 1)
		{
			// The devil's face floats. Its image rises with the height while
			// its shadow stays on the ground and grows fainter. That is a
			// matter of the pass and therefore does not belong in the sprites.
			// Object::render brackets the whole thing in a push of its own.
			// Between ticks a share of the way to the next tick's height.
			float shownHeight = height;
			const float fraction = level.getTickFraction();
			if(fraction != 0.0f && height != 0.0f)
			{
				float next = height + 0.02f * vy;
				if(next < 0.5f) next = 0.0f;
				shownHeight += (next - height) * fraction;
			}
			if(shadowPass) realColor.a /= 1.0f + 0.25f * shownHeight;
			else Renderer::inst().translate(0.0f, static_cast<float>(static_cast<int>(-shownHeight)));
		}

		Engine::inst().renderSprites(sprites, realColor);
	}
	else if(layer == RL_LIGHT)
	{
		if(subType == 1)
		{
			if(blaze != 0.0f) level.renderShine(1.0f, blaze * (1.0f + 0.05f * glowJitter));
		}
	}
}

void Enemy::onUpdate()
{
	if(invisibility) invisibility--;

	Vec2i facing = intToDir(dir);

	if(level.getAIFlags(position) & 2)
	{
		// contamination
		contamination--;
	}

	if(contamination <= 0) burst();

	if(!thinkCounter--)
	{
		// find the closest player that the enemy can see
		Player* p_closestPlayer = 0;
		int closestDist = 0;
		const std::list<Player*>& players = Player::getInstances();
		for(std::list<Player*>::const_iterator i = players.begin(); i != players.end(); ++i)
		{
			if(!(*i)->isTeleporting())
			{
				int dist = (position - (*i)->getPosition()).lengthSq();
				if(dist < closestDist || !p_closestPlayer)
				{
					if(canSee((*i)->getPosition()))
					{
						p_closestPlayer = *i;
						closestDist = dist;
					}
				}
			}
		}

		if(p_closestPlayer)
		{
			targetPosition = p_closestPlayer->getPosition();
			interest += 2225 - closestDist;
		}

		thinkCounter = random(2, 5);
	}

	if(subType == 0)
	{
		int oldDir = dir;

		if(moveCounter-- <= 0 && fabsf(shownDir - dir) < 0.4f)
		{
			int r = random(0, 8);
			if(interest >= 10000) r = random(0, 40);

			if(contamination < 50)
			{
				if(randomInt() % 2) r = 0;
			}

			interest /= 2;

			switch(r)
			{
			case 0:
				{
					int d = random(-22, 22) / 10;
					if(d) dir += d, anim += 16;
				}
				break;
			case 1:
			case 2:
			case 3:
				if(!tryToMove(facing)) dir += random(-22, 22) / 10;
				anim += 16;
				break;
			default:
				if(r >= 6 && targetPosition.x != -1)
				{
					// walk towards the target
					Vec2i toTarget = targetPosition - position;
					if(toTarget.x && toTarget.y) toTarget.value[random(0, 1)] = 0;
					int d = dirToInt(toTarget);
					toTarget = intToDir(d);
					if(tryToMove(toTarget))
					{
						dir = d;
						anim += 16;
						interest *= 2;
					}
				}
				break;
			}

			if(position == targetPosition || interest < 10)
			{
				targetPosition = Vec2i(-1, -1);
				interest = 0;
			}

			while(dir < 0) dir += 4, shownDir += 4.0f;
			dir %= 4;

			moveCounter = random(4, 7);
		}

		if(anim) anim--;

		float dd = static_cast<float>(dir) - shownDir;
		if(dd > 2.0f) shownDir += 4.0f;
		else if(dd < -2.0f) shownDir -= 4.0f;
		shownDir = 0.125f * dir + 0.875f * shownDir;

		if(!soundCounter)
		{
			if(oldDir != dir)
			{
				// play the scratching sound
				Engine::inst().playSound("enemy1_turn.ogg", false, 0.1f, -100);
				soundCounter = random(15, 55);
			}
		}
		else soundCounter--;

		if(burpCounter)
		{
			burpCounter--;
			if(!burpCounter)
			{
				int s = random(0, 1);
				std::string sound;
				if(s == 0) sound = "enemy1_burp1.ogg";
				else if(s == 1) sound = "enemy1_burp2.ogg";
				Engine::inst().playSound(sound, false, 0.1f);

				// create the burp particles
				ParticleSystem* p_particleSystem = level.getParticleSystem();
				ParticleSystem::Particle p;
				for(int i = 0; i < 10; i++)
				{
					p.lifetime = static_cast<ushort>(random(50, 75));
					p.damping = 0.99f;
					p.gravity = random(-0.005f, -0.02f);
					p.positionOnTexture = Vec2b(96, 32);
					p.sizeOnTexture = Vec2b(16, 16);
					p.position = getDrawnPositionInPixels() + Vec2i(8 + random(-4, 4), 6);
					p.velocity = Vec2f(random(-0.5f, 0.5f), random(-1.0f, -0.5f));
					p.color = Vec4f(random(0.8f, 1.0f), random(0.8f, 1.0f), random(0.8f, 1.0f), 0.25f);
					p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
					p.rotation = random(-0.5f, 0.5f);
					p.deltaRotation = random(-0.05f, 0.05f);
					p.size = random(0.2f, 1.0f);
					p.deltaSize = random(0.0f, 0.01f);
					p_particleSystem->addParticle(p);
				}
			}
		}
	}
	else if(subType == 1)
	{
		if(randomInt() % 2) anim++;

		if(moveCounter-- <= 0)
		{
			int r = random(0, 1);
			if(interest > 6000) r = random(0, 50);

			if(contamination < 50)
			{
				if(randomInt() % 2) r = 0;
			}

			interest /= 2;

			switch(r)
			{
			case 0:
				// random() is inclusive at both ends, and there are four ways.
				tryToMove(intToDir(random(0, 3)));
				break;
			default:
				if(targetPosition.x != -1)
				{
					// walk towards the target
					Vec2i toTarget = targetPosition - position;
					if(toTarget.x && toTarget.y) toTarget.value[random(0, 1)] = 0;
					int d = dirToInt(toTarget);
					toTarget = intToDir(d);
					if(tryToMove(toTarget)) interest *= 2;
				}
				else
				{
					// Where is the trace hottest?
					int bestDir = 0;
					uint bestTrace = 0;
					for(int dir = 0; dir < 4; dir++)
					{
						uint trace = level.getAITrace(position + intToDir(dir));
						if(trace > bestTrace)
						{
							bestTrace = trace;
							bestDir = dir;
						}
					}

					if(bestTrace)
					{
						Vec2i bestDirV = intToDir(bestDir);
						if(!tryToMove(bestDirV))
						{
							// That did not work. Is there another enemy?
							bool reduceTrace = true;
							Object* p_obj = level.getFrontObjectAt(position + bestDirV);
							if(p_obj)
							{
								// If it is another enemy, that does not matter.
								if(p_obj->getType() == "Enemy") reduceTrace = false;
							}

							if(reduceTrace)
							{
								// Make that trace a little less interesting!
								level.setAITrace(position + bestDirV, bestTrace / 2);
							}
						}
						else
						{
							if(bestTrace > 850) interest = 160000;
							else if(bestTrace > 100) interest = 20000;
						}
					}
				}
				break;
			}

			if(position == targetPosition || interest < 10)
			{
				targetPosition = Vec2i(-1, -1);
				interest = 0;
			}

			moveCounter = random(4, 7);
		}

		if(height == 0.0f)
		{
			if(!(randomInt() % 25))
			{
				vy = random(40.0f, 80.0f);
				height = 0.5f;
			}
		}
		else
		{
			height += 0.02f * vy;
			vy -= 0.02f * 400.0f;

			if(height < 0.5f)
			{
				height = 0.0f;
				vy = 0.0f;
			}
		}

		int pr = 700;
		if(interest >= 10000) pr = 350;
		if(!(randomInt() % pr))
		{
			// play the laugh
			Engine::inst().playSound("enemy2_laugh.ogg", false, 0.15f, -100);
		}

		if(interest >= 40000)
		{
			if(!(randomInt() % 200))
			{
				// play the growl
				Engine::inst().playSound("enemy2_growl.ogg", false, 0.15f, -100);
			}
		}

		// The flames flare up as it begins to hunt and die down as it gives up.
		blaze = clamp(blaze + (interest >= 10000 ? FLARE_UP : -DIE_DOWN), 0.0f, 1.0f);
		addFlames();
	}

	if(eatCounter) eatCounter--;
}

void Enemy::addFlames()
{
	// How far it was drawn on in the last tick. A jump, as through a teleporter,
	// is no walk.
	const Vec2f drawnAt = 16.0f * getDrawnPosition();
	Vec2f walk = drawnAt - flamesAt;
	flamesAt = drawnAt;
	if(walk.lengthSq() > 64.0f) walk = Vec2f(0.0f, 0.0f);

	// The flames above its head come out in front of whoever stands there
	// (ParticleSystem::RP_RISEN). Those in the air have to go by its head as it
	// hops or walks up, or they would hide its face. When it walks down, they
	// stay with the row that they come from, or they would hide the face of a
	// devil that runs behind it.
	const int edge = 8 * static_cast<int>(max(0.0f, drawnAt.y + 0.5f) / 16.0f);
	const int hop = static_cast<int>(ceilf(0.5f * height));
	if(edge < flamesEdge || hop != flamesHop)
	{
		ParticleSystem* const p_system = level.getBackParticleSystem();
		for(ParticleSystem::ParticleList::iterator i = p_system->begin(); i != p_system->end(); ++i)
		{
			if(i->id == particleId && i->edge) i->edge = static_cast<uchar>(max(0, min(i->edge + flamesHop, edge) - hop));
		}
	}
	flamesEdge = edge;
	flamesHop = hop;

	if(blaze == 0.0f) return;

	// Made like the flames of the fire object (Fire::onUpdate), with tips that
	// fade out, but they rise faster. They stand behind the face, or it would
	// hardly be seen, and lick up round it to a ragged crown. Each takes along
	// most of the devil's pace at first, so that they stay with it as it runs
	// and stream out behind.
	const Vec2f middle = drawnAt + Vec2f(8.0f, 8.0f - height);
	const float strength = 0.4f + 0.6f * blaze;
	ParticleSystem::Particle p;
	p.id = particleId;
	p.edge = static_cast<uchar>(max(0, edge - hop));
	for(int i = 0; i < 2; i++)
	{
		const float across = random(-7.0f, 7.0f);
		p.lifetime = static_cast<ushort>(strength * (1.0f - 0.05f * fabsf(across)) * random(18.0f, 29.0f));
		p.damping = 0.8f;
		p.gravity = -0.14f;
		p.positionOnTexture = Vec2b(34, 2);
		p.sizeOnTexture = Vec2b(12, 12);
		p.position = middle + Vec2f(across, random(0.0f, 6.0f));
		p.velocity = 0.6f * walk + Vec2f(-0.07f * across, random(-0.6f, -0.2f));
		p.color = Vec4f(1.0f, random(0.85f, 1.0f), random(0.4f, 0.8f), 0.3f);
		p.deltaColor = Vec4f(-0.05f, -0.7f, -0.6f, 1.1f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.05f, 0.05f);
		p.size = strength * random(0.6f, 0.9f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		level.getBackParticleSystem()->addParticle(p);
	}

	// small ones before it, along the lower edge of the face
	if(randomInt() % 2)
	{
		const float r = random(-1.4f, 1.4f);
		p.lifetime = static_cast<ushort>(random(12, 20));
		p.position = middle + 7.5f * Vec2f(sinf(r), cosf(r));
		p.velocity = 0.6f * walk + Vec2f(0.0f, random(-0.3f, 0.0f));
		p.color.a = 0.1f;
		p.deltaColor = Vec4f(-0.05f, -0.7f, -0.6f, 1.2f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.size = strength * random(0.3f, 0.45f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		level.getParticleSystem()->addParticle(p);
	}
	p.fadeOutTicks = 0;

	// sparks
	if(randomInt() % 10 == 0)
	{
		p.lifetime = static_cast<ushort>(random(25, 50));
		p.damping = 0.95f;
		p.gravity = random(-0.06f, -0.03f);
		p.positionOnTexture = Vec2b(37, 5);
		p.sizeOnTexture = Vec2b(6, 6);
		p.position = middle + Vec2f(random(-6.0f, 6.0f), random(-12.0f, -6.0f));
		p.velocity = 0.4f * walk + Vec2f(random(-0.5f, 0.5f), random(-0.8f, -0.2f));
		p.color = Vec4f(2.0f, 1.6f, 1.0f, 1.0f);
		p.deltaColor = Vec4f(-1.0f, -1.3f, -0.8f, -0.8f) / p.lifetime;
		p.size = random(0.2f, 0.35f);
		p.deltaSize = -0.4f * p.size / p.lifetime;
		level.getGlowParticleSystem()->addParticle(p);
	}

	// The light on the surroundings and on its face, out of the same picture, so
	// that it has the colour of the skin's fire
	p.lifetime = static_cast<ushort>(random(16, 24));
	p.damping = 0.8f;
	p.gravity = 0.0f;
	p.positionOnTexture = Vec2b(34, 2);
	p.sizeOnTexture = Vec2b(12, 12);
	p.position = middle;
	p.velocity = 0.6f * walk;
	p.color = Vec4f(1.0f, 0.9f, 0.7f, 0.02f * blaze);
	p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
	p.rotation = random(0.0f, 10.0f);
	p.deltaRotation = 0.0f;
	p.size = random(1.5f, 4.0f);
	p.deltaSize = 0.0f;
	level.getGlowParticleSystem()->addParticle(p);
}

void Enemy::onCollect(Player* p_player)
{
	if(p_player->isTeleporting()) return;

	if(subType == 0)
	{
		if(!eatCounter)
		{
			ParticleSystem* p_particleSystem = level.getParticleSystem();
			ParticleSystem::Particle p;

			// hide the slaughter behind a cloud of dust
			const Sprites& debris = p_player->getSprites();
			const int numTries = debris.getTryCount(150);
			for(int i = 0; i < numTries; i++)
			{
				p.lifetime = 100;
				p.damping = 0.99f;
				p.gravity = 0.005f;
				p.positionOnTexture = Vec2b(0, 0);
				p.sizeOnTexture = Vec2b(16, 16);

				Vec4f sampled;
				Vec2i offset;
				if(!debris.sample(&sampled, &offset)) continue;

				p.position = p_player->getDrawnPositionInPixels() + offset + Vec2i(random(-2, 2), random(-2, 2));
				float a = random(0.0f, 1000.0f);
				p.velocity = Vec2f(sinf(a), cosf(a)) * random(0.05f, 1.0f);
				p.color = sampled;
				p.color.a *= random(0.5f, 1.2f);
				p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
				p.rotation = random(0.0f, 10.0f);
				p.deltaRotation = random(-0.1f, 0.1f);
				p.size = random(0.3f, 0.5f);
				p.deltaSize = random(0.01f, 0.05f);
				p_particleSystem->addParticle(p);
			}

			Engine::inst().playSound("enemy1_eat.ogg", false, 0.1f);
			p_player->disappear(1.5f);
			p_player->censored = true;
			moveCounter = 130;
			eatCounter = 130;
			burpCounter = 100;

			slideDir = -1;
		}
	}
	else if(subType == 1)
	{
		if(!eatCounter)
		{
			ParticleSystem* p_particleSystem = level.getParticleSystem();
			ParticleSystem::Particle p;

			// hide the slaughter behind a cloud of dust
			const Sprites& debris = p_player->getSprites();
			const int numTries = debris.getTryCount(150);
			for(int i = 0; i < numTries; i++)
			{
				p.lifetime = 100;
				p.damping = 0.99f;
				p.gravity = 0.005f;
				p.positionOnTexture = Vec2b(0, 0);
				p.sizeOnTexture = Vec2b(16, 16);

				Vec4f sampled;
				Vec2i offset;
				if(!debris.sample(&sampled, &offset)) continue;

				p.position = p_player->getDrawnPositionInPixels() + offset + Vec2i(random(-2, 2), random(-2, 2));
				float a = random(0.0f, 1000.0f);
				p.velocity = Vec2f(sinf(a), cosf(a)) * random(0.05f, 1.0f);
				p.color = sampled;
				p.color.a *= random(0.5f, 1.2f);
				p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
				p.rotation = random(0.0f, 10.0f);
				p.deltaRotation = random(-0.1f, 0.1f);
				p.size = random(0.3f, 0.5f);
				p.deltaSize = random(0.01f, 0.05f);
				p_particleSystem->addParticle(p);
			}

			Engine::inst().playSound("enemy2_eat.ogg", false, 0.1f);
			p_player->disappear(1.5f);
			p_player->censored = true;
			moveCounter = 130;
			eatCounter = 130;
			burpCounter = 100;

			slideDir = -1;
		}
	}
}

bool Enemy::changeInEditor(int mod)
{
	if(!mod)
	{
		dir++;
		dir %= 4;
		shownDir = static_cast<float>(dir);
	}
	else
	{
		subType++;
		subType %= 2;
	}

	return true;
}

void Enemy::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("subType", subType);
	p_target->SetAttribute("dir", dir);
}

void Enemy::saveExtendedAttributes(TiXmlElement* p_target)
{
	Object::saveExtendedAttributes(p_target);

	p_target->SetAttribute("contamination", contamination);
}

void Enemy::loadExtendedAttributes(TiXmlElement* p_element)
{
	Object::loadExtendedAttributes(p_element);

	p_element->Attribute("contamination", &contamination);
}

std::string Enemy::getToolTip() const
{
	switch(subType % 2)
	{
	case 0: return "$TT_ENEMY1";
	case 1: return "$TT_ENEMY2";
	}

	return toolTip;
}

void Enemy::setInvisibility(int invisibility)
{
	this->invisibility = invisibility;
}

bool Enemy::tryToMove(const Vec2i& dir)
{
	if(invisibility) return false;

	Vec2i np = position + dir;

	// Is there fire?
	const std::vector<Object*> objects = level.getObjectsAt(np);
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i) if((*i)->getType() == "Fire") return false;

	// Is there a laser beam, lava or toxic gas?
	if(level.getAIFlags(np) & (1 | 2 | 4)) return false;

	// Is there an abyss?
	uint tileID = level.getTileAt(0, np);
	const TileSet::TileInfo& tileInfo = level.getTileSet()->getTileInfo(tileID);
	if(tileInfo.type == 3)
	{
		// If there is an elevator, that is fine.
		if(level.getElevatorAt(np)) return move(dir, 1);
		else return false;
	}

	return move(dir, 1);
}

bool Enemy::canSee(const Vec2i& what)
{
	std::vector<Vec2i> points = bresenham(position, what);
	for(uint i = 1; i < points.size() - 1; i++)
	{
		if(!level.isFreeAt(points[i])) return false;
	}

	return true;
}