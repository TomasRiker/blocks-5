#ifndef _CANNON_H
#define _CANNON_H

#include "object.h"

/*** Class for a cannon ***/

class Cannon : public Object
{
public:
	Cannon(Level& level, const Vec2i& position, uint color, int dir);
	~Cannon();

	void onRender(RenderLayer layer, const Vec4f& color);
	void updateSprites();
	void onUpdate();
	bool changeInEditor(int mod);
	void saveAttributes(TiXmlElement* p_target);
	void saveExtendedAttributes(TiXmlElement* p_target);
	void loadExtendedAttributes(TiXmlElement* p_element);

	uint getColor() const;
	bool fire();
	void rotate();

private:
	uint color;
	int dir;
	// In double, because fire() waits for the barrel: after 30 ticks a quarter
	// turn stands exactly on the limit fire() allows, so the rounding decides
	// whether the cannon is ready then or a tick later. In float five of the
	// eight quarter turns take a tick more than in double, which is what levels
	// are timed for.
	double shownDir;
	float aimAt(float fraction) const;
	int reload;
};

#endif