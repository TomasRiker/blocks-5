#ifndef _CF_STAR_H
#define _CF_STAR_H

#include "crossfade.h"

/*** Star wipe ***/

class CF_Star : public Crossfade
{
public:
	CF_Star();
	~CF_Star();

	void render(float t, uint oldImageID, uint newImageID);

private:
	enum { POINTS = 5 };

	void starOutline(Vec2f* p_v);
	void renderStar(const Vec4f& color);
};

#endif