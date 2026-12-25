#include "pch.h"
#include "screenregion.h"

bool ScreenRegion::Rect::overlaps(const Rect& other) const
{
	return from.x < other.to.x && other.from.x < to.x && from.y < other.to.y && other.from.y < to.y;
}

void ScreenRegion::Rect::extend(const Rect& other)
{
	from = Vec2i(min(from.x, other.from.x), min(from.y, other.from.y));
	to = Vec2i(max(to.x, other.to.x), max(to.y, other.to.y));
}

ScreenRegion::ScreenRegion(RectCost rectCost) : rectCost(rectCost)
{
	clear();
	memcpy(solvedRows, rows, sizeof(rows));
}

void ScreenRegion::clear()
{
	memset(rows, 0, sizeof(rows));
}

void ScreenRegion::add(const Vec2f& from,
					   const Vec2f& to)
{
	const float cell = static_cast<float>(CELL);
	const int x0 = static_cast<int>(max(from.x, 0.0f) / cell), x1 = static_cast<int>(ceilf(min(to.x, 640.0f) / cell));
	const int y0 = static_cast<int>(max(from.y, 0.0f) / cell), y1 = static_cast<int>(ceilf(min(to.y, 480.0f) / cell));
	if(x0 >= x1) return;

	const uint64 run = ((static_cast<uint64>(1) << (x1 - x0)) - 1) << x0;
	for(int y = y0; y < y1; y++) rows[y] |= run;
}

const ScreenRegion::Rects& ScreenRegion::getRects()
{
	if(memcmp(solvedRows, rows, sizeof(rows)))
	{
		memcpy(solvedRows, rows, sizeof(rows));
		findRects();
		joinRects();
		for(Rects::iterator i = rects.begin(); i != rects.end(); ++i) i->from *= CELL, i->to *= CELL;
	}
	return rects;
}

bool ScreenRegion::contains(const ScreenRegion& other) const
{
	for(int y = 0; y < ROWS; y++) if(other.rows[y] & ~rows[y]) return false;
	return true;
}

// Every run of covered cells in a row, together with the rows below it that have
// the very same one
void ScreenRegion::findRects()
{
	rects.clear();
	for(int y = 0; y < ROWS; y++)
	{
		for(int x = 0; x < COLUMNS; x++)
		{
			if(!(rows[y] >> x & 1)) continue;
			const Vec2i from(x, y);
			while(x < COLUMNS && (rows[y] >> x & 1)) x++;

			Rects::iterator i = rects.begin();
			while(i != rects.end() && !(i->to.y == y && i->from.x == from.x && i->to.x == x)) ++i;
			if(i != rects.end()) i->to.y++;
			else rects.push_back(Rect(from, Vec2i(x, y + 1)));
		}
	}
}

// Two rectangles become one wherever that takes in few enough cells that are in
// neither of them.
void ScreenRegion::joinRects()
{
	for(bool joined = true; joined; )
	{
		joined = false;
		for(uint i = 0; i < rects.size(); i++)
		{
			for(uint j = i + 1; j < rects.size(); j++)
			{
				Rect box = rects[i];
				box.extend(rects[j]);
				if(box.getArea() - rects[i].getArea() - rects[j].getArea() > rectCost) continue;

				// What the box cuts into has to go along with them, or the
				// two would overlap. The box may then reach still others.
				Rects others = rects;
				int numCells = 0, numRects = 0;
				for(uint k = 0; k < others.size(); )
				{
					if(!box.overlaps(others[k])) { k++; continue; }
					box.extend(others[k]);
					numCells += others[k].getArea();
					numRects++;
					others.erase(others.begin() + k);
					k = 0;
				}
				if(box.getArea() - numCells > rectCost * (numRects - 1)) continue;

				others.push_back(box);
				rects.swap(others);
				joined = true;
				j = i;
			}
		}
	}
}
