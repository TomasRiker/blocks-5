#include "pch.h"
#include "distortion.h"
#include "engine.h"

// How much the bend may change per pixel. At 1 the picture would fold over
// itself.
static const float STEEPEST = 0.95f;

// How far the haze moves the picture at most, in pixels, and the hot air over
// lava and fire, sideways and up and down
static const float HAZE_REACH = 6.0f;
static const float HEAT_REACH = 1.2f;
static const float HEAT_REACH_Y = 0.5f;

Distortion::Distortion() : region(ScreenRegion::RC_COPIED)
{
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			shift[x][y] = push[x][y] = hazeShift[x][y] = Vec2f(0.0f, 0.0f);
			weight[x][y] = heat[x][y] = 0.0f;
			hazeColor[x][y] = Vec4f(1.0f);
		}
	}
	bent = false;
	numRings = 0;
	hazeAmount = 0.0f;
	time = 0;
	extraMs = 0.0f;
	lower = upper = Vec2f(0.0f, 0.0f);

	// Smoothed noise. From a generator of its own with a fixed seed, not from
	// random(): this runs in the first frame that needs it, where the shared
	// generator stands wherever the frames before it left it.
	MTRand table(0x70C1);
	float noise[COLUMNS + 5][ROWS + 5];
	for(int x = 0; x < COLUMNS + 5; x++)
	{
		for(int y = 0; y < ROWS + 5; y++) noise[x][y] = static_cast<float>(table.rand(4.0f)) - 2.0f;
	}
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			float sum = 0.0f;
			for(int i = 0; i < 25; i++) sum += noise[x + i % 5][y + i / 5];
			hazePhase[x][y] = sum / 25.0f;
		}
	}
}

Distortion::~Distortion()
{
}

void Distortion::begin(const Vec2i& offset,
					   uint time,
					   float extraMs)
{
	if(bent)
	{
		for(int x = 0; x <= COLUMNS; x++)
		{
			for(int y = 0; y <= ROWS; y++)
			{
				shift[x][y] = push[x][y] = Vec2f(0.0f, 0.0f);
				weight[x][y] = heat[x][y] = 0.0f;
			}
		}
	}
	bent = false;
	numRings = 0;
	hazeAmount = 0.0f;
	this->time = time;
	this->extraMs = extraMs;

	// The part of the field that is on the screen, in the level's own pixels.
	// The camera shake pushes the field past the edges of the screen and
	// uncovers the background on the other side, and neither may be drawn into
	// the picture. Half a pixel in, so that the filter reads nothing beyond.
	lower = Vec2f(max(0.0f, static_cast<float>(-offset.x)) + 0.5f,
				  max(0.0f, static_cast<float>(-offset.y)) + 0.5f);
	upper = Vec2f(min(640.0f, static_cast<float>(640 - offset.x)) - 0.5f,
				  min(400.0f, static_cast<float>(480 - offset.y)) - 0.5f);
}

Vec2f Distortion::getPosition(int x,
							  int y) const
{
	return Vec2f(clamp(static_cast<float>(x * CELL), lower.x, upper.x),
				 clamp(static_cast<float>(y * CELL), lower.y, upper.y));
}

// Half the way to the edge at most: the picture is stretched there rather than
// read from outside.
Vec2f Distortion::clampShift(const Vec2f& position,
							 const Vec2f& shift) const
{
	return Vec2f(clamp(shift.x, 0.5f * (lower.x - position.x), 0.5f * (upper.x - position.x)),
				 clamp(shift.y, 0.5f * (lower.y - position.y), 0.5f * (upper.y - position.y)));
}

void Distortion::addRing(const Vec2f& center,
						 float radius,
						 float strength,
						 float width)
{
	bent = true;
	numRings++;

	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			const Vec2f away = getPosition(x, y) - center;
			const float distance = away.length();
			const float across = (distance - radius) / width;
			if(distance < 0.01f || across <= -1.0f || across >= 1.0f) continue;

			// What is under the ring is pushed outwards, so a corner reads
			// from nearer the center, but never from past it.
			const float bump = (1.0f - across * across) * (1.0f - across * across);
			const float strengthHere = min(strength * bump, 0.5f * distance);
			push[x][y] -= away * (strengthHere * strengthHere / distance);
			weight[x][y] += strengthHere;
		}
	}
}

