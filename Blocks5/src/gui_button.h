#ifndef _GUI_BUTTON_H
#define _GUI_BUTTON_H

/*** Class for a button ***/

#include "gui_element.h"

class Texture;

class GUI_Button : public GUI_Element
{
public:
	DECL_CTOR(GUI_Button);
	~GUI_Button();

	bool containsPoint(const Vec2i& position);
	void onRender();
	void onUpdate();
	void onMouseDown(const Vec2i& position, int buttons);
	void onMouseUp(const Vec2i& position, int buttons);
	void onMouseEnter(int buttons);
	void onMouseLeave(int buttons);
	INLINE_GETTYPE("GUI_Button");
	bool isClickTarget(const Vec2i&) { return true; }

	void click();

	void readAttributes(TiXmlElement* p_element);

	INLINE_GETTER(std::string, getTitle, title);
	INLINE_SETTER(std::string, setTitle, title);

	// How big onRender() draws the title, every line of it. The test hook
	// reports it, so that a caption grown out of its button fails a test
	// rather than a look.
	Vec2i measureTitle();

	// A pulse over the frame for as long as it is on, for what the player
	// must not miss: the menu's update button with a new version out.
	void setFlashing(bool flashing);
	bool isFlashing() const { return flashing; }

	INLINE_GETTER(std::string, getImageFilename, imageFilename);
	void setImageFilename(const std::string& imageFilename);
	// The name as it stands in the XML. If it is a $ID it can point to a
	// different image depending on the language; onUpdate therefore resolves
	// it afresh.
	void setRawImageFilename(const std::string& rawImageFilename);
	INLINE_GETTER(Vec2i, getPositionOnTexture, positionOnTexture);
	INLINE_SETTER(Vec2i, setPositionOnTexture, positionOnTexture);
	INLINE_GETTER(Vec2i, getClickedPositionOnTexture, clickedPositionOnTexture);
	INLINE_SETTER(Vec2i, setClickedPositionOnTexture, clickedPositionOnTexture);

	INLINE_CONNECTOR(connectClicked, clicked);

private:
	// Every line centred on its own, the block's top at top. Centring the
	// block alone would leave the lines flush left inside it, so a two-line
	// caption whose second line changes would move its first one with it.
	void renderTitle(const std::string& localized, int top, const Vec4f& color);

	std::string title;
	bool pushed;
	bool mouseOver;

	bool flashing;
	// Ticks since the flashing began; the pulse is a function of this alone.
	uint flashTicks;

	int style;

	// <TitleBackdrop />: the caption stands on a soft dark patch, for a
	// button that a busy picture lies behind.
	bool titleBackdrop;

	// How many pixels of the cell all round are only border. A cell in
	// buttons.png is larger than the disc inside it - the rest belongs to
	// the drop shadow and is transparent. Without this inset a button would
	// be clickable where nothing is to be seen, and in the level selection
	// neighbouring buttons would reach into each other's disc.
	int imageInset;

	std::string imageFilename;
	std::string rawImageFilename;
	Vec2i positionOnTexture;
	Vec2i clickedPositionOnTexture;
	// An image smaller than its button, which stands in the middle of it.
	// (0, 0), the default, is one as large as the button.
	Vec2i imageSize;
	Vec4f stdColor;
	Vec4f hoverColor;
	Vec4f currentColor;
	float stdScaling;
	float hoverScaling;
	float currentScaling;
	Texture* p_image;

	sigslot::signal1<GUI_Element*> clicked;
};

#endif