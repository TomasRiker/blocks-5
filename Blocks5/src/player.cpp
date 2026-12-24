#include "pch.h"
#include "player.h"
#include "tileset.h"
#include "presets.h"
#include "engine.h"
#include "font.h"
#include "gui.h"
#include "texture.h"
#include "sound.h"
#include "soundinstance.h"
#include "particlesystem.h"

uint Player::numInstances = 0;
std::list<Player*> Player::instances;
SoundInstance* Player::p_toxicSoundInst = 0;
SoundInstance* Player::p_maskSoundInst = 0;

Player::Player(Level& level,
			   const Vec2i& position,
			   uint character,
			   bool active) : Object(level, 0)
{
	renderLayers = RL_MAIN | RL_EFFECT | RL_LIGHT;
	warpTo(position);
	flags = OF_MASSIVE | OF_FIXED | OF_DESTROYABLE | OF_TRIGGER_PANELS | OF_TRANSPORTABLE | OF_BURSTABLE;
	destroyTime = 1;
	burstSound = "player_burst.ogg";

	interpolation = 0.3;
	// three characters; the level file may say anything
	this->character = character % 3;
	this->active = false;
	if(active) activate();
	touch = 0;
	push = 0;
	p_bomb = 0;
	walk = level.isInMenu() ? 0 : 40;
	plantBomb = level.isInMenu() ? 0 : 40;
	censored = false;
	contamination = 0;

	for(int i = 0; i < 8; i++) inventory[i] = 0;

	if(!level.isInEditor() && !level.isInCat())
	{
		numInstances++;
		instances.push_back(this);

		if(numInstances == 1)
		{
			// This is the first instance. Create the sound instance and pause it.
			Sound* p_sound = Manager<Sound>::inst().request("toxic.ogg");
			p_toxicSoundInst = p_sound->createInstance(true);
			p_sound->release();

			if(p_toxicSoundInst)
			{
				p_toxicSoundInst->setVolume(0.0f);
				p_toxicSoundInst->setPitch(0.1f);
				p_toxicSoundInst->play(true);
				p_toxicSoundInst->pause();
			}

			p_sound = Manager<Sound>::inst().request("mask.ogg");
			p_maskSoundInst = p_sound->createInstance(true);
			p_sound->release();

			if(p_maskSoundInst)
			{
				p_maskSoundInst->setVolume(0.0f);
				p_maskSoundInst->setPitch(0.1f);
				p_maskSoundInst->play(true);
				p_maskSoundInst->pause();
			}
		}
	}

	if(level.isInCat()) this->active = true;
}

Player::~Player()
{
}

void Player::onRemove()
{
	if(level.getActivePlayer() == this && p_toxicSoundInst && p_maskSoundInst)
	{
		p_toxicSoundInst->slideVolume(-1.0f, 0.1f);
		p_toxicSoundInst->slidePitch(1.0f, 0.1f);
		p_maskSoundInst->slideVolume(-1.0f, 0.2f);
		p_maskSoundInst->slidePitch(1.0f, 0.2f);
	}

	deactivate();

	if(!level.isInEditor() && !level.isInCat())
	{
		numInstances--;
		instances.remove(this);

		if(!numInstances)
		{
			// The last instance is gone. Stop the sound.
			if(p_toxicSoundInst) p_toxicSoundInst->stop();
			p_toxicSoundInst = 0;
			if(p_maskSoundInst) p_maskSoundInst->stop();
			p_maskSoundInst = 0;
		}
	}
}

void Player::updateSprites()
{
	// the player and, if he has one, the gas mask on top
	sprites.add(Vec2i(character * 64 + (active ? 0 : 32), 224));

	if(inventory[2])
	{
		sprites.add(Vec2i(224, 416)).offset = Vec2i(0, character == 0 ? 3 : 4);
	}
}