void Distortion::addHeat(const Vec2i& cell,
						 float amount)
{
	bent = true;

	const int size = 16 / CELL;
	const int x0 = cell.x * size, y0 = cell.y * size;
	for(int y = max(0, y0 - 2 * size); y <= y0 + size; y++)
	{
		const float here = amount * min(1.0f, 1.0f - static_cast<float>(y0 - y) / static_cast<float>(2 * size));
		for(int x = x0; x <= x0 + size; x++) heat[x][y] = max(heat[x][y], here);
	}
}

// What everything together does to each corner
void Distortion::moveCorners()
{
	// The hot air rises in two waves that run through each other. Much shorter
	// ones than these would slip through the grid.
	const float first = clockPhase(time, 0.013f, 0.0f, extraMs);
	const float second = clockPhase(time, 0.008f, 0.0f, extraMs);
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++)
		{
			if(weight[x][y] <= 0.0f && heat[x][y] <= 0.0f) continue;

			// The rings' average, each weighted by its own push: bombs side by
			// side bend the picture as one does, where their sum would tear it
			// to pieces.
			Vec2f total(0.0f, 0.0f);
			if(weight[x][y] > 0.0f) total = push[x][y] / weight[x][y];

			if(heat[x][y] > 0.0f)
			{
				const float fx = static_cast<float>(x * CELL), fy = static_cast<float>(y * CELL);
				const float a = 0.5f * sinf(first + 0.26f * fy + 0.15f * fx);
				const float b = 0.5f * sinf(second + 0.18f * fy - 0.21f * fx);
				total += heat[x][y] * Vec2f(HEAT_REACH * (a + b), HEAT_REACH_Y * (a - b));
			}

			shift[x][y] = clampShift(getPosition(x, y), total);
		}
	}
}

// Rings that run into each other can still push so differently from one corner
// to the next that the picture folds over itself. A triangle keeps its side up
// as long as the shift changes by less than the distance, so the steepest one of
// the grid says how much of the bend is drawn. One bomb alone never gets there.
// The haze is not looked at: it sways a little on top of that, half transparent,
// and a cell of it that folds is nothing to be seen.
void Distortion::unfold()
{
	float steepest = 0.0f;
	for(int x = 0; x < COLUMNS; x++)
	{
		for(int y = 0; y < ROWS; y++)
		{
			const Vec2f size = getPosition(x + 1, y + 1) - getPosition(x, y);
			if(size.x <= 0.0f || size.y <= 0.0f) continue;

			// The two triangles the renderer splits a quad into
			const Vec2f top = (shift[x + 1][y] - shift[x][y]) / size.x;
			const Vec2f right = (shift[x + 1][y + 1] - shift[x + 1][y]) / size.y;
			const Vec2f bottom = (shift[x + 1][y + 1] - shift[x][y + 1]) / size.x;
			const Vec2f left = (shift[x][y + 1] - shift[x][y]) / size.y;
			steepest = max(steepest, max(top.lengthSq() + right.lengthSq(), bottom.lengthSq() + left.lengthSq()));
		}
	}
	steepest = sqrtf(steepest);
	if(steepest <= STEEPEST) return;
	for(int x = 0; x <= COLUMNS; x++)
	{
		for(int y = 0; y <= ROWS; y++) shift[x][y] *= STEEPEST / steepest;
	}
}

