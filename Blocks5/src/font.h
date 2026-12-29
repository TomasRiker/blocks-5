#ifndef _FONT_H
#define _FONT_H

/*** Class for a font ***/

#include "resource.h"
// For QuadVertex, which a laid-out string is made of.
#include "renderer.h"

class Texture;

// A space of half a space's width, and a space in every other respect. It
// stands between keycaps that belong together (the two keys of an action, or
// of a chord), where a full space would push them apart, since each keycap
// already carries its frame's padding. A byte and not an element like <k>,
// because adjustText() breaks a line at a character, the last it passed that
// it may break at. The middle dot, because it can be typed into
// languages.txt, where the chords are written out, as the pilcrow is for a
// line break.
const unsigned char HALF_SPACE = '\xB7';

class Font : public Resource<Font>
{
	friend class Manager<Font>;

public:
	struct Options
	{
		int tabSize;
		int charSpacing;
		float lineSpacing;
		float charScaling;
		int shadows;
		// The slant: how far a glyph's top is drawn right of its foot, in
		// pixels of a 25-row glyph cell, font.xml's. Every other font leans
		// by the same angle (leanFor). Only <h> in a font in ink has one:
		// letters this small lose their shape in it.
		int italic;
	};

	void reload();
	void cleanUp();

	// cache=false for a string whose layout will not be asked for again.
	void renderText(const std::string& text, const Vec2i& position, const Vec4f& color,
					bool cache = true);
	// Three times as large, without a shadow, each line centred on x and the
	// last one ending at bottom. Only the letters scale (cache=false for that).
	void renderHeadline(const std::string& text, float x, float bottom, float lineSpacing,
						float scaling, const Vec4f& color, bool cache = true);
	// p_outCharPositions gets one position per byte of the text and one
	// behind it, always text.length() + 1 of them.
	void measureText(const std::string& text, Vec2i* p_outDimensions, std::vector<Vec2i>* p_outCharPositions, const Vec2i& offset = Vec2i(0, 0));

	// renderText() neither clips nor wraps of its own accord, so text written
	// to a fixed place goes through one of these first: fitText() ends it in
	// three dots, adjustText() breaks it into lines.
	std::string fitText(const std::string& text, int maxWidth);
	std::string adjustText(const std::string& text, int maxWidth);

	int getLineHeight() const;

	// A heading's, <h>...</h>, multiplied by the colour its text is drawn in.
	static const Vec4f HEADING_COLOR;

	// The ink a font of handwriting names; false, color untouched, if none.
	bool getInkColor(Vec4f& color) const;

	const Options& getOptions() const;
	void setOptions(const Options& options);
	void pushOptions();
	void popOptions();

	Texture* getTexture();

	// What the two caches have done since the last reset. Counted always: is
	// the cache earning its memory cannot be asked of a build without them.
	struct CacheStats
	{
		uint hits;
		uint misses;
		uint evictions;
		// Calls to measureText(), and how many of them each cache answered
		// without walking the string. The rest are the walks.
		uint measures;
		uint measureHits;
		uint dimHits;
		uint dimEvictions;
		size_t entries;
		size_t quads;
		size_t dimEntries;
		size_t dimBytes;
	};

	static const CacheStats& getCacheStats() { return cacheStats; }
	static void resetCacheStats();

private:
	struct CharacterInfo
	{
		Vec2i position;
		Vec2i size;
	};

	// A laid-out string, ready to draw. The keycap frames are a batch of their
	// own because they carry no texture at all - four thin quads to a frame.
	struct StringCacheEntry
	{
		// A counter and not SDL_GetTicks(), which wraps at 49.7 days and
		// after that makes a cache evict what it has just built, for ever.
		uint lastUsed;
		// What measureText() answers for this string, measured once when the
		// entry is built. Set only on an entry that is kept.
		Vec2i dimensions;
		std::vector<QuadVertex> glyphs;
		std::vector<QuadVertex> headingGlyphs;
		std::vector<Vec2f> keyBoxes;
	};

	// What measureText() answered for a string nothing drew: the runs
	// adjustText() wraps and the candidates fitText() probes. No geometry,
	// which for those would be 64 bytes a character nothing ever draws.
	struct DimCacheEntry
	{
		uint lastUsed;
		Vec2i dimensions;
	};

	Font(const std::string& filename, int options);
	~Font();

	static bool forceReload() { return false; }

	int getCharacterWidth(unsigned char c) const;

	// How many pixels a glyph's top leans right of its foot at this slant
	// (Options::italic) in this font.
	int leanFor(int italic) const;

	int getHeadingItalic() const;

	// The rows a keycap frame occupies inside a glyph cell, as (top, height).
	Vec2i getKeyBoxRows() const;

	const StringCacheEntry& lookUpText(const std::string& text, bool cache);

	// Evict until the budget holds that much more. False where one string
	// wants more than the whole of it and is therefore not cached at all.
	static bool makeRoom(size_t quads);
	static bool makeDimRoom(size_t bytes);
	static size_t dimEntryBytes(const std::string& key);

	void rememberDimensions(const std::string& text, const Vec2i& dimensions);
	void forgetDimensions(const std::string& key);
	void buildText(const std::string& text, StringCacheEntry& entry);
	void drawText(const StringCacheEntry& entry, const Vec4f& color, const Vec4f& headingColor) const;

	// Both caches key on this, and it is a reference into cacheKeyBuffer.
	const std::string& cacheKey(const std::string& text);

	int lineHeight;
	int offset;

	// The rows of a glyph cell a keycap frame runs from and to. lineHeight and
	// offset do not say this: a font may hang its line lower than its ink, and
	// a small font's letters may not fit inside its line at all.
	int capTop;
	int capBottom;

	bool hasInk;
	Vec4f inkColor;

	// The height of the glyph cells, of which the slant leans a fraction.
	int cellHeight;

	CharacterInfo charInfo[256];
	Texture* p_texture;
	Options options;
	std::unordered_map<std::string, StringCacheEntry> stringCache;
	std::unordered_map<std::string, DimCacheEntry> dimCache;
	// Reused rather than returned by value: cacheKey() runs for every string
	// drawn in every frame, and a fresh string would be an allocation each.
	std::string cacheKeyBuffer;
	std::stack<Options> optionsStack;

	// Shared by every font, because what an entry costs is quads and not
	// slots: a keycap is twenty and a wrapped help page is thousands.
	static CacheStats cacheStats;

	// Every font alive, so eviction can take the oldest entry wherever it
	// lives - four fonts with a budget each is not one budget.
	static std::vector<Font*> liveFonts;

	// Ticks once per lookup.
	static uint lruClock;

	// Where a string goes that the caller said not to keep. One per font is
	// enough: renderText() draws from it three times, uninterrupted.
	StringCacheEntry scratchEntry;

	static size_t entryQuads(const StringCacheEntry& entry);
	void dropCache();
};

#endif