void Player::onRender(RenderLayer layer,
					  const Vec4f& color)
{
	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
	else if(layer == RL_EFFECT)
	{
		if(censored)
		{
			// render the censor bar
			Renderer& renderer = Renderer::inst();
			renderer.push();
			renderer.translate(8.0f, 8.0f);
			renderer.rotate(10.0f);
			const Vec4f grey(0.15f, 0.15f, 0.15f, 1.0f);
			renderer.rect(Vec2f(-35.0f, -13.0f), Vec2f(35.0f, 13.0f), grey);
			std::vector<Vec2f> frame;
			frame.push_back(Vec2f(-35.0f, -13.0f));
			frame.push_back(Vec2f(35.0f, -13.0f));
			frame.push_back(Vec2f(35.0f, 13.0f));
			frame.push_back(Vec2f(-35.0f, 13.0f));
			renderer.polyline(frame, 1.0f, grey, true);
			renderer.pop();

			Font* p_font = GUI::inst().getFont();
			std::string text = localizeString("$G_CENSORED");
			Vec2i dim;
			p_font->measureText(text, &dim, 0);
			p_font->renderText(text, Vec2i(8, 7) + dim / -2, Vec4f(0.85f, 0.15f, 0.15f, 1.0f));
			renderer.setTexture(level.getSpritesTexture()->ref());
		}
	}
	else if(layer == RL_LIGHT)
	{
		level.renderShine(active ? 1.0f : 0.5f, (active ? 1.0f : 0.5f) + 0.05f * glowJitter);
	}
}

void Player::onUpdate()
{
	Engine& engine = Engine::inst();

	if(touch) touch--;
	if(push) push--;
	if(walk) walk--;
	if(plantBomb) plantBomb--;

	// lay the trace for the enemies
	level.setAITrace(position, 1000);

	if(!inventory[2])
	{
		if(level.getAIFlags(position) & 2)
		{
			// contamination
			contamination++;

			if(active && contamination == 50) updateToxicSound();
		}
	}

	if(contamination >= 500)
	{
		// die
		burst();
	}

	if(active && !level.isInPreview())
	{
		if(!walk)
		{
			Vec2i dir(0, 0);
			bool shift, ctrl;

			if(level.isInMenu())
			{
				shift = engine.isKeyDown(SDLK_LSHIFT) || engine.isKeyDown(SDLK_RSHIFT);
				ctrl = engine.isKeyDown(SDLK_LCTRL) || engine.isKeyDown(SDLK_RCTRL);

				if(engine.wasKeyPressed(SDLK_LEFT)) dir.x = -1;
				else if(engine.wasKeyPressed(SDLK_RIGHT)) dir.x = 1;
				else if(engine.wasKeyPressed(SDLK_UP)) dir.y = -1;
				else if(engine.wasKeyPressed(SDLK_DOWN)) dir.y = 1;

				if(engine.wasKeyReleased(SDLK_LEFT) ||
				   engine.wasKeyReleased(SDLK_RIGHT) ||
				   engine.wasKeyReleased(SDLK_UP) ||
				   engine.wasKeyReleased(SDLK_DOWN))
				{
					touch = 0;
				}
			}
			else
			{
				shift = engine.isActionDown("$A_PLANT_BOMB");
				ctrl = engine.isActionDown("$A_PUT_DOWN_BOMB");

				if(engine.wasActionPressed("$A_LEFT")) dir.x = -1;
				else if(engine.wasActionPressed("$A_RIGHT")) dir.x = 1;
				else if(engine.wasActionPressed("$A_UP")) dir.y = -1;
				else if(engine.wasActionPressed("$A_DOWN")) dir.y = 1;

				if(engine.wasActionReleased("$A_LEFT") ||
				   engine.wasActionReleased("$A_RIGHT") ||
				   engine.wasActionReleased("$A_UP") ||
				   engine.wasActionReleased("$A_DOWN"))
				{
					touch = 0;
				}
			}

			// With a bomb key down a direction says where the bomb goes, and
			// none of them is a turn once that key is up.
			if(shift || ctrl) engine.clearEarlyTurns();

			if(shift)
			{
				if(inventory[0] && !plantBomb && (dir.x || dir.y))
				{
					// plant a bomb
					Object* p_bomb = level.getPresets()->instancePreset("Bomb", position, 0);
					if(p_bomb->move(dir))
					{
						Engine::inst().playSound("bomb_plant.ogg", false, 0.15f, 100);
						p_bomb->setFlags(p_bomb->getFlags() & ~OF_COLLECTABLE);
						inventory[0]--;
					}
					else
					{
						p_bomb->disappear(0.0f);
					}

					plantBomb = 20;
				}
			}
			else if(ctrl)
			{
				if(inventory[0] && !plantBomb && (dir.x || dir.y))
				{
					// put a bomb down unlit
					Object* p_bomb = level.getPresets()->instancePreset("Bomb", position, 0);
					if(p_bomb->move(dir))
					{
						Engine::inst().playSound("bomb_plant.ogg", false, 0.15f, 100);
						inventory[0]--;
						p_bomb->noCollect = 0.25f;
					}
					else
					{
						p_bomb->disappear(0.0f);
					}

					plantBomb = 20;
				}
			}
			else
			{
				walkByKeys(dir);
			}
		}
	}
	else if(!level.isInPreview())
	{
		if(!(level.counter % 20))
		{
			// create the snoring particles
			ParticleSystem* p_particleSystem = level.getParticleSystem();
			ParticleSystem::Particle p;
			p.lifetime = static_cast<ushort>(random(50, 100));
			p.damping = 0.99f;
			p.gravity = 0.0f;
			p.positionOnTexture = Vec2b(64, 32);
			p.sizeOnTexture = Vec2b(16, 16);
			p.position = getDrawnPositionInPixels() + Vec2i(8 + random(-2, 2), random(-6, 0));
			p.velocity = Vec2f(random(-0.25f, 0.25f), -0.6f);
			p.color = Vec4f(random(0.8f, 1.0f), random(0.8f, 1.0f), random(0.8f, 1.0f), 0.8f);
			p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
			p.rotation = random(-0.5f, 0.5f);
			p.deltaRotation = random(-0.01f, 0.01f);
			p.size = random(0.6f, 0.8f);
			p.deltaSize = random(0.005f, 0.02f);
			p_particleSystem->addParticle(p);
		}
	}
}

