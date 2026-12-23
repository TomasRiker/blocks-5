#ifndef _BOMB_H
#define _BOMB_H

#include "object.h"

class ParticleSystem;

/*** Class for a bomb ***/

class Bomb : public Object
{
public:
	Bomb(Level& level, const Vec2i& position);
	~Bomb();

	void onRender(RenderLayer layer, const Vec4f& color);
	void updateSprites();
	void onUpdate();
	void onCollect(Player* p_player);
	void onExplosion();
	bool reflectLaser(Vec2i& dir, bool lightBarrier);
	bool reflectProjectile(Vec2f& velocity);
	void onFire();
	void saveExtendedAttributes(TiXmlElement* p_target);
	void loadExtendedAttributes(TiXmlElement* p_element);

	// One tick's sparks from a burning fuse, into a system drawn additively.
	// left is how much of the fuse there still is, from 1 down to 0.
	static void addFuseSparks(ParticleSystem* p_glowParticleSystem, const Vec2f& tip, float left);

private:
	int countDown;
	float fuseLight;	// how far a burning bomb's shine has faded in, 0 to 1; only drawn
};

#endif