void Distortion::addHaze(float amount)
{
	hazeAmount = min(1.0f, amount);

	// How far each colour, the alpha and the sway itself have got
	const float sway = clockPhase(time, 0.001f, 1.25f, extraMs);
	const float red = clockPhase(time, 0.0011f, 1.56f, extraMs);
	const float green = clockPhase(time, 0.00142f, 2.19f, extraMs);
	const float blue = clockPhase(time, 0.00127f, 2.71f, extraMs);
	const float alpha = clockPhase(time, 0.00123f, 1.96f, extraMs);

	// At the edge everything stays as it is.
	for(int x = 1; x < COLUMNS; x++)
	{
		for(int y = 1; y < ROWS; y++)
		{
			const float p = hazePhase[x][y];
			hazeShift[x][y] = HAZE_REACH * hazeAmount * Vec2f(sinf(p + sway), cosf(p + sway));
			hazeColor[x][y] = Vec4f(0.85f + 0.15f * sinf(p + red),
									0.85f + 0.15f * cosf(p + green),
									0.85f + 0.15f * sinf(p + blue),
									hazeAmount * (0.75f + 0.25f * sinf(p + alpha)));
		}
	}
}

// The cells that bend, or the haze over all of them. A corner that several of the
// cells have goes in once.
void Distortion::addCells(bool ofHaze)
{
	const ushort NONE = 0xFFFF;
	ushort numbers[COLUMNS + 1][ROWS + 1];
	std::fill(&numbers[0][0], &numbers[0][0] + (COLUMNS + 1) * (ROWS + 1), NONE);

	for(int x = 0; x < COLUMNS; x++)
	{
		for(int y = 0; y < ROWS; y++)
		{
			const float moved = shift[x][y].lengthSq() + shift[x + 1][y].lengthSq() +
								shift[x][y + 1].lengthSq() + shift[x + 1][y + 1].lengthSq();
			if(!ofHaze && moved <= 0.0f) continue;

			const int cx[4] = {x, x + 1, x + 1, x};
			const int cy[4] = {y, y, y + 1, y + 1};
			for(int k = 0; k < 4; k++)
			{
				ushort& number = numbers[cx[k]][cy[k]];
				if(number == NONE) number = addCorner(cx[k], cy[k], ofHaze);
				corners.push_back(number);
			}
		}
	}
}

ushort Distortion::addCorner(int x,
							 int y,
							 bool ofHaze)
{
	Vertex vertex;
	vertex.position = getPosition(x, y);
	vertex.color = Vec4f(1.0f);
	Vec2f total = shift[x][y];
	if(ofHaze)
	{
		total = clampShift(vertex.position, total + hazeShift[x][y]);
		vertex.color = hazeColor[x][y];
	}

	// The grid shakes with the level, and the copy is of the screen with
	// the shake already in it, so where to read is where the level's
	// transform puts the point.
	vertex.uv = Renderer::inst().transformed(vertex.position + total);
	vertices.push_back(vertex);
	return static_cast<ushort>(vertices.size() - 1);
}

void Distortion::render()
{
	const bool haze = hazeAmount > 0.0f;
	if(!bent && !haze) return;
	if(bent) moveCorners();
	if(numRings) unfold();

	// The cells that bend, and the haze over all of them, out of the same copy
	// and bent with them
	vertices.clear();
	corners.clear();
	if(bent) addCells(false);
	if(haze) addCells(true);
	if(corners.empty()) return;

	// Only what is read of the frame is copied, with everything queued so far,
	// and a pixel more on every side for the filter.
	region.clear();
	for(uint i = 0; i < corners.size(); i += 4)
	{
		Vec2f from = vertices[corners[i]].uv, to = from;
		for(uint k = i + 1; k < i + 4; k++)
		{
			const Vec2f& uv = vertices[corners[k]].uv;
			from = Vec2f(min(from.x, uv.x), min(from.y, uv.y));
			to = Vec2f(max(to.x, uv.x), max(to.y, uv.y));
		}
		region.add(from - Vec2f(1.0f, 1.0f), to + Vec2f(1.0f, 1.0f));
	}
	Engine& engine = Engine::inst();
	const TextureRef copy = engine.borrowFrameCopy(region.getRects());
	if(!copy.id) return;
	Renderer::inst().mesh(RenderState(copy, BM_NORMAL), vertices, corners);
	engine.releaseOffscreenTexture(copy.id);
}
