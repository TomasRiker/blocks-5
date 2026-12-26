#ifndef _DISTORTION_H
#define _DISTORTION_H

// Bends the level's picture: a copy of the frame is drawn back through one grid
// to which every effect of a frame adds its share, so however many there are,
// they cost one copy and one draw, and only of the cells that bend.
//
// A frame calls begin(), then the add...() of what is going on, then render(),
// all under the level's transform, once everything to be bent has been drawn.
class Distortion : public Singleton<Distortion>
{
	friend class Singleton<Distortion>;

public:
	// offset is the camera shake. time is the level's clock and extraMs how far
	// the frame stands past it, both in milliseconds.
	void begin(const Vec2i& offset, uint time, float extraMs);

	// A ring that pushes what is under it outwards by up to strength, and
	// reaches as far as width to either side of radius, all in pixels.
	void addRing(const Vec2f& center, float radius, float strength, float width);

	// The hot air over a cell of lava or fire, which flickers: on the cell itself,
	// and less and less for two cells above it and half a cell to its other
	// sides. amount says how hot it is, from 0 to 1.
	void addHeat(const Vec2i& cell, float amount);

	// The sway of the toxic gas. It lies half transparent over the picture and
	// changes its colours as well, more so the higher amount is.
	void addHaze(float amount);

	void render();

private:
	Distortion();
	~Distortion();

	enum { CELL = 8, COLUMNS = 640 / CELL, ROWS = 400 / CELL };

	Vec2f getPosition(int x, int y) const;
	Vec2f clampShift(const Vec2f& position, const Vec2f& shift) const;
	void moveCorners();
	void unfold();
	void addCells(bool ofHaze);
	ushort addCorner(int x, int y, bool ofHaze);

	// The grid's corners: how far from its place each reads, for the rings the
	// sum of their pushes with its weight, and how hot it is there, from 0 to 1.
	// All zero until something bends.
	Vec2f shift[COLUMNS + 1][ROWS + 1];
	Vec2f push[COLUMNS + 1][ROWS + 1];
	float weight[COLUMNS + 1][ROWS + 1];
	float heat[COLUMNS + 1][ROWS + 1];
	bool bent;
	int numRings;

	// What the haze does to the same corners: where in its sway each one is, how
	// far that moves it, and its colour
	float hazePhase[COLUMNS + 1][ROWS + 1];
	Vec2f hazeShift[COLUMNS + 1][ROWS + 1];
	Vec4f hazeColor[COLUMNS + 1][ROWS + 1];
	float hazeAmount;

	uint time;
	float extraMs;
	Vec2f lower;	// the part of the field that is on the screen
	Vec2f upper;
	std::vector<Vertex> vertices;
	std::vector<ushort> corners;	// which of them each cell has, four a cell
	ScreenRegion region;	// what they read of the frame
};

#endif
