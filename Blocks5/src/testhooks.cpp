#include "pch.h"
#include "testhooks.h"

// testhooks.cpp - the report on the GUI tree that both test paths read, built
// as JSON from Engine and GUI. In the browser it leaves through
// Module["b5_test"] (WebBuild/test_hooks.cpp), natively through a file in
// pollRequests() at the bottom.

#ifdef BLOCKS5_TEST_HOOKS

#include "engine.h"
#include "filesystem.h"
#include "upscaler.h"
#include "gamestate.h"
#include "gs_game.h"
#include "gs_leveleditor.h"
#include "level.h"
#include "gui.h"
#include "gui_element.h"
#include "gui_button.h"
#include "gui_checkbox.h"
#include "gui_editbox.h"
#include "gui_radiobutton.h"
#include "gui_listbox.h"
#include "gui_multilineeditbox.h"
#include "gui_scrollbar.h"
#include "gui_scrolltext.h"
#include "gui_statictext.h"
#include "player.h"
#include "electronics.h"
#include "particlesystem.h"
#include "framestats.h"
#include "font.h"
#include "updatecheck.h"
#include "streamedsound.h"

#include <map>
#include <sstream>

#ifndef __EMSCRIPTEN__
#include <cstdio>
#endif

namespace
{
	void appendEscaped(std::string& out, const std::string& text)
	{
		for(std::string::size_type i = 0; i < text.length(); i++)
		{
			const unsigned char c = static_cast<unsigned char>(text[i]);
			if(c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
			else if(c < 0x20 || c > 0x7E)
			{
				char buffer[8];
				sprintf(buffer, "\\u%04X", static_cast<unsigned int>(c));
				out += buffer;
			}
			else out += static_cast<char>(c);
		}
	}

	void appendInt(std::string& out, int value)
	{
		char buffer[32];
		sprintf(buffer, "%d", value);
		out += buffer;
	}

	// Two decimals: a frame is milliseconds and the interesting differences
	// here are fractions of one.
	void appendFixed(std::string& out, float value)
	{
		char buffer[32];
		sprintf(buffer, "%.2f", value);
		out += buffer;
	}

	// p50, p95 and the maximum of one phase. Three numbers rather than a mean,
	// because what costs a frame or tears the audio lives in the tail.
	void appendPhase(std::string& out, const char* p_key, FrameStats::Phase phase)
	{
		const FrameStats& stats = Engine::inst().getFrameStats();
		out += ",\"";
		out += p_key;
		out += "\":[";
		appendFixed(out, stats.getPercentile(phase, 50)); out += ",";
		appendFixed(out, stats.getPercentile(phase, 95)); out += ",";
		appendFixed(out, stats.getPercentile(phase, 100));
		out += "]";
	}

	void appendPoint(std::string& out, const char* p_key, int x, int y)
	{
		out += "\"";
		out += p_key;
		out += "\":[";
		appendInt(out, x); out += ",";
		appendInt(out, y); out += "]";
	}

	void appendRect(std::string& out, const char* p_key, int x, int y, int w, int h)
	{
		out += "\"";
		out += p_key;
		out += "\":[";
		appendInt(out, x); out += ",";
		appendInt(out, y); out += ",";
		appendInt(out, w); out += ",";
		appendInt(out, h); out += "]";
	}

	// Game coordinate -> window coordinate, through the rectangle
	// presentFrame() draws, in SDL's window coordinates.
	// Engine::getCursorPosition() is the inverse of it: a click on the point
	// it delivers lands on exactly this game coordinate. The CRT filter's
	// curvature is left out, since a test that hits buttons runs without it;
	// "crt" in the JSON says when something warps after all.
	void gameToWindow(const Vec2i& game, int* p_x, int* p_y)
	{
		Engine& engine = Engine::inst();
		const Vec2i screen = engine.getScreenSize();

		int px, py, pw, ph;
		engine.computeWindowPresentRect(px, py, pw, ph);
		if(pw <= 0 || ph <= 0 || screen.x <= 0 || screen.y <= 0)
		{
			*p_x = game.x;
			*p_y = game.y;
			return;
		}

		*p_x = px + static_cast<int>((game.x + 0.5) * pw / screen.x);
		*p_y = py + static_cast<int>((game.y + 0.5) * ph / screen.y);
	}

	void dumpElement(std::string& out, GUI_Element* p_element, bool& first)
	{
		if(!p_element) return;

		const Vec2i position = p_element->getAbsPosition();
		const Vec2i size = p_element->getSize();

		int wx, wy, wx2, wy2;
		gameToWindow(position, &wx, &wy);
		gameToWindow(position + size - Vec2i(1, 1), &wx2, &wy2);

		if(!first) out += ",\n";
		first = false;

		out += "  {\"path\":\"";
		appendEscaped(out, p_element->getFullName());
		out += "\",\"type\":\"";
		appendEscaped(out, p_element->getType());
		out += "\",";
		appendRect(out, "rect", position.x, position.y, size.x, size.y);
		out += ",";
		appendRect(out, "win", wx, wy, wx2 - wx + 1, wy2 - wy + 1);
		out += ",\"visible\":";
		out += p_element->isVisible() ? "true" : "false";
		out += ",\"shown\":";
		out += p_element->isReallyVisible() ? "true" : "false";
		out += ",\"active\":";
		out += p_element->isActive() ? "true" : "false";

		// The tooltip as the player reads it, where there is one.
		if(!p_element->getToolTip().empty())
		{
			out += ",\"toolTip\":\"";
			appendEscaped(out, localizeString(p_element->getToolTip()));
			out += "\"";
		}

		// A static text's laid-out size, so a harness can ask whether it still
		// fits its box, and its words as drawn, since a text the code sets -
		// a question naming a file - says what it is about only there. Both
		// through the element's own font and wrap, the only answer that
		// follows a language switch and a rebound key.
		GUI_StaticText* p_staticText = dynamic_cast<GUI_StaticText*>(p_element);
		if(p_staticText)
		{
			const Vec2i dim = p_staticText->measureDrawnText();
			out += ",";
			appendPoint(out, "text", dim.x, dim.y);
			out += ",\"drawnText\":\"";
			appendEscaped(out, p_staticText->getDrawnText());
			out += "\"";
		}

		// A button's caption as drawn, localized, and how big it is, for the
		// same question; and whether it flashes, which no single picture
		// tells.
		GUI_Button* p_button = dynamic_cast<GUI_Button*>(p_element);
		if(p_button)
		{
			const Vec2i dim = p_button->measureTitle();
			out += ",\"title\":\"";
			appendEscaped(out, localizeString(p_button->getTitle()));
			out += "\",";
			appendPoint(out, "titleSize", dim.x, dim.y);
			out += ",\"flashing\":";
			out += p_button->isFlashing() ? "true" : "false";
		}

		// A toggle's state, a checkbox's or a radio button's.
		GUI_CheckBox* p_checkBox = dynamic_cast<GUI_CheckBox*>(p_element);
		GUI_RadioButton* p_radioButton = dynamic_cast<GUI_RadioButton*>(p_element);
		if(p_checkBox || p_radioButton)
		{
			out += ",\"checked\":";
			out += (p_checkBox ? p_checkBox->isChecked() : p_radioButton->isChecked()) ? "true" : "false";
		}

		// A scroll bar's or a slider's value.
		GUI_ScrollBar* p_scrollBar = dynamic_cast<GUI_ScrollBar*>(p_element);
		if(p_scrollBar)
		{
			out += ",\"scroll\":";
			appendInt(out, p_scrollBar->getScroll());
		}

		// A list's: how far it is scrolled, in pixels, which item is selected
		// (-1 for none) and its text, how often the selection has changed, how
		// many items it holds and how tall one is.
		GUI_ListBox* p_listBox = dynamic_cast<GUI_ListBox*>(p_element);
		if(p_listBox)
		{
			out += ",\"scroll\":";
			appendInt(out, p_listBox->getScroll());
			out += ",\"selection\":";
			appendInt(out, p_listBox->getSelection());
			out += ",\"selectedText\":\"";
			appendEscaped(out, p_listBox->getSelectedItemText());
			out += "\"";
			out += ",\"changes\":";
			appendInt(out, static_cast<int>(p_listBox->getChangeCount()));
			out += ",\"items\":";
			appendInt(out, static_cast<int>(p_listBox->getItems().size()));
			out += ",\"lineHeight\":";
			appendInt(out, p_listBox->getFont()->getLineHeight());
		}

		// An edit box's text.
		GUI_EditBox* p_editBox = dynamic_cast<GUI_EditBox*>(p_element);
		if(p_editBox)
		{
			out += ",\"value\":\"";
			appendEscaped(out, p_editBox->getText());
			out += "\"";
		}

		// A multi-line edit box's: its text, how far it is scrolled, in
		// pixels, where the caret is and what is selected, as character
		// indices, and how tall a line is.
		GUI_MultiLineEditBox* p_textBox = dynamic_cast<GUI_MultiLineEditBox*>(p_element);
		if(p_textBox)
		{
			out += ",\"value\":\"";
			appendEscaped(out, p_textBox->getText());
			out += "\"";
			out += ",";
			appendPoint(out, "scroll", p_textBox->getScroll().x, p_textBox->getScroll().y);
			out += ",\"caret\":";
			appendInt(out, static_cast<int>(p_textBox->getCursor()));
			out += ",";
			appendPoint(out, "selected", static_cast<int>(p_textBox->getSelectionStart()), static_cast<int>(p_textBox->getSelectionEnd()));
			out += ",\"lineHeight\":";
			appendInt(out, p_textBox->getFont()->getLineHeight());
		}

		// A text to scroll through. How far, its scroll bar says.
		GUI_ScrollText* p_scrollText = dynamic_cast<GUI_ScrollText*>(p_element);
		if(p_scrollText)
		{
			out += ",\"value\":\"";
			appendEscaped(out, p_scrollText->getText());
			out += "\"";
		}

		out += "}";

		const std::list<GUI_Element*>& children = p_element->getChildren();
		for(std::list<GUI_Element*>::const_iterator i = children.begin(); i != children.end(); ++i)
		{
			dumpElement(out, *i, first);
		}
	}

	std::string buildDump()
	{
		Engine& engine = Engine::inst();

		const Vec2i screen = engine.getScreenSize();
		const Vec2i display = engine.getDisplaySize();

		// In the browser the export can be called before main() has run.
		// screenSize is then zero, computePresentRect() divides by it, and in
		// wasm the cast of the resulting NaN to int traps, which hangs the page
		// instead of reporting an error.
		if(screen.x <= 0 || screen.y <= 0 || !GUI::inst().getRoot())
		{
			return std::string("{\"state\":\"\",\"elements\":[]}\n");
		}

		// In window coordinates, the top edge counted down: the harnesses
		// map a game point into the window with it.
		int px, py, pw, ph;
		engine.computeWindowPresentRect(px, py, pw, ph);

		GameState* p_state = engine.getGameState();
		GUI_Element* p_focus = GUI::inst().getFocusElement();
		GUI_Element* p_down = GUI::inst().getMouseDownElement();
		const Vec2i cursor(GUI::inst().getCursorPos());

		std::string out("{\n");
		out += "\"state\":\"";
		appendEscaped(out, p_state ? p_state->getName() : "");
		out += "\",\"language\":\"";
		appendEscaped(out, engine.getLanguage());
		out += "\",\"filter\":\"";
		appendEscaped(out, engine.getUpscaler()->getName());
		// Whether anything warps the picture, not whether the CRT filter is on:
		// only then are the window coordinates wrong. The key is named crt
		// because WebBuild/test/harness.js reads it under that name.
		out += "\",\"crt\":";
		out += engine.getUpscaler()->distortsCursor() ? "true" : "false";
		out += ",\"focus\":\"";
		appendEscaped(out, p_focus ? p_focus->getFullName() : "");
		out += "\",\"appActive\":";
		out += engine.isAppActive() ? "true" : "false";
		// Whether the GUI has asked for the touch keyboard and not yet sent it
		// away, on every platform, though only Windows shows one.
		out += ",\"touchKeyboard\":";
		out += GUI::inst().isTouchKeyboardWanted() ? "true" : "false";

		// The short messages standing at the top edge, by their ID or text.
		out += ",\"toasts\":[";
		{
			const std::vector<std::string> toasts = engine.getToastTexts();
			for(size_t i = 0; i < toasts.size(); i++)
			{
				if(i) out += ",";
				out += "\"";
				appendEscaped(out, toasts[i]);
				out += "\"";
			}
		}
		out += "]";

#ifndef __EMSCRIPTEN__
		// The update check's state by number, UpdateCheck::State, so that a
		// test does not have to read it out of a caption in two languages.
		out += ",\"updateCheck\":";
		appendInt(out, static_cast<int>(UpdateCheck::getState()));
#endif

		// Only the game state can be paused. It is recognised by name, the way
		// game states are told apart throughout the tree.
		out += ",\"paused\":";
		out += (p_state && p_state->getName() == "GS_Game"
				&& static_cast<GS_Game*>(p_state)->isPaused()) ? "true" : "false";

		// The level editor's undo and redo depths, which say what a step
		// there saved and which no picture shows; -1 in any other state.
		const GS_LevelEditor* p_editor = (p_state && p_state->getName() == "GS_LevelEditor")
										 ? static_cast<const GS_LevelEditor*>(p_state) : 0;
		out += ",\"undo\":";
		appendInt(out, p_editor ? static_cast<int>(p_editor->getUndoDepth()) : -1);
		out += ",\"redo\":";
		appendInt(out, p_editor ? static_cast<int>(p_editor->getRedoDepth()) : -1);

		// The named actions that are down, and only those. This is the one
		// view of the action layer from outside: it reads the keys held as
		// the input was played out and not keyData, so nothing else shows
		// whether a key reached it.
		out += ",\"actionsDown\":[";
		{
			const std::vector<Action*>& actions = engine.getActionsVector();
			bool firstAction = true;
			for(std::vector<Action*>::const_iterator i = actions.begin(); i != actions.end(); ++i)
			{
				if(!*i || !engine.isActionDown((*i)->name)) continue;
				if(!firstAction) out += ",";
				firstAction = false;
				out += "\"";
				appendEscaped(out, (*i)->name);
				out += "\"";
			}
		}
		out += "]";

		// The most particles one system has had to draw since the last dump,
		// which is what sizes ParticleSystem's vertex buffer. Reading it clears
		// it, so a dump at the start and one at the end of a scene give the
		// peak over exactly that stretch.
		out += ",\"particlePeak\":";
		appendInt(out, static_cast<int>(ParticleSystem::takePeakCount()));

		// time is the engine's logic clock and scene the scene's own
		// (Engine::sceneTick), both in milliseconds. The seeded generator is
		// keyed on scene, so a test that wants a named frame waits for that
		// rather than for an interval.
		out += ",\"time\":";
		appendInt(out, static_cast<int>(engine.getTime()));
		out += ",\"scene\":";
		appendInt(out, static_cast<int>(engine.sceneTick));
		out += ",\"frozen\":";
		out += TestHooks::frozen() ? "true" : "false";

		// How far a running transition has got in milliseconds, or -1 where
		// there is none: the number "freeze fade" stops on, which lets a
		// harness measure a transition's length.
		out += ",\"crossfade\":";
		appendInt(out, engine.getCrossfadeProgressMs());

		// The track playing, or null: its file, whether it is the menu's, its
		// fade and the gain OpenAL has for it, which is the fade times the
		// player's volume for that kind of music. Four decimals, since a
		// fade's steps are a few hundredths. And how far it has been read, in
		// samples.
		const StreamedSound* p_music = engine.getCurrentMusic();
		out += ",\"music\":";
		if(p_music)
		{
			char buffer[64];
			out += "{\"file\":\"";
			appendEscaped(out, p_music->getFilename());
			out += "\",\"menu\":";
			out += p_music->isMenuMusic() ? "true" : "false";
			sprintf(buffer, ",\"volume\":%.4f,\"gain\":%.4f,\"position\":%u}",
					p_music->getVolume(), p_music->getGain(), p_music->tellStream());
			out += buffer;
		}
		else out += "null";

		// What the renderer did since the last resetstats.
		const Renderer::Stats& batch = Renderer::inst().stats();
		out += ",\"batch\":{\"flushes\":";
		appendInt(out, static_cast<int>(batch.flushes));
		out += ",\"draws\":";
		appendInt(out, static_cast<int>(batch.draws));
		out += ",\"quads\":";
		appendInt(out, static_cast<int>(batch.quads));
		// The flushes that drew something, by what asked for them. The names
		// follow Renderer::FlushReason in order.
		static const char* const REASONS[Renderer::FR_COUNT] =
			{"texture", "blend", "scope", "full", "explicit", "frame", "direct"};
		out += ",\"byReason\":{";
		for(int i = 0; i < Renderer::FR_COUNT; i++)
		{
			if(i) out += ",";
			out += "\"";
			out += REASONS[i];
			out += "\":";
			appendInt(out, static_cast<int>(batch.drawsByReason[i]));
		}
		out += "}}";
		// Every draw call render() made, over the frames it made them in: the
		// number a renderer change is measured by. calls comes from the
		// wrappers at the foot of this file; in the browser, where the harness
		// counts on the WebGL context, and in a Visual C++ build, whose linker
		// cannot wrap, it is left out rather than reported as a zero that
		// would read as frames drawing nothing.
		out += ",\"draws\":{\"frames\":";
		appendInt(out, static_cast<int>(engine.renderedFrames));
#if !defined(__EMSCRIPTEN__) && !defined(_MSC_VER)
		out += ",\"calls\":";
		appendInt(out, static_cast<int>(engine.renderDraws));
#endif
		out += "}";

		// What the font caches did over the same frames. The four sizes
		// (entries, quads, dimEntries, dimBytes) are what the caches hold now,
		// not counts since the reset; quads is the unit the budget is spent
		// in, 64 bytes of glyph geometry per character. Of the measures (calls
		// to measureText()), measureHits were answered by a laid-out string
		// and dimHits by the dimensions cache; the rest walked the string.
		const Font::CacheStats& fc = Font::getCacheStats();
		out += ",\"fontcache\":{\"hits\":";
		appendInt(out, static_cast<int>(fc.hits));
		out += ",\"misses\":";
		appendInt(out, static_cast<int>(fc.misses));
		out += ",\"evictions\":";
		appendInt(out, static_cast<int>(fc.evictions));
		out += ",\"measures\":";
		appendInt(out, static_cast<int>(fc.measures));
		out += ",\"measureHits\":";
		appendInt(out, static_cast<int>(fc.measureHits));
		out += ",\"dimHits\":";
		appendInt(out, static_cast<int>(fc.dimHits));
		out += ",\"dimEvictions\":";
		appendInt(out, static_cast<int>(fc.dimEvictions));
		out += ",\"dimEntries\":";
		appendInt(out, static_cast<int>(fc.dimEntries));
		out += ",\"dimBytes\":";
		appendInt(out, static_cast<int>(fc.dimBytes));
		out += ",\"entries\":";
		appendInt(out, static_cast<int>(fc.entries));
		out += ",\"quads\":";
		appendInt(out, static_cast<int>(fc.quads));
		out += "}";

		// What the frames since the last resetStats() cost, in milliseconds
		// on the main thread. In the browser none of it waits for the GPU
		// (WebGL takes a command and returns), so there these are what the
		// game and the JavaScript cost, the half that starves the audio and
		// drops frames. Natively the GPU's share lands in present and swap.
		{
			const FrameStats& stats = Engine::inst().getFrameStats();
			out += ",\"frames\":{\"count\":";
			appendInt(out, static_cast<int>(stats.getCount()));
			appendPhase(out, "interval", FrameStats::FS_INTERVAL);
			appendPhase(out, "total", FrameStats::FS_TOTAL);
			appendPhase(out, "render", FrameStats::FS_RENDER);
			appendPhase(out, "update", FrameStats::FS_UPDATE);
			appendPhase(out, "present", FrameStats::FS_PRESENT);
			appendPhase(out, "swap", FrameStats::FS_SWAP);
			// The overlay's three counts, with its thresholds (perf.md): late
			// is the frames whose interval went over two logic ticks, since
			// the loop aims at one and a millisecond of timer granularity
			// would trip that; lateWork those whose own work went over one.
			// over500 is Emscripten's Web Audio lookahead, so a frame past it
			// is a hole in the music.
			const float budget = static_cast<float>(Engine::inst().getLogicRate());
			out += ",\"budgetMs\":";
			appendInt(out, static_cast<int>(budget));
			out += ",\"late\":";
			appendInt(out, static_cast<int>(stats.getCountOver(FrameStats::FS_INTERVAL, 2.0f * budget)));
			out += ",\"lateWork\":";
			appendInt(out, static_cast<int>(stats.getCountOver(FrameStats::FS_TOTAL, budget)));
			out += ",\"over500\":";
			appendInt(out, static_cast<int>(stats.getCountOver(FrameStats::FS_TOTAL, 500.0f)));
			out += "}";
		}

		// The cell the active character stands on, or -1,-1 with no level
		// running or nobody awake. A drag steers the field and not a widget,
		// so this is how a test sees whether a gesture walked anybody.
		{
			GameState* p_game = engine.getGameState();
			Level* p_lvl = (p_game && p_game->getName() == "GS_Game")
						   ? static_cast<GS_Game*>(p_game)->getLevel() : 0;
			Player* p_player = p_lvl ? p_lvl->getActivePlayer() : 0;
			const Vec2i cell = p_player ? p_player->getPosition() : Vec2i(-1, -1);
			out += ",";
			appendPoint(out, "player", cell.x, cell.y);

			// Whether the lights are out, for the same reason: of what a switch
			// can do, this is the effect that is a single bit of the level
			// rather than something to recognise in a picture.
			out += ",\"nightVision\":";
			out += (p_lvl && p_lvl->isNightVision()) ? "true" : "false";

			// Whether a hint note stands open on that cell. It is drawn and no
			// widget, so nothing in the GUI tree says whether a press put it
			// away.
			out += ",\"note\":";
			out += (p_lvl && p_lvl->isDisplayShown()) ? "true" : "false";
		}

		// What the game is pressing on and where it sees the cursor: without
		// them a tap that never arrives looks exactly like a button that does
		// not react.
		out += ",\"mouseDown\":\"";
		appendEscaped(out, p_down ? p_down->getFullName() : "");
		out += "\",";
		appendPoint(out, "cursor", cursor.x, cursor.y);
		out += ",";
		appendRect(out, "screen", 0, 0, screen.x, screen.y);
		out += ",";
		appendRect(out, "display", 0, 0, display.x, display.y);
		out += ",";
		appendRect(out, "present", px, py, pw, ph);
		out += ",\n\"elements\":[\n";

		// From the root's children on: the root itself has no name anybody
		// would look it up under.
		bool first = true;
		const std::list<GUI_Element*>& top = GUI::inst().getRoot()->getChildren();
		for(std::list<GUI_Element*>::const_iterator i = top.begin(); i != top.end(); ++i)
		{
			dumpElement(out, *i, first);
		}

		out += "\n]}\n";
		return out;
	}
}

namespace TestHooks
{

uint drawCalls = 0;

std::string dump()
{
	return buildDump();
}

namespace
{
	// ~0u for "never". A tick and not a countdown, so two runs that reach it
	// after a different number of rendered frames still stop in the same
	// place.
	uint freezeTick = ~0u;
	// The same for a crossfade's own clock, in milliseconds of its progress.
	uint freezeFadeMs = ~0u;
	bool isFrozen = false;
	bool frameDue = false;
}

void freezeAt(uint tick)
{
	freezeTick = tick;
	freezeFadeMs = ~0u;
	isFrozen = false;
	frameDue = false;
}

void freezeAtFade(uint ms)
{
	freezeFadeMs = ms;
	freezeTick = ~0u;
	isFrozen = false;
	frameDue = false;
}

void checkFreeze(uint tick, int fadeMs)
{
	if(isFrozen) return;
	const bool fadeReached = (freezeFadeMs != ~0u && fadeMs >= 0 &&
							  static_cast<uint>(fadeMs) >= freezeFadeMs);
	if(tick >= freezeTick || fadeReached)
	{
		isFrozen = true;
		frameDue = true;
	}
}

bool frozen()
{
	return isFrozen;
}

bool frozenFrameDue()
{
	const bool due = frameDue;
	frameDue = false;
	return due;
}

namespace
{
	bool lockstepOn = false;
}

void setLockstep(bool on)
{
	lockstepOn = on;
}

bool lockstep()
{
	return lockstepOn;
}

void resetStats()
{
	Engine& engine = Engine::inst();
	engine.getFrameStats().clear();
	Font::resetCacheStats();
	Renderer::inst().resetStats();
	engine.renderDraws = 0;
	engine.renderedFrames = 0;
}

std::string hitAt(int x, int y)
{
	GUI_Element* p_root = GUI::inst().getRoot();
	GUI_Element* p_hit = p_root ? p_root->getElementAt(Vec2i(x, y)) : 0;
	return p_hit ? p_hit->getFullName() : std::string();
}

std::string touchAt(int x, int y)
{
	GUI& gui = GUI::inst();
	GUI_Element* p_root = gui.getRoot();
	if(!p_root) return "-";

	Vec2i landing;
	GUI_Element* p_picked = gui.pickTouchTarget(Vec2i(x, y), &landing);
	GUI_Element* p_under = p_root->getElementAt(Vec2i(x, y));

	char buffer[64];
	const bool moved = p_picked != p_under || landing != Vec2i(x, y);
	sprintf(buffer, " %d %d %s", landing.x, landing.y, moved ? "moved" : "stays");
	return (p_picked ? p_picked->getFullName() : std::string("-")) + buffer;
}

namespace
{
	// One object as the rest of a machine sees it: what it is, the cell it
	// is on, and the state that can change in play and switches something.
	struct Sighting
	{
		std::string type;
		Vec2i cell;
		std::map<std::string, std::string> state;
	};