static Vec2i getDirection(const Action& action)
{
	if(action.name == "$A_LEFT") return Vec2i(-1, 0);
	if(action.name == "$A_RIGHT") return Vec2i(1, 0);
	if(action.name == "$A_UP") return Vec2i(0, -1);
	if(action.name == "$A_DOWN") return Vec2i(0, 1);
	return Vec2i(0, 0);
}

// Walks where the keys lead. dir is the direction that fires in this tick, and
// the one pressed last holds the others back.
//
// Only a key for the next turn is more than that: one pressed while another
// direction is held and its own way is still blocked. The older one then keeps
// walking, and the newer one takes over with the first step that is free, for
// good. The press itself does all a press does, pushes and works a switch, but
// what follows from holding both only ever walks: he is on his way past the
// things beside him, and a block pushed by mistake can cost the level.
void Player::walkByKeys(const Vec2i& dir)
{
	if(slideDir != -1) return;

	Engine& engine = Engine::inst();
	Engine::EarlyTurn turn;
	if(level.isInMenu() || !engine.getEarlyTurn(&turn))
	{
		if(!dir.isZero()) move(dir);
		return;
	}

	const Vec2i newer = getDirection(*turn.p_newer);
	const Vec2i older = getDirection(*turn.p_older);
	if(turn.pressed)
	{
		if(move(newer)) turn.p_newer->waiting = false;
		else if(turn.olderFires && canWalk(older)) move(older);
	}
	// He turns in the older key's step, so that the pace stays the same.
	else if(canWalk(newer))
	{
		if(turn.olderFires && move(newer)) engine.endEarlyTurn(*turn.p_newer);
	}
	else if(canWalk(older))
	{
		if(turn.olderFires) move(older);
	}
	// He stands in a corner: the newer key alone counts, as ever.
	else if(turn.newerFires && move(newer)) turn.p_newer->waiting = false;
}

bool Player::canWalk(const Vec2i& dir)
{
	if(!move(dir, false, true)) return false;
	if(level.isFreeAt(position + dir)) return true;

	// move() says yes to a push as well
	const Object* p_obj = level.getFrontObjectAt(position + dir);
	return p_obj && (p_obj->getFlags() & (OF_COLLECTABLE | OF_ARROWTYPE));
}

