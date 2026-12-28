#ifndef _WHATSNEW_H
#define _WHATSNEW_H

/*** Class for the dialog that shows the changelog ***/

#include "gui_element.h"

class WhatsNew : public GUI_Element, public sigslot::has_slots<>
{
public:
	WhatsNew(GUI_Element* p_parent);
	~WhatsNew();

	// The changes in every version.
	void showAll(GUI_Element* p_focusWhenClosed);

	// After an update, the changes since the version played before it. False
	// where there was none, where the player has seen them, and where nothing
	// in the changelog is newer.
	bool showAfterUpdate(GUI_Element* p_focusWhenClosed);

	// Notes at an update which version was played before it. The note stays
	// until the player has closed the dialog, so a game that ends before that
	// shows it at the next start, and an update after that does not replace it
	// unless it is told to.
	static void rememberUpdate(const std::string& versionBefore, bool replace = false);

	// Escape and Return close the dialog as if OK had been clicked.
	void onKeyEvent(const SDL_KeyboardEvent& event);
	void handleClick(GUI_Element* p_element);

private:
	// Shows what is newer than this version, a number as parseVersion() gives
	// it. False where nothing is.
	bool show(long since);

	GUI_Element* p_focusWhenClosed;
};

#endif