	std::string cellName(const Vec2i& cell)
	{
		std::string s;
		appendInt(s, cell.x); s += ",";
		appendInt(s, cell.y);
		return s;
	}

	// Through the public interface alone, so that whatever is rewritten behind
	// it, the log stays the same as long as the game plays the same.
	void look(Object* p_object, Sighting& s)
	{
		s.type = p_object->getType();
		s.cell = p_object->getPosition();
		if(p_object->isTeleporting()) s.state["teleporting"] = "1";
		if(p_object->isFalling()) s.state["falling"] = "1";

		// The direction of a cannon or an elevator, a barrage that is up, the
		// character the keys go to, a bomb that is lit.
		TiXmlElement saved("Object");
		p_object->saveAttributes(&saved);
		p_object->saveExtendedAttributes(&saved);
		static const char* const NAMES[] = {"dir", "up", "active", "lit"};
		for(int i = 0; i < 4; i++)
		{
			const char* p_value = saved.Attribute(NAMES[i]);
			if(p_value) s.state[NAMES[i]] = p_value;
		}

		if(p_object->getFlags() & Object::OF_ELECTRONICS)
		{
			const std::vector<Pin*>& pins = static_cast<Electronics*>(p_object)->getOutputPins();
			for(std::vector<Pin*>::const_iterator i = pins.begin(); i != pins.end(); ++i)
				appendInt(s.state["out"], (*i)->getValue());
		}
	}

