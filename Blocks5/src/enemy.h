#ifndef _ENEMY_H
#define _ENEMY_H

#include "object.h"

/*** Class for enemies ***/

class Enemy : public Object
{
public:
	Enemy(Level& level, const Vec2i& position, int subType, int dir);
	~Enemy();

	void onRender(RenderLayer layer, const Vec4f& color);
	void updateSprites();
	void onUpdate();
	void onCollect(Player* p_player);
	bool changeInEditor(int mod);
	void saveAttributes(TiXmlElement* p_target);
	void saveExtendedAttributes(TiXmlElement* p_target);
	void loadExtendedAttributes(TiXmlElement* p_element);
	std::string getToolTip() const;
	void setInvisibility(int invisibility);

private:
	bool tryToMove(const Vec2i& dir);
	bool canSee(const Vec2i& what);
	void addFlames();

	int subType;
	int dir;
	int anim;
	int moveCounter;
	int thinkCounter;
	int soundCounter;
	int eatCounter;
	int burpCounter;
	float shownDir;
	Vec2i targetPosition;
	int interest;
	int contamination;
	float height;
	float vy;
	int invisibility;
	float blaze;	// how strongly a hunting devil burns, from 0 to 1
	Vec2f flamesAt;	// where it was drawn when it last added flames, in pixels
	int flamesEdge;	// the upper edge of the row that was in, of two the upper one, as in Particle::edge
	int flamesHop;	// how high it hopped then, in the same steps
	ushort particleId;	// what its flames carry in Particle::id
};

#endif