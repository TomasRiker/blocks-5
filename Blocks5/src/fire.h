#ifndef _FIRE_H
#define _FIRE_H

#include "object.h"

/*** Class for fire ***/

class Fire : public Object
{
public:
	Fire(Level& level, const Vec2i& position);
	~Fire();

	void onRender(RenderLayer layer, const Vec4f& color);
	void updateSprites();
	void onUpdate();

private:
	void goOut();

	int anim;
	int emberFade;	// counts down while the embers fade out
	int burnTicks;	// counts down while something burns up in it
	ushort particleId;	// what its particles carry in Particle::id
};

#endif