#ifndef _TELEPORTSPIRAL_H
#define _TELEPORTSPIRAL_H

/*** The spiral a teleported object is drawn as ***/

class Sprites;
class Texture;

// The object is stretched, wound into a turning spiral and rises off its cell.
// On the other cell it comes down and unwinds. All of it follows from one
// number, so the arrival is the departure run backwards. Coordinates are the
// object's own: pixels from its cell's corner, y down.
class TeleportSpiral
{
public:
	// As Object counts it: 0 to 1 while leaving, -1 to 0 while arriving.
	explicit TeleportSpiral(float teleporting);

	// What Engine::renderSprites() does for an object that stands still.
	void renderSprites(const Sprites& sprites, const Vec4f& color) const;

	// The beam of light the spiral winds round, which stands on both cells
	// from the start to the end. corner is the cell's.
	void renderBeam(const Vec2f& corner, float alpha) const;

	// What that beam adds to the light field of the night vision
	void renderBeamLight(const Vec2f& corner, float intensity) const;

	// How much of its own light the object still gives there, 0 to 1
	float getShine() const;

	// On the way back from a target that was taken: what is left of the beam
	// there, and how bright the place is, both 1 to 0
	float getFailedBeam() const;
	float getFailedShine() const;

	// The sparkles circling the spiral: the ones behind it or the ones in
	// front, for the caller to draw the object in between.
	void renderSparkles(Texture* p_particles, float alpha, bool front) const;

private:
	Vec2f getPoint(float across, float along, float* p_facingOut, float* p_depthOut) const;
	float getAlpha(float height) const;
	void getBeam(float* p_widthOut, float* p_lightOut) const;

	float gone;		// 0 on its cell, 1 out of sight
	float way;		// 1 up, -1 down
	float wound;	// 0 flat, 1 a full spiral
	float length;	// from the lower end to the upper, in pixels
	float lift;		// of the lower end over the cell's bottom, in pixels
};

#endif
