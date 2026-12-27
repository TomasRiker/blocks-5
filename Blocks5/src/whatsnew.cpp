#include "pch.h"
#include "whatsnew.h"
#include "engine.h"
#include "fatalerror.h"
#include "filesystem.h"
#include "gui_all.h"
#include "versionnumber.h"

namespace
{
	// Holds the version played before an update, until the player has seen
	// what is new.
	std::string notePath()
	{
		return FileSystem::inst().getAppHomeDirectory() + ".updated_from";
	}

	// The changelog in the game's language as the dialog shows it, the newest
	// version first and none that is not newer than the one given. The file is
	// written for people, and its form is what Tools/verify.py holds it to:
	//
	//   Version 1.2.0
	//   -------------
	//   - A point, which may
	//     take several lines:
	//       - A point under it
	//
	// Whatever stands in front of the first version is not shown. The version
	// at the top is the one running, so a file without any is damaged.
	std::vector<GUI_ScrollText::Paragraph> readChangelog(long since)
	{
		static const std::string versionTag("Version ");

		FileSystem& fs = FileSystem::inst();
		const std::string filename(Engine::inst().getLanguage() == "de" ? "changelog-de.txt" : "changelog-en.txt");
		std::istringstream file(fs.readTextFromFile(fs.getGameDirectory() + filename));

		std::vector<GUI_ScrollText::Paragraph> paragraphs;
		bool anyVersion = false;
		bool wanted = false;
		std::string line;
		while(std::getline(file, line))
		{
			if(!line.empty() && line[line.length() - 1] == '\r') line.erase(line.length() - 1);

			if(line.compare(0, versionTag.length(), versionTag) == 0)
			{
				const long version = parseVersion(line.substr(versionTag.length()));
				if(version >= 0)
				{
					anyVersion = true;
					wanted = version > since;
					if(wanted) paragraphs.push_back(GUI_ScrollText::Paragraph(line, 0));
					// The rule under it.
					std::getline(file, line);
					continue;
				}
			}

			const size_t indent = line.find_first_not_of(' ');
			if(!wanted || indent == std::string::npos) continue;
			if(line.compare(indent, 2, "- ") == 0)
			{
				paragraphs.push_back(GUI_ScrollText::Paragraph(line.substr(indent + 2), indent == 0 ? 1 : 2));
			}
			else paragraphs.back().text += " " + line.substr(indent);
		}

		if(!anyVersion) missingFileError(filename);
		return paragraphs;
	}
}

WhatsNew::WhatsNew(GUI_Element* p_parent) : GUI_Element("WhatsNewPane", p_parent, Vec2i(0, 0), Vec2i(640, 480))
{
	load("whatsnew.xml");
	hide();

	static_cast<GUI_Button*>(getChild("WhatsNew.OK"))->connectClicked(this, &WhatsNew::handleClick);

	p_focusWhenClosed = 0;
}

WhatsNew::~WhatsNew()
{
}

void WhatsNew::showAll(GUI_Element* p_focusWhenClosed)
{
	this->p_focusWhenClosed = p_focusWhenClosed;
	show(-1);
}

bool WhatsNew::showAfterUpdate(GUI_Element* p_focusWhenClosed)
{
	FileSystem& fs = FileSystem::inst();
	if(!fs.fileExists(notePath())) return false;

	this->p_focusWhenClosed = p_focusWhenClosed;
	if(show(parseVersion(fs.readStringFromFile(notePath())))) return true;

	fs.deleteFile(notePath());
	return false;
}

void WhatsNew::rememberUpdate(const std::string& versionBefore,
							  bool replace)
{
	FileSystem& fs = FileSystem::inst();
	if(replace || !fs.fileExists(notePath())) fs.writeStringToFile(versionBefore, notePath());
}

bool WhatsNew::show(long since)
{
	const std::vector<GUI_ScrollText::Paragraph> paragraphs(readChangelog(since));
	if(paragraphs.empty()) return false;

	GUI_ScrollText* p_text = static_cast<GUI_ScrollText*>(getChild("WhatsNew.Text"));
	p_text->setParagraphs(paragraphs);

	// The text and not the window, for the keys that scroll.
	p_text->focus();
	return true;
}

void WhatsNew::onKeyEvent(const SDL_KeyboardEvent& event)
{
	const SDLKey key = event.keysym.sym;
	if(event.type == SDL_KEYDOWN && isVisible() && !GUI::inst().isKeyRepeat() &&
	   (key == SDLK_ESCAPE || key == SDLK_RETURN || key == SDLK_KP_ENTER))
	{
		Engine::inst().consumeKeyPress(key);
		handleClick(getChild("WhatsNew.OK"));
		return;
	}

	GUI_Element::onKeyEvent(event);
}

void WhatsNew::handleClick(GUI_Element* p_element)
{
	if(!isVisible() || p_element->getName() != "OK") return;

	// Seen now. Opened from the help, there is no note to delete.
	FileSystem& fs = FileSystem::inst();
	if(fs.fileExists(notePath())) fs.deleteFile(notePath());

	hide();
	if(p_focusWhenClosed) p_focusWhenClosed->focus();
}
