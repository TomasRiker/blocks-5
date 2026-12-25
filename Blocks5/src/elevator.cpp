#include "pch.h"
#include "elevator.h"
#include "rail.h"
#include "soundinstance.h"
#include "engine.h"

// The ticks an elevator waits between two steps.
static const int STEP_WAIT = 15;

uint Elevator::numInstances = 0;
SoundInstance* Elevator::p_soundInst = 0;
bool Elevator::soundChanged = false;

Elevator::Elevator(Level& level,
				   const Vec2i& position,
				   int dir) : Object(level, 300)
{
	renderLayers = RL_MAIN;
	warpTo(position);
	flags = OF_FIXED | OF_ELEVATOR;
	this->dir = wrapIndex(dir, 4);
	this->interpolation = 0.12;
	this->steadyInterval = STEP_WAIT + 1;
	moveCounter = 0;
	newDir = this->dir;
	origDir = this->dir;
	blink = false;

	if(!level.isInEditor())
	{
		numInstances++;

		if(numInstances == 1)
		{
			// This is the first instance. Create the sound instance and pause it.
			Sound* p_sound = Manager<Sound>::inst().request("elevator.ogg");
			p_soundInst = p_sound->createInstance(true);
			p_sound->release();

			if(p_soundInst)
			{
				p_soundInst->setVolume(0.0f);
				p_soundInst->setPitch(0.1f);
				p_soundInst->play(true);
				p_soundInst->pause();
			}
		}
	}
}

Elevator::~Elevator()
{
}

void Elevator::onRemove()
{
	if(!level.isInEditor())
	{
		numInstances--;

		if(!numInstances)
		{
			// The last instance is gone. Stop the sound.
			if(p_soundInst) p_soundInst->stop();
			p_soundInst = 0;
			soundChanged = false;
		}
	}
}

void Elevator::updateSprites()
{
	// elevator
	int frame = level.isInEditor() ? dir : newDir;
	if(blink && (((moveCounter - 1) / 10) % 2)) frame = 4;
	if(!level.isInEditor() && !level.isElectricityOn()) frame = 4;
	sprites.add(Vec2i(frame * 32, 352));
}

void Elevator::onRender(RenderLayer layer,
						const Vec4f& color)
{
	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
}

void Elevator::onUpdate()
{
	soundChanged = false;

	if(!level.isElectricityOn()) return;

	if(moveCounter)
	{
		moveCounter--;
		return;
	}

	moveCounter = STEP_WAIT;
	origDir = dir;
	dir = newDir;
	blink = false;

	Vec2i dirV;
	switch(dir)
	{
	case 0: dirV = Vec2i(0, -1); break;
	case 1: dirV = Vec2i(1, 0); break;
	case 2: dirV = Vec2i(0, 1); break;
	case 3: dirV = Vec2i(-1, 0); break;
	}

	// What kind of rail is here?
	Rail* p_thisRail = level.getRailAt(position);
	if(!p_thisRail) return;

	// What kind of rail is there?
	Rail* p_nextRail = level.getRailAt(position + dirV);

	bool movementAllowed = false;

	// No rail at all?
	if(!p_nextRail)
	{
		// That only works if the current rail is damaged.
		if(p_thisRail->subType == 4) movementAllowed = true;
	}
	else
	{
		int nextSubType = p_nextRail->subType;
		int nextDir = p_nextRail->dir;

		// straight track
		if(nextSubType == 0 && (nextDir % 2) == (dir % 2)) movementAllowed = true;

		// corner
		else if(nextSubType == 1 && (nextDir == dir || nextDir == ((dir + 1) % 4)))
		{
			if(nextDir == dir) newDir = (dir + 1) % 4;
			else newDir = (dir + 3) % 4;
			movementAllowed = true;
		}

		// junction
		else if(nextSubType == 2) movementAllowed = true;

		// T-junction
		else if(nextSubType == 3 && nextDir != (dir + 2) % 4) movementAllowed = true;

		// damaged track
		else if(nextSubType == 4 && (nextDir % 2) == (dir % 2)) movementAllowed = true;

		// turn off left
		else if(nextSubType == 5)
		{
			if((nextDir % 2) == (dir % 2)) movementAllowed = true;
			else if((nextDir + 1) % 4 == dir)
			{
				movementAllowed = true;
				newDir = (nextDir + 2) % 4;
			}
		}

		// turn off right
		else if(nextSubType == 6)
		{
			if((nextDir % 2) == (dir % 2)) movementAllowed = true;
			else if((nextDir + 3) % 4 == dir)
			{
				movementAllowed = true;
				newDir = (nextDir + 2) % 4;
			}
		}
	}

	bool moved = false;
	if(movementAllowed)
	{
		// Is another elevator already there?
		Elevator* p_other = level.getElevatorAt(position + dirV);
		if(!p_other)
		{
			// try to move the elevator
			moved = move(dirV);
		}
		else
		{
			if(p_other->newDir == newDir)
			{
				// move the other elevator first
				p_other->onUpdate();
				p_other->moveCounter++;

				if(p_other->position != position + dirV)
				{
					// try to move the elevator
					moved = move(dirV);
				}
			}
		}
	}

	if(!moved)
	{
		// turn around
		moveCounter = 60;
		newDir = (origDir + 2) % 4;
		blink = true;
	}
}

void Elevator::onElectricitySwitch(bool on)
{
	// Every elevator is told, and the sound is shared: only the first slides it.
	if(soundChanged) return;
	if(!p_soundInst) return;

	// control the sound
	if(on)
	{
		p_soundInst->resume();
		p_soundInst->slideVolume(0.4f, 0.1f);
		p_soundInst->slidePitch(1.0f, 0.1f);
	}
	else
	{
		p_soundInst->slideVolume(-1.0f, 0.05f);
		p_soundInst->slidePitch(0.1f, 0.05f);
	}

	soundChanged = true;
}

bool Elevator::changeInEditor(int mod)
{
	dir++;
	dir %= 4;

	return true;
}

void Elevator::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("dir", dir);
}

void Elevator::saveExtendedAttributes(TiXmlElement* p_target)
{
	Object::saveExtendedAttributes(p_target);

	p_target->SetAttribute("moveCounter", moveCounter);
	p_target->SetAttribute("newDir", newDir);
	p_target->SetAttribute("origDir", origDir);
	p_target->SetAttribute("blink", blink ? 1 : 0);
}

void Elevator::loadExtendedAttributes(TiXmlElement* p_element)
{
	Object::loadExtendedAttributes(p_element);

	p_element->Attribute("moveCounter", &moveCounter);
	p_element->Attribute("newDir", &newDir);
	p_element->Attribute("origDir", &origDir);

	// As any level may carry these: a direction outside 0 to 3 would leave
	// onUpdate()'s step undefined, and a wait below 0 or past the longest
	// one would stop the elevator for good. The longest is 61, not 60: one
	// that turns round inside the update of the elevator behind it gets that
	// update's ++ on top.
	moveCounter = clamp(moveCounter, 0, 61);
	newDir = wrapIndex(newDir, 4);
	origDir = wrapIndex(origDir, 4);

	int blink = 0;
	p_element->Attribute("blink", &blink);
	this->blink = blink ? true : false;
}