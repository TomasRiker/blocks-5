#ifndef _GUI_SCROLLTEXT_H
#define _GUI_SCROLLTEXT_H

/*** Class for a long text to read, with headings and lists, and a scroll bar beside it ***/

#include "gui_element.h"

class GUI_ScrollBar;

class GUI_ScrollText : public GUI_Element, public sigslot::has_slots<>
{
public:
	struct Paragraph
	{
		Paragraph(const std::string& text, int level) : text(text), level(level) {}
		std::string text;
		// 0 for a heading, 1 for a point, 2 for a point under one.
		int level;
	};

	DECL_CTOR(GUI_ScrollText);
	~GUI_ScrollText();

	void onRender();
	void onMouseWheel(int dir);
	void onKeyEvent(const SDL_KeyboardEvent& event);
	INLINE_GETTYPE("GUI_ScrollText");
	bool isClickTarget(const Vec2i&) { return true; }
	// A finger scrolls the text by dragging it; the scroll bar is a child and
	// takes its own presses.
	bool pansAt(const Vec2i&) { return true; }
	bool onPan(const Vec2i& movement);

	// Shows these paragraphs from the top. They are wrapped here, once, so a
	// change of the font or the size after it needs another call.
	void setParagraphs(const std::vector<Paragraph>& paragraphs);
	// What it shows, line by line, for the test dump.
	std::string getText() const;

private:
	// A paragraph wrapped and in its place, from the top of the text.
	struct Block
	{
		std::string text;
		int level;
		int x;
		int y;
		int height;
	};

	void handleScrollBarChanged(GUI_Element* p_element);

	std::vector<Block> blocks;
	int scroll;
	GUI_ScrollBar* p_scrollBar;
};

#endif