	// The same for the level itself and the tiles in it that can be destroyed.
	void lookAtLevel(Level& level, std::map<std::string, std::string>& state)
	{
		state.clear();
		appendInt(state["diamonds"], static_cast<int>(level.getNumDiamondsCollected()));
		appendInt(state["electricity"], level.isElectricityOn());
		appendInt(state["night"], level.isNightVision());
		appendInt(state["finished"], level.finished);
		for(int y = 0; y < Level::HEIGHT; y++)
			for(int x = 0; x < Level::WIDTH; x++)
				appendInt(state["tile " + cellName(Vec2i(x, y))], static_cast<int>(level.getTileAt(1, Vec2i(x, y))));
	}

	void addChanges(const std::string& of,
					const std::map<std::string, std::string>& before,
					const std::map<std::string, std::string>& now,
					std::vector<std::string>& changes)
	{
		for(std::map<std::string, std::string>::const_iterator i = now.begin(); i != now.end(); ++i)
		{
			const std::map<std::string, std::string>::const_iterator old = before.find(i->first);
			if(old == before.end() || old->second != i->second) changes.push_back(of + i->first + "=" + i->second);
		}
		for(std::map<std::string, std::string>::const_iterator i = before.begin(); i != before.end(); ++i)
			if(!now.count(i->first)) changes.push_back(of + i->first + "=0");
	}
}

std::string logicLog(const std::string& levelFilename, const std::string& keys, int numTicks)
{
	Level* p_level = new Level;
	if(!p_level->load(levelFilename))
	{
		delete p_level;
		return "cannot load the level\n";
	}

	// Bob's keys: the tick, then the actions tapped in it, a line a tap.
	std::map<int, std::set<std::string> > taps;
	std::istringstream lines(keys);
	for(std::string line; std::getline(lines, line); )
	{
		std::istringstream words(line);
		int tick;
		if(!(words >> tick)) continue;
		for(std::string action; words >> action; ) taps[tick].insert(action);
	}

	const std::vector<Action*>& actions = Engine::inst().getActionsVector();
	std::vector<int> actionData;
	for(std::vector<Action*>::const_iterator i = actions.begin(); i != actions.end(); ++i) actionData.push_back((*i)->data);

	std::string log;
	std::map<uint, Sighting> before;
	std::map<std::string, std::string> levelBefore;
	for(int tick = -1; tick < numTicks; tick++)
	{
		// The first round only looks at the level as it was loaded.
		if(tick >= 0)
		{
			// A tapped key is down and pressed for one tick and released in the
			// next: the bits that isActionDown() and its two neighbours read.
			for(std::vector<Action*>::const_iterator i = actions.begin(); i != actions.end(); ++i)
			{
				(*i)->data = 0;
				if(taps[tick].count((*i)->name)) (*i)->data |= 1 | 2;
				if(taps[tick - 1].count((*i)->name)) (*i)->data |= 4;
			}
			p_level->update();
		}

		std::map<uint, Sighting> now;
		const std::vector<Object*>& objects = p_level->getObjects();
		for(std::vector<Object*>::const_iterator i = objects.begin(); i != objects.end(); ++i)
			if((*i)->isAlive()) look(*i, now[(*i)->getUID()]);
		std::map<std::string, std::string> levelNow;
		lookAtLevel(*p_level, levelNow);

		if(tick >= 0)
		{
			std::vector<std::string> changes;
			for(std::map<uint, Sighting>::const_iterator i = now.begin(); i != now.end(); ++i)
			{
				const std::map<uint, Sighting>::const_iterator old = before.find(i->first);
				const Sighting& s = i->second;
				if(old == before.end()) changes.push_back("+" + s.type + " " + cellName(s.cell));
				else
				{
					if(old->second.cell != s.cell)
						changes.push_back(s.type + " " + cellName(old->second.cell) + ">" + cellName(s.cell));
					addChanges(s.type + " " + cellName(s.cell) + " ", old->second.state, s.state, changes);
				}
			}
			for(std::map<uint, Sighting>::const_iterator i = before.begin(); i != before.end(); ++i)
				if(!now.count(i->first)) changes.push_back("-" + i->second.type + " " + cellName(i->second.cell));
			addChanges("", levelBefore, levelNow, changes);

			if(!changes.empty())
			{
				// Sorted, so that the log does not say who was walked first,
				// only what came of it.
				std::sort(changes.begin(), changes.end());
				appendInt(log, tick);
				for(size_t i = 0; i < changes.size(); i++) log += (i ? "; " : ": ") + changes[i];
				log += "\n";
			}
		}
		before.swap(now);
		levelBefore.swap(levelNow);
	}

	for(size_t i = 0; i < actions.size(); i++) actions[i]->data = actionData[i];
	delete p_level;

	appendInt(log, numTicks); log += ": end\n";
	return log;
}

float fingerScale()
{
	static float scale = -1.0f;
	if(scale < 0.0f)
	{
		const char* p_value = ::getenv("B5_FINGER");
		scale = p_value ? static_cast<float>(atof(p_value)) : 0.0f;
		// Nothing, nonsense, a negative or NaN is no finger, and "inf" is
		// not a reach.
		if(!(scale > 0.0f)) scale = 0.0f;
		if(scale > 4.0f) scale = 4.0f;
	}
	return scale;
}

#ifndef __EMSCRIPTEN__

// Natively there is no JavaScript to call the export, so the request comes
// through a file. The test publishes "request" by renaming it into place,
// since a file created and then written can be read empty in between; the
// game reads it once per logic tick, deletes it and answers in "response",
// written as response.tmp and renamed so that the test never sees half an
// answer. An fopen() of a missing file fifty times a second costs nothing.
void pollRequests()
{
	static std::string directory;
	static bool checked = false;
	if(!checked)
	{
		checked = true;
		const char* p_dir = ::getenv("B5_TEST_DIR");
		if(p_dir && *p_dir) directory = p_dir;
	}
	if(directory.empty()) return;

	const std::string requestPath(directory + "/request");
	FILE* p_request = fopen(requestPath.c_str(), "rb");
	if(!p_request) return;

	// One line per request. A shot's path alone can run past a hundred
	// characters, and fgets cuts a longer line short without a word, so the
	// buffer is generous.
	char buffer[1024] = "";
	if(!fgets(buffer, sizeof(buffer), p_request)) buffer[0] = 0;
	fclose(p_request);
	::remove(requestPath.c_str());

	// "#<serial> <request>": the serial goes back on the answer's first line,
	// so the harness can tell this answer from a late one to an earlier
	// request it had given up on.
	std::string serial;
	const char* line = buffer;
	if(*line == '#')
	{
		const char* p_space = strchr(line, ' ');
		if(p_space)
		{
			serial.assign(line, p_space - line);
			line = p_space + 1;
		}
	}

	// The rest of the line after a keyword, without the newline fgets
	// leaves on.
	struct Argument
	{
		static std::string of(const char* p_text)
		{
			std::string s(p_text);
			while(!s.empty() && (s[s.length() - 1] == '\n' || s[s.length() - 1] == '\r'))
				s.resize(s.length() - 1);
			return s;
		}
	};

	std::string answer;
	int x = 0, y = 0;
	uint freezeMs = 0;
	int x1 = 0, y1 = 0, step = 0;
	char fontName[256] = "";
	int textAt = 0;
	if(sscanf(line, "hit %d %d", &x, &y) == 2) answer = hitAt(x, y);
	else if(sscanf(line, "touchsweep %d %d %d %d %d", &x, &y, &x1, &y1, &step) == 5 && step > 0)
	{
		// A grid of finger presses in one answer, a line a point: where, what a
		// mouse would hit there, what the finger presses and at which point,
		// and what a mouse would hit at that point. One request instead of
		// thousands, each of which would cost a tick.
		GUI& gui = GUI::inst();
		for(int py = y; py <= y1; py += step)
		{
			for(int px = x; px <= x1; px += step)
			{
				Vec2i landing;
				GUI_Element* p_picked = gui.pickTouchTarget(Vec2i(px, py), &landing);
				const std::string under = hitAt(px, py);
				const std::string landed = hitAt(landing.x, landing.y);

				char where[32], at[32];
				sprintf(where, "%d %d ", px, py);
				sprintf(at, " %d %d ", landing.x, landing.y);
				answer += where + (under.empty() ? std::string("-") : under) + " " +
						  (p_picked ? p_picked->getFullName() : std::string("-")) + at +
						  (landed.empty() ? std::string("-") : landed) + "\n";
			}
		}
	}
	else if(sscanf(line, "touch %d %d", &x, &y) == 2) answer = touchAt(x, y);
	else if(sscanf(line, "texttap %d %d %d %d", &x, &y, &x1, &y1) == 4)
	{
		// What the browser asks at a finger's lift (web_textsheet.cpp): the
		// text field a finger that pressed at x y and went no further than
		// x1 y1 opens the sheet for, "-" for none.
		GUI_Element* p_field = GUI::inst().textFieldTapped(Vec2i(x, y), Vec2i(x1, y1));
		answer = (p_field ? p_field->getFullName() : std::string("-")) + "\n";
	}
	else if(sscanf(line, "wrap %255s %d %d %d %n", fontName, &x, &y, &x1, &textAt) == 4 && textAt > 0)
	{
		// The rest of the line wrapped by adjustText() at every width from y
		// to x1, in a font with italic x: a line a width, holding the lines
		// of the result and how wide each is drawn. A break inside a keycap
		// or a line over its width shows for whatever width it happens at
		// (smoke.sh), in one tick and not hundreds.
		Font* p_font = Manager<Font>::inst().request(fontName);
		if(!p_font) answer = "no such font\n";
		else
		{
			const std::string text(Argument::of(line + textAt));
			p_font->pushOptions();
			Font::Options options = p_font->getOptions();
			options.italic = x;
			p_font->setOptions(options);
			for(int width = y; width <= x1; width++)
			{
				const std::string wrapped = p_font->adjustText(text, width);
				std::string lines, widths;

				// In a font in ink, a line that begins inside a heading is
				// drawn slanted from its first letter, so it is measured
				// behind one <h> for each heading open there.
				std::string open;
				for(size_t start = 0;;)
				{
					const size_t end = wrapped.find('\n', start);
					const std::string shown = wrapped.substr(start, end == std::string::npos ? std::string::npos : end - start);
					Vec2i dim;
					p_font->measureText(open + shown, &dim, 0);
					if(start > 0) { lines += ","; widths += ","; }
					lines += "\"";
					appendEscaped(lines, shown);
					lines += "\"";
					appendInt(widths, dim.x);
					for(size_t k = 0; k < shown.length(); k++)
					{
						if(shown.compare(k, 3, "<h>") == 0) open += "<h>";
						else if(shown.compare(k, 4, "</h>") == 0 && !open.empty()) open.erase(open.length() - 3);
					}
					if(end == std::string::npos) break;
					start = end + 1;
				}
				answer += "{\"width\":";
				appendInt(answer, width);
				answer += ",\"lines\":[" + lines + "],\"widths\":[" + widths + "]}\n";
			}
			p_font->popOptions();
			p_font->release();
		}
	}
	else if(sscanf(line, "logic %d %n", &x, &textAt) == 1 && textAt > 0)
	{
		// A level stepped x ticks at once, beside whatever screen is up, and
		// what changed in it: see logicLog(). The keys lie next to the level.
		const std::string path(Argument::of(line + textAt));
		const std::string keys(path.substr(0, path.rfind('.')) + ".keys");
		FileSystem& fs = FileSystem::inst();
		if(!fs.isAbsolutePath(path)) answer = "refused: not an absolute path\n";
		else answer = logicLog(path, fs.fileExists(keys) ? fs.readStringFromFile(keys) : "", x);
	}
	else if(!strncmp(line, "resetstats", 10)) { resetStats(); answer = "ok\n"; }
	else if(!strncmp(line, "focusblip", 9))
	{
		// The window loses the focus and gets it back at once: a button held
		// through it is up for the game and was never released, which is
		// what a release let go of in another window leaves under Windows.
		Engine::inst().handleAppFocus(false);
		Engine::inst().handleAppFocus(true);
		answer = "ok\n";
	}
	else if(sscanf(line, "freeze fade %u", &freezeMs) == 1)
	{
		freezeAtFade(freezeMs);
		answer = "ok\n";
	}
	else if(sscanf(line, "freeze %u", &freezeMs) == 1)
	{
		freezeAt(freezeMs);
		answer = "ok\n";
	}
	else if(sscanf(line, "lockstep %d", &x) == 1) { setLockstep(x != 0); answer = "ok\n"; }
	else if(!strncmp(line, "state ", 6))
	{
		// Switch to a named game state, applied at the loop's safe point like
		// any other change. It reaches the credits in the version the harness
		// wants, where the menu would pick it from the player's progress. One
		// optional word after the name is set to true in the context the state
		// is entered with: "state GS_Credits full" asks for the ending.
		const std::string arg(Argument::of(line + 6));
		const std::string::size_type space = arg.find(' ');
		ParameterBlock context;
		if(space != std::string::npos) context.set(arg.substr(space + 1), true);
		Engine::inst().setGameState(arg.substr(0, space), context);
		answer = "ok\n";
	}
	else if(!strncmp(line, "click ", 6))
	{
		// Press a named button from inside the game, frozen clock or not.
		// Unlike a real click it lands on a named tick, so the screen it
		// opens starts from a picture the tick decides; the star and cube
		// scenes start their transitions this way.
		GUI_Element* p_element = GUI::inst()[Argument::of(line + 6)];
		if(p_element && p_element->getType() == "GUI_Button")
		{
			static_cast<GUI_Button*>(p_element)->click();
			answer = "ok\n";
		}
		else answer = p_element ? "not a button\n" : "no such element\n";
	}
	else if(!strncmp(line, "particles", 9))
	{
		// Every live particle of the played level's four systems, one per
		// line: system, position, ticks left, size, colour. When two oracle
		// frames differ in a cloud, this says which particle and, from its
		// lifetime, since when.
		GameState* p_state = Engine::inst().getGameState();
		Level* p_level = (p_state && p_state->getName() == "GS_Game")
						 ? static_cast<GS_Game*>(p_state)->getLevel() : 0;
		ParticleSystem* systems[4] = {p_level ? p_level->getParticleSystem() : 0,
									  p_level ? p_level->getFireParticleSystem() : 0,
									  p_level ? p_level->getGlowParticleSystem() : 0,
									  p_level ? p_level->getBackParticleSystem() : 0};
		for(int s = 0; s < 4; s++)
		{
			if(!systems[s]) continue;
			for(ParticleSystem::ParticleList::iterator i = systems[s]->begin(); i != systems[s]->end(); ++i)
			{
				char buffer[160];
				sprintf(buffer, "%d %.3f %.3f %u %.4f %.3f %.3f %.3f %.3f\n", s,
						i->position.x, i->position.y, static_cast<unsigned int>(i->lifetime),
						i->size, i->color.r, i->color.g, i->color.b, i->color.a);
				answer += buffer;
			}
		}
		if(answer.empty()) answer = "none\n";
	}
	else if(!strncmp(line, "shot ", 5))
	{
		// The picture the game itself read out of its framebuffer, at
		// 640x480 whatever the window is doing - so the oracle compares the
		// game's own frame and not a screen grab of a scaled window. Only to
		// an absolute path: the file system resolves a relative one against
		// the mounted data.zip, and the picture would become a member of the
		// archive, which the browser build ships, with "ok" for an answer.
		const std::string path(Argument::of(line + 5));
		if(!FileSystem::inst().isAbsolutePath(path)) answer = "refused: not an absolute path\n";
		else answer = Engine::inst().writeScreenshot(path) ? "ok\n" : "failed\n";
	}
	else answer = dump();

	if(!serial.empty()) answer = serial + "\n" + answer;

	const std::string temporaryPath(directory + "/response.tmp");
	FILE* p_response = fopen(temporaryPath.c_str(), "wb");
	if(!p_response) return;
	fwrite(answer.data(), 1, answer.length(), p_response);
	fclose(p_response);
	::rename(temporaryPath.c_str(), (directory + "/response").c_str());
}

void checkWatchedRows()
{
	static uint reported = 0;
	static Renderer::Recording rows;
	static std::vector<uchar> before;
	if(reported >= 20) return;

	// The rows come from the bottom up.
	Engine& engine = Engine::inst();
	const Vec2i& size = engine.getScreenSize();
	std::vector<uchar> pixels(4 * size.x * size.y);
	engine.readFrame(&pixels[0]);
	pixels.resize(4 * size.x * (size.y - Renderer::WATCHED_ROWS));

	// The alpha is not seen.
	uint changed = 0;
	if(before.size() == pixels.size() && Renderer::inst().getWatched() == rows)
	{
		for(uint i = 0; i < pixels.size(); i += 4) if(memcmp(&pixels[i], &before[i], 3)) changed++;
	}
	if(changed)
	{
		printfLog("+ ERROR: %u pixels of the frame's last rows changed, although they were drawn as before.\n", changed);
		reported++;
	}
	rows = Renderer::inst().getWatched();
	before.swap(pixels);
}

#endif // !__EMSCRIPTEN__

}

#if !defined(__EMSCRIPTEN__) && !defined(_MSC_VER)

// What feeds drawCalls. The hooks build links with
// --wrap=glDrawArrays,--wrap=glDrawElements (LinuxBuild/build.sh), which
// routes every call to those two from the game's own object files here and
// leaves the real entry point as __real_; at the link, so no header carries a
// define. The two are all that draws in this tree (the renderer and the
// present), since verify.py's raw_gl check keeps gl* calls to the files that
// own raw GL and no library draws for the game. In the browser
// WebBuild/test/harness.js counts on the WebGL context instead.
extern "C"
{
	void __real_glDrawArrays(GLenum mode, GLint first, GLsizei count);
	void __real_glDrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid* p_indices);

	void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count)
	{
		TestHooks::drawCalls++;
		__real_glDrawArrays(mode, first, count);
	}

	void __wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid* p_indices)
	{
		TestHooks::drawCalls++;
		__real_glDrawElements(mode, count, type, p_indices);
	}
}

#endif // !__EMSCRIPTEN__ && !_MSC_VER

#endif // BLOCKS5_TEST_HOOKS
