#ifndef _GUI_WINDOW_H
#define _GUI_WINDOW_H

/*** Class for a window ***/

#include "gui_element.h"

class GUI_Window : public GUI_Element
{
public:
	DECL_CTOR(GUI_Window);
	~GUI_Window();

	void onRender();
	bool getClipRect(Vec2i* p_position, Vec2i* p_size) const;
	void onMouseDown(const Vec2i& position, int buttons);
	void onMouseUp(const Vec2i& position, int buttons);
	void onMouseLeave(int buttons);
	void onMouseMove(const Vec2i& position, const Vec2i& movement, int buttons);
	INLINE_GETTYPE("GUI_Window");
	bool containsPoint(const Vec2i& position);
	bool isClickTarget(const Vec2i& position);

	void readAttributes(TiXmlElement* p_element);

	INLINE_GETTER(std::string, getTitle, title);
	INLINE_SETTER(std::string, setTitle, title);

private:
	int getTitleBarTop() const; // in the window's own coordinates

	std::string title;
	bool moving;
	Vec2i grabPoint; // where the title bar was pressed, in the window's own coordinates
	GUI_Element* p_oldFocusElement;
};

#endif