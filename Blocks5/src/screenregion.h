#ifndef _SCREENREGION_H
#define _SCREENREGION_H

/*** A part of the screen, as a few rectangles instead of all of it ***/

// Filling the whole screen once more is what costs an old graphics chip the
// most, so what covers only some of it is cleared, copied and drawn there alone.
//
// Boxes go in and rectangles come out that cover them all. They never overlap,
// since what is blended through them would show twice there.
class ScreenRegion
{
public:
	struct Rect
	{
		Rect(const Vec2i& from, const Vec2i& to) : from(from), to(to) {}

		int getArea() const { return (to.x - from.x) * (to.y - from.y); }
		bool overlaps(const Rect& other) const;
		void extend(const Rect& other);

		Vec2i from;
		Vec2i to;
	};
	typedef std::vector<Rect> Rects;

	// How many cells too many are taken for one rectangle less: about what one
	// costs, measured on an Intel HD Graphics. A quad is four more corners, while
	// a copy is a call that the driver works on for a while.
	enum RectCost { RC_DRAWN = 4, RC_COPIED = 16 };

	explicit ScreenRegion(RectCost rectCost);

	void clear();

	// A box in the screen's pixels. What is beyond the screen doesn't count.
	void add(const Vec2f& from, const Vec2f& to);

	// The rectangles, in pixels too. They are worked out only if the region has
	// changed since the last time, so one that lives on costs next to nothing.
	const Rects& getRects();

	bool contains(const ScreenRegion& other) const;

private:
	enum { CELL = 16, COLUMNS = 640 / CELL, ROWS = 480 / CELL };

	void findRects();
	void joinRects();

	int rectCost;
	uint64 rows[ROWS];	// a bit for every cell of the grid that is covered
	uint64 solvedRows[ROWS];	// what rects is the solution for
	Rects rects;
};

#endif
