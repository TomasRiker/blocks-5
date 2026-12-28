#include "pch.h"
#include "gui_scrolltext.h"
#include "gui_scrollbar.h"

namespace
{
	const int SCROLL_BAR_WIDTH = 16;

	// Where the text begins, as on the pages of the help.
	const int MARGIN_X = 7;
	const int MARGIN_Y = 5;

	// How far a point's text stands behind its dash, and a point under it
	// behind that.
	const int INDENT = 14;

	const int PARAGRAPH_GAP = 5;
	// In front of every heading but the first, on top of the other.
	const int HEADING_GAP = 8;

	const Vec4f TEXT_COLOR(1.0f, 1.0f, 1.0f, 1.0f);
}

IMPL_CTOR(GUI_ScrollText)
{
	scroll = 0;

	p_scrollBar = new GUI_ScrollBar("ScrollBar", this, Vec2i(size.x - SCROLL_BAR_WIDTH, 0), Vec2i(SCROLL_BAR_WIDTH, size.y));
	p_scrollBar->connectChanged(this, &GUI_ScrollText::handleScrollBarChanged);
}

GUI_ScrollText::~GUI_ScrollText()
{
}

void GUI_ScrollText::setParagraphs(const std::vector<Paragraph>& paragraphs)
{
	blocks.clear();

	int y = 0;
	for(size_t i = 0; i < paragraphs.size(); i++)
	{
		const Paragraph& paragraph = paragraphs[i];
		if(paragraph.level == 0 && i > 0) y += HEADING_GAP;

		Block block;
		block.level = paragraph.level;
		block.x = MARGIN_X + paragraph.level * INDENT;
		block.y = y;
		block.text = p_font->adjustText(paragraph.text, size.x - SCROLL_BAR_WIDTH - MARGIN_X - block.x);
		Vec2i dim;
		p_font->measureText(block.text, &dim, 0);
		block.height = dim.y;
		blocks.push_back(block);

		y += block.height + PARAGRAPH_GAP;
	}

	p_scrollBar->setAreaSize(max(0, y - PARAGRAPH_GAP));
	p_scrollBar->setPageSize(size.y - 2 * MARGIN_Y);
	p_scrollBar->setScroll(0);
	scroll = 0;
}

std::string GUI_ScrollText::getText() const
{
	std::string text;
	for(size_t i = 0; i < blocks.size(); i++) text += blocks[i].text + "\n";
	return text;
}

void GUI_ScrollText::onRender()
{
	// The dark frame, with the focus too, as behind the pages of the help: the
	// bright one a list box takes on is no surface to read a long text from.
	GUI::inst().renderFrame(Vec2i(0, 0), size - Vec2i(SCROLL_BAR_WIDTH, 0), Vec2i(0, 144));

	// The text clipped to the inside of the frame; the scroll bar is a child
	// and draws after this, outside the scope.
	Renderer::ScissorScope clip(getAbsPosition() + Vec2i(2, 2), size - Vec2i(4, 4));

	for(size_t i = 0; i < blocks.size(); i++)
	{
		// Only what is in sight, with a line to spare for what a letter
		// reaches out of its own: the whole of a long text would push every
		// other string of the game out of the font's cache.
		const Block& block = blocks[i];
		const int y = MARGIN_Y + block.y - scroll;
		const int spare = p_font->getLineHeight();
		if(y + block.height + spare < 0 || y - spare > size.y) continue;

		if(block.level > 0) p_font->renderText("-", Vec2i(block.x - INDENT, y), TEXT_COLOR);
		p_font->renderText(block.text, Vec2i(block.x, y), block.level > 0 ? TEXT_COLOR : TEXT_COLOR * Font::HEADING_COLOR);
	}
}

void GUI_ScrollText::onMouseWheel(int dir)
{
	p_scrollBar->scrollBy(dir * 4 * p_font->getLineHeight());
}

bool GUI_ScrollText::onPan(const Vec2i& movement)
{
	// The text goes with the finger, as far as the scroll bar lets it.
	return p_scrollBar->scrollBy(-movement.y);
}

void GUI_ScrollText::onKeyEvent(const SDL_KeyboardEvent& event)
{
	// Only a key press matters here.
	if(event.type != SDL_KEYDOWN) return;

	// A page leaves a line of the one before it in sight.
	const int line = p_font->getLineHeight();
	const int page = size.y - 2 * MARGIN_Y - line;

	switch(event.keysym.sym)
	{
	case SDLK_UP:
		p_scrollBar->scrollBy(-2 * line);
		break;
	case SDLK_DOWN:
		p_scrollBar->scrollBy(2 * line);
		break;
	case SDLK_PAGEUP:
		p_scrollBar->scrollBy(-page);
		break;
	case SDLK_PAGEDOWN:
		p_scrollBar->scrollBy(page);
		break;
	case SDLK_HOME:
		p_scrollBar->setScroll(0);
		break;
	case SDLK_END:
		// As far as it goes: the scroll bar keeps it to the text's end.
		p_scrollBar->scrollBy(p_scrollBar->getAreaSize());
		break;
	default:
		// Escape and the rest belong to the dialog.
		GUI_Element::onKeyEvent(event);
		break;
	}
}

void GUI_ScrollText::handleScrollBarChanged(GUI_Element* p_element)
{
	scroll = p_scrollBar->getScroll();
}
