#ifndef _EXIT_H
#define _EXIT_H

#include "object.h"

/*** Class for the exit ***/

class Exit : public Object
{
public:
	Exit(Level& level, const Vec2i& position);
	~Exit();

	void onRemove();
	void onRender(RenderLayer layer, const Vec4f& color);
	void updateSprites();
	void onUpdate();

	// Opens it: from now on it is there and leads out, whatever the picture
	// still shows. A line of light shoots up and widens into the exit, which
	// goes on shining for a moment. All of that follows from getAge().
	void appear();

private:
	// How long ago it appeared, in ticks
	float getAge() const;
	float getGlare() const;
	void renderExit(const Vec4f& color);
	void renderLight() const;

	int appearedAt;		// by the level's counter
};

#endif