bool Player::move(const Vec2i& dir,
				  bool deadlyWeight,
				  bool simulate)
{
	if(!simulate && slideDir != -1 && !slideMove) return false;
	if(dir.isZero()) return true;
	if(!simulate && moved) return false;
	if(!level.isValidPosition(position + dir)) return false;

	if(!simulate) interpolation = 0.3;

	int tileType = 0;
	if(level.isFreeAt(position + dir, &tileType))
	{
		if(simulate) return true;
		position += dir;
		moved = true;
		lastMoveDir = dir;
		level.hashObject(this);
		handleSliding();
		return true;
	}
	else if(tileType != 1 && tileType != 2)
	{
		Object* p_obj = level.getFrontObjectAt(position + dir);
		if(p_obj)
		{
			// Is it another player?
			if(p_obj->getType() == "Player")
			{
				if(!push || deadlyWeight)
				{
					if(simulate) return static_cast<Player*>(p_obj)->move(dir, true, true);

					if(static_cast<Player*>(p_obj)->move(dir, true))
					{
						position += dir;
						moved = true;
						lastMoveDir = dir;
						level.hashObject(this);
						handleSliding();

						if(!deadlyWeight)
						{
							push = 5;
							interpolation = 0.25;
						}

						return true;
					}
				}
			}

			// Can the object be collected?
			if(p_obj->getFlags() & OF_COLLECTABLE)
			{
				// collect the object
				if(simulate) return true;
				position += dir;
				moved = true;
				lastMoveDir = dir;
				level.hashObject(this);
				handleSliding();
				return true;
			}

			// Is it a pushable object?
			if(!push && !(p_obj->getFlags() & OF_FIXED) && !p_obj->isPushedWithDeadlyWeight())
			{
				// Objects affected by gravity or by other objects from above
				// can only be pushed left and right.
				bool pushed = p_obj->isPushedFromAbove();
				if((pushed && !dir.y) || !pushed)
				{
					// try to push the object - and the chain behind it
					if(simulate) return p_obj->move(dir, 10, true);

					if(p_obj->move(dir, 10))
					{
						// It worked.

						Engine::inst().playSound("push.ogg", false, 0.2f);

						lastMoveDir = dir;
						handleSliding();

						if(slideDir < 0)
						{
							position += dir;
							moved = true;
							lastMoveDir = dir;
							level.hashObject(this);
							push = 5;
							interpolation = 0.25;
							return true;
						}
						else slideDir = -2;
					}
				}
			}

			// Is it an arrow-type object?
			if(p_obj->getFlags() & OF_ARROWTYPE)
			{
				if(p_obj->allowMovement(dir))
				{
					// The move is fine.
					if(simulate) return true;
					position += dir;
					moved = true;
					lastMoveDir = dir;
					level.hashObject(this);
					handleSliding();
					return true;
				}
			}

			// Nothing above said yes. Bumping into a switch is what a walk
			// into it does; a question about it does nothing at all.
			if(simulate) return false;

			if(!touch)
			{
				p_obj->onTouchedByPlayer(this);
				touch = 20;
			}
		}
	}

	if(!simulate) slideDir = -1;
	return false;
}

bool Player::changeInEditor(int mod)
{
	if(!mod) activate();
	else
	{
		character++;
		character %= 3;
	}

	return true;
}

void Player::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("character", character);
	p_target->SetAttribute("active", active ? 1 : 0);
}

void Player::saveExtendedAttributes(TiXmlElement* p_target)
{
	Object::saveExtendedAttributes(p_target);

	p_target->SetAttribute("contamination", contamination);
	for(int i = 0; i < 8; i++)
	{
		char attrName[256] = "";
		sprintf(attrName, "inventory%d", i);
		p_target->SetAttribute(attrName, inventory[i]);
	}

	p_target->SetAttribute("walk", walk);
	p_target->SetAttribute("touch", touch);
	p_target->SetAttribute("push", push);
	p_target->SetAttribute("plantBomb", plantBomb);
}

void Player::loadExtendedAttributes(TiXmlElement* p_element)
{
	Object::loadExtendedAttributes(p_element);

	p_element->Attribute("contamination", &contamination);
	for(int i = 0; i < 8; i++)
	{
		char attrName[256] = "";
		sprintf(attrName, "inventory%d", i);
		int inv = 0;
		p_element->Attribute(attrName, &inv);
		inventory[i] = inv;
	}

	p_element->Attribute("walk", &walk);
	p_element->Attribute("touch", &touch);
	p_element->Attribute("push", &push);
	p_element->Attribute("plantBomb", &plantBomb);

	// As any level may carry these, held to what onUpdate() and move() set
	// them to: a negative wait never counts down to 0 and would lock the
	// player out for good.
	walk = clamp(walk, 0, 40);
	plantBomb = clamp(plantBomb, 0, 40);
	touch = clamp(touch, 0, 20);
	push = clamp(push, 0, 5);

	updateToxicSound();
	updateMaskSound();
}

std::string Player::getToolTip() const
{
	switch(character % 3)
	{
	case 0: return "$TT_PLAYER1";
	case 1: return "$TT_PLAYER2";
	case 2: return "$TT_PLAYER3";
	}

	return toolTip;
}

