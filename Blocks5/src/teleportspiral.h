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
	// The two cells, each with a beam of its own
	enum Cell {START, TARGET};

	// As Object counts it: 0 to 1 while leaving, -1 to 0 while arriving.
	// failed says that the target was taken, so that the object comes down at
	// the start again. It counts on the way back only, since Object keeps the
	// flag through its next try.
	explicit TeleportSpiral(float teleporting, bool failed = false);

	// What Engine::renderSprites() does for an object that stands still.
	void renderSprites(const Sprites& sprites, const Vec4f& color) const;

	// The beam of light the spiral winds round. It stands on both cells from
	// the start to the end, except that a target that was taken loses its own
	// on the way back. corner is the cell's.
	void renderBeam(Cell cell, const Vec2f& corner, float alpha) const;

	// What that beam adds to the light field of the night vision
	void renderBeamLight(Cell cell, const Vec2f& corner, float intensity) const;

	// Dust drifting in that beam. It goes up with the object and comes down
	// with it, on whichever cell that is.
	void renderDust(Cell cell, const Vec2f& corner, float alpha) const;

	// The star dust on the floor of the object's own cell, which the beam
	// draws in while the object leaves. There is none while it comes down.
	void renderSwirl(float alpha) const;

	// How much of its own light the object still gives there, 0 to 1
	float getShine() const;

	// How bright the sparks make a target that was taken, 0 for any other
	float getSparkShine() const;

	// The sparkles circling the spiral: the ones behind it or the ones in
	// front, for the caller to draw the object in between.
	void renderSparkles(Texture* p_particles, float alpha, bool front) const;

private:
	Vec2f getPoint(float across, float along, float* p_facingOut, float* p_depthOut) const;
	float getAlpha(float height) const;
	float getDone() const;
	void getBeam(Cell cell, float* p_widthOut, float* p_lightOut) const;

	float gone;		// 0 on its cell, 1 out of sight
	float way;		// 1 up, -1 down
	bool failed;	// on the way down again where it started
	float wound;	// 0 flat, 1 a full spiral
	float length;	// from the lower end to the upper, in pixels
	float lift;		// of the lower end over the cell's bottom, in pixels
};

#endif
