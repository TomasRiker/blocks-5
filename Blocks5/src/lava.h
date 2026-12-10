#ifndef _LAVA_H
#define _LAVA_H

#include "object.h"

/*** Class for lava ***/

class Lava : public Object
{
public:
	Lava(Level& level, const Vec2i& position, int dir);
	~Lava();

	void onRender(RenderLayer layer, const Vec4f& color);
	void onUpdate();
	void frameBegin();
	bool changeInEditor(int mod);
	void saveAttributes(TiXmlElement* p_target);

	// The texture the lava draws from, made at skin load out of the 16x16
	// picture at origin in the sprites, which must keep its pixels.
	static Texture* bake(Texture* p_sprites, const Vec2i& origin, uint seed);
	enum { BAKE_SIZE = 128 };

private:
	void getAlpha1(const Vec2i& where, float* p_out);
	void getAlpha2(const Vec2i& where, float* p_out);

	int anim;
	int dir;
};

#endif