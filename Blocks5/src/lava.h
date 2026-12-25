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

	// Works out how the directions mix at the corners of all lava in the level.
	static void mixFlows(Level& level);

	// The texture the lava draws from, made at skin load out of the 16x16
	// picture at origin in the sprites, which must keep its pixels.
	static Texture* bake(Texture* p_sprites, const Vec2i& origin, uint seed);
	enum { BAKE_SIZE = 128 };

private:
	// The way the lava flows. A bend or a shear has a second direction, which is
	// returned and mixed into dir by the share at each corner of the cell (top
	// left, top right, bottom right, bottom left). Without one it is dir itself.
	int getSecondDir(float* p_shareOut) const;
	Vec2f getFlow(const Vec2f& where) const;

	void addSteam();

	// Now and then the lava erupts or a few flames flicker over it.
	enum Activity { AC_NONE, AC_ERUPTION, AC_FLAMES };
	bool isOpenLava(const Vec2f& where) const;
	void startActivity(Activity activity);
	void updateActivity();
	void addDrop(float strength);
	void addFlames(float strength);
	void addPatch(float sizeFrom, float sizeTo, float alphaFrom, float alphaTo, int lifetime);
	void addLight(float size, float alpha, int lifetime);

	void getAlpha1(const Vec2i& where, float* p_out);
	void getAlpha2(const Vec2i& where, float* p_out);

	int anim;
	int dir;
	// How much there is of each of the four directions at each corner of the
	// cell, from mixFlows(). Turning the lava in the editor leaves it as it is:
	// there the lava stands still, so all directions show the same picture.
	Vec4f mix[4];
	Activity activity;
	int activityTicks;
	int activityLength;
	Vec2f activitySpot;	// in pixels
	Vec4f hotColor;		// the brightest and the average colour of the skin's lava
	Vec4f bodyColor;
};

#endif