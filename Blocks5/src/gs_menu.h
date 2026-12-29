#ifndef _GS_MENU_H
#define _GS_MENU_H

/*** Class for the menu ***/

#include "gamestate.h"
#include "engine.h"
#include "level.h"

class GUI_Element;
class Texture;
class Options;
class Help;
class WhatsNew;

class GS_Menu : public GameState
{
public:
	GS_Menu();
	~GS_Menu();

	void onRender();
	void onUpdate();
	void onEnter(const ParameterBlock& context);
	void onLeave(const ParameterBlock& context);
	void onGetFocus();
	void onLoseFocus();

	void handleClick(GUI_Element* p_element);

	// The easter egg: a click on the logo puts a lit bomb there, and from then
	// on one can be put into the title level too, which is needed, since the
	// first one brings on an invasion of enemies. The position is the screen's.
	bool canPlaceBomb(const Vec2i& position) const;
	void placeBomb(const Vec2i& position);

private:
	// The invasion: a countdown once the first bomb on the logo has gone off,
	// and then devils and insects, teleported in from behind the menu's buttons
	// for as long as there is a player left in the title level.
	void updateInvasion();
	void renderCountdown();
	bool findLandingPlace(const std::vector<Object*>& players, Vec2i* p_cell) const;

	// Brings up the next of the announcements below.
	void announce();

#ifndef __EMSCRIPTEN__
	// The version at the top left, and under it what the update check is
	// doing, written every tick from UpdateCheck's state. Also a button: a
	// click asks, or with a new version out opens the page to get it from.
	// Only where a check can run; elsewhere the label Menu.Version stands in
	// its place.
	void updateVersionButton();

	// The switch a version before 1.2.0 kept in the user directory, as
	// .update_checker, and the message to a player who had it on.
	void readOldUpdateCheckSwitch();
	void showUpdateCheckNotice();
#endif

	// The Manager: import, export, delete. The browser's file dialog answers
	// asynchronously, the Windows one is modal - pollImport() hides the
	// difference.
	void pollImport();

	// The import once the player has agreed to it, and the other answer to
	// the same question: take an imported progress into the one already there
	// instead of over it.
	void completeImport(int kind, const std::string& path, const std::string& untrustedName);
	void mergeImport(const std::string& path);

	// offerMerge shows the third button, which only an imported progress
	// database offers.
	void askConfirmation(const std::string& text, const std::string& yesTitle,
						 const std::string& noTitle, bool offerMerge);
	void closeConfirmation();
	void pollExport();
	void openManager();
	void refreshManagerList();
	void updateManagerButtons();
	int currentManagerKind() const;
	void setManagerKind(int kind);

	Engine& engine;
	Texture* p_clouds;
	Texture* p_background;
	Level* p_titleLevel;
	TiXmlDocument titleLevelXML;
	bool levelSaved;

	// Both start over with the title level.
	bool bombsUnlocked;	// by the first click on the logo
	int invasionTicks;	// since then, or -1 with no invasion under way
	int nextEnemyTicks;	// until the next enemy is sent
	Options* p_options;
	Help* p_help;
	WhatsNew* p_whatsNew;
	uint time;

	// What the menu brings up by itself, in this order, each once the one
	// before has been closed.
	enum Announcement
	{
		ANNOUNCE_WHATS_NEW = 0,
		ANNOUNCE_CRT,
		ANNOUNCE_UPDATE_CHECK,
		ANNOUNCE_NOTHING
	};
	int nextAnnouncement;

	// Whether this machine can check at all - under Linux only with curl or
	// wget installed, in the browser never. Asked on entering the menu, since
	// it asks the shell.
	bool updateCheckPossible;

	// That message is still to be shown.
	bool updateCheckNotice;

	// The export waits one round, as the import does: under Windows the file
	// dialog starts a second message loop, which must not begin in the middle
	// of GUI_Button::onMouseUp.
	int pendingExportKind;
	std::string pendingExportName;
	bool pendingExport;

	// What the confirmation window is asking; Yes means something different
	// for each question.
	enum ConfirmMode
	{
		CONFIRM_NONE = 0,
		CONFIRM_DELETE,
		CONFIRM_OVERWRITE
	};
	int confirmMode;

	// CONFIRM_DELETE: what is to be deleted, recorded on the click on Delete.
	int pendingDeleteKind;
	std::string pendingDeleteName;

	// CONFIRM_OVERWRITE: the import, held back until the question is
	// answered. Transfer::finishImport() waits with it, since in the browser
	// it deletes the staging file the bytes lie in.
	int pendingImportKind;
	std::string pendingImportPath;
	std::string pendingImportName;
	std::unordered_map<uint, std::list<uint> > keyData;
};

#endif