bool Player::isActive() const
{
	return active;
}

void Player::activate()
{
	if(active) return;

	// deactivate every player
	const std::vector<Object*>& objects = level.getObjects();
	for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
	{
		if((*i)->getType() == "Player")
		{
			Player* p_player = static_cast<Player*>(*i);
			p_player->deactivate();
		}
	}

	// activate myself
	active = true;
	level.p_activePlayer = this;

	if(!level.isInEditor() && level.counter)
	{
		// Sound
		char soundName[256];
		sprintf(soundName, "character%d.ogg", character + 1);
		Engine::inst().playSound(soundName, false, 0.15f, 100);

		// Stars
		ParticleSystem* p_particleSystem = level.getParticleSystem();
		ParticleSystem::Particle p;
		for(int i = 0; i < 50; i++)
		{
			p.lifetime = static_cast<ushort>(random(20, 50));
			p.damping = 0.85f;
			p.gravity = 0.0f;
			p.positionOnTexture = Vec2b(0, 32);
			p.sizeOnTexture = Vec2b(16, 16);
			p.position = getDrawnPositionInPixels() + Vec2i(8, 8);
			const float r = random(0.0f, 6.283f);
			p.velocity = random(2.0f, 3.0f) * Vec2f(sinf(r), cosf(r));
			p.color = Vec4f(random(0.75f, 1.0f), random(0.75f, 1.0f), random(0.75f, 1.0f), random(0.6f, 0.9f));
			p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
			p.rotation = random(0.0f, 10.0f);
			p.deltaRotation = random(-0.1f, 0.1f);
			p.size = random(0.25f, 0.5f);
			p.deltaSize = random(0.0f, 0.01f);
			p_particleSystem->addParticle(p);
		}

		updateToxicSound();
		updateMaskSound();
	}
}

void Player::deactivate()
{
	if(!active) return;

	active = false;
	level.p_activePlayer = 0;
}

uint Player::getInventory(uint index)
{
	if(index >= 8) return 0;
	else return inventory[index];
}

bool Player::addInventory(uint index,
						  int add)
{
	if(index >= 8) return false;

	if(index == 1)
	{
		// Diamond!
		level.setNumDiamondsCollected(level.getNumDiamondsCollected() + 1);
		level.flashHudIcon(1);
		return true;
	}
	else if(index == 2)
	{
		if(inventory[index])
		{
			// Only a single mask can be carried.
			return false;
		}
	}
	else if(index == 3)
	{
		// Syringe. The value may go below zero, and that is not an oversight:
		// a player who collects syringes beforehand lasts longer in the gas
		// afterwards. Everything that reads contamination therefore has to
		// cope with a negative number - see gs_game.cpp.
		contamination -= 600;
		updateToxicSound();
		return true;
	}

	inventory[index] += add;

	// Only on collecting, not on putting down: a planted bomb goes out
	// through inventory[0]-- and never comes past here at all.
	if(index == 0 && add > 0) level.flashHudIcon(0);

	if(index == 2) updateMaskSound();

	return true;
}

int Player::getContamination() const
{
	return contamination;
}

uint Player::getNumInstances()
{
	return numInstances;
}

const std::list<Player*>& Player::getInstances()
{
	return instances;
}

void Player::updateToxicSound()
{
	if(!p_toxicSoundInst) return;
	if(level.getActivePlayer() != this) return;

	if(contamination >= 50)
	{
		p_toxicSoundInst->resume();
		p_toxicSoundInst->slideVolume(1.0f, 0.05f);
		p_toxicSoundInst->slidePitch(1.0f, 0.05f);
	}
	else
	{
		p_toxicSoundInst->slideVolume(-1.0f, 0.1f);
		p_toxicSoundInst->slidePitch(1.0f, 0.1f);
	}
}

void Player::updateMaskSound()
{
	if(!p_maskSoundInst) return;
	if(level.getActivePlayer() != this) return;

	if(inventory[2])
	{
		p_maskSoundInst->resume();
		p_maskSoundInst->slideVolume(1.0f, 0.2f);
		p_maskSoundInst->slidePitch(1.0f, 0.2f);
	}
	else
	{
		p_maskSoundInst->slideVolume(-1.0f, 0.2f);
		p_maskSoundInst->slidePitch(1.0f, 0.2f);
	